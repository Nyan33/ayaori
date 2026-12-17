// SPDX-License-Identifier: GPL-3.0-only
#include "live_monitor.hpp"
#include "project.hpp"
#include "src/devices/player.hpp"
#include <QElapsedTimer>
#include <QFileInfo>
#include <QProcess>
#include <QTemporaryDir>
#include <bitset>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <mutex>
#include <optional>
#include <thread>

namespace ui {
using namespace std::chrono_literals;
namespace k=ayaori::keys;
static_assert(k::RateHz==ayaori::Rate);
namespace {
struct Job {
    QString worker,bundle;
    std::shared_ptr<const ayaori::VstBinding> binding;
    int track;
    unsigned depth,session;
};
struct Cancelled {};

// Native code only runs in the child. Process creation, the handshake,
// bounded blocking pipe I/O and process shutdown all belong to the IPC thread.
struct Child {
    QProcess process;
    std::atomic<unsigned>& active;
    unsigned session;
    uint32_t seq=0;
    bool ready=false;
    Child(std::atomic<unsigned>& id,unsigned current):active(id),session(current){}
    void check() const {
        if(active.load()!=session)throw Cancelled{};
        if(process.state()!=QProcess::Running)throw std::runtime_error("Live instrument exited.");
    }
    template<class T> void read(T& result,int ms) {
        QElapsedTimer clock;
        clock.start();
        qint64 offset=0;
        while(offset<qint64(sizeof result)) {
            check();
            if(clock.elapsed()>=ms)throw std::runtime_error("Live instrument stopped responding.");
            if(!process.bytesAvailable() && !process.waitForReadyRead(10))continue;
            if(process.bytesAvailable()>qint64(sizeof result)-offset)
                throw std::runtime_error("Unexpected live reply length.");
            auto n=process.read(reinterpret_cast<char*>(&result)+offset,sizeof result-offset);
            if(n<=0)throw std::runtime_error("Live instrument closed its pipe.");
            offset+=n;
        }
    }
    void open(const Job& job,const QString& dir,const QString& file) {
        process.setWorkingDirectory(dir);
        process.setStandardErrorFile(QProcess::nullDevice());
        process.start(job.worker,{"live",file,QString::number(job.track+1),job.bundle,"--confirmed"});
        if(!process.waitForStarted(2500))throw std::runtime_error("Cannot launch the VST3 worker.");
        k::Hello hello;
        read(hello,8000);
        if(hello!=k::Hello{})throw std::runtime_error("Incompatible live instrument handshake.");
        ready=true;
    }
    k::Packet pull(k::Request& req) {
        check();
        req.sequence=seq++;
        if(process.write(reinterpret_cast<const char*>(&req),sizeof req)!=sizeof req)
            throw std::runtime_error("Live request failed.");
        k::Packet packet;
        read(packet,750);
        if(packet.magic!=k::Magic || packet.sequence!=req.sequence ||
           std::any_of(packet.stereo.begin(),packet.stereo.end(),[](float v){return !(std::abs(v)<=1.f);}))
            throw std::runtime_error("Live instrument returned invalid audio.");
        return packet;
    }
    ~Child() {
        if(process.state()==QProcess::NotRunning)return;
        if(ready) {
            k::Request request;
            request.sequence=seq;
            request.op=k::Op::Close;
            process.write(reinterpret_cast<const char*>(&request),sizeof request);
            process.closeWriteChannel();
            if(process.waitForFinished(180))return;
        }
        process.kill();
        process.waitForFinished(1000);
    }
};
}

struct LiveMonitor::Control {
    LiveRing& ring;
    std::mutex mutex;
    std::condition_variable wake;
    unsigned nextSession=0;
    std::atomic<unsigned> active{};
    std::atomic<State> state{State::Off};
    bool quitting=false;
    std::optional<Job> next;
    std::array<k::Event,128> queue{};
    unsigned head=0,pending=0;
    QString failure;
    std::thread thread;
    explicit Control(LiveRing& r):ring(r),thread([this]{run();}){}
    ~Control() {
        {
            std::lock_guard lock(mutex);
            reset();
            quitting=true;
        }
        wake.notify_one();
        thread.join();
    }
    // Called with mutex held. Invalidate sound immediately, including any
    // partially consumed block. Child reclamation happens on the IPC thread.
    void reset(QString why={}) {
        ring.allow(0);
        active.store(0);
        next.reset();
        pending=head=0;
        failure=std::move(why);
        state.store(failure.isEmpty()?State::Off:State::Failed);
    }
    void run() {
        for(;;) {
            std::unique_lock lock(mutex);
            wake.wait(lock,[&]{return quitting || next.has_value();});
            if(quitting)return;
            Job job=std::move(*next);
            next.reset();
            lock.unlock();
            try { play(job); }
            catch(const Cancelled&) {}
            catch(const std::exception& e) {
                lock.lock();
                if(active.load()==job.session)reset(QString::fromUtf8(e.what()));
            }
        }
    }
    void play(const Job& job) {
        QTemporaryDir tmp;
        if(!tmp.isValid())throw std::runtime_error("Cannot prepare the live instrument.");
        // Forward only the confirmed processor state, not the user's arrangement.
        ayaori::Song link;
        if(!link.activate(job.track))throw std::runtime_error("Invalid live target track.");
        link.tracks[job.track].external.binding=job.binding;
        const QString file=tmp.filePath("link.ayaori");
        ayaori::saveSong(link,QFileInfo(file).filesystemFilePath());
        if(active.load()!=job.session)return;
        Child child(active,job.session);
        child.open(job,tmp.path(),file);
        {
            std::lock_guard lock(mutex);
            if(active.load()!=job.session)return;
            state.store(State::Ready);
        }

        std::bitset<128> held;
        int tail=0,quiet=0;
        for(;;) {
            k::Request req;
            const unsigned depth=std::max(job.depth,ring.minimumDepth());
            {
                std::unique_lock lock(mutex);
                if(!pending && held.none() && !tail)
                    wake.wait_for(lock,50ms,[&]{return pending || active.load()!=job.session;});
                if(active.load()!=job.session)return;
                if(ring.queued()>=depth)
                    wake.wait_for(lock,1ms,[&]{return active.load()!=job.session;});
                if(active.load()!=job.session)return;
                if(ring.queued()>=depth || (!pending && held.none() && !tail)) {
                    lock.unlock();
                    child.process.waitForFinished(0); // poll even when no audio is requested
                    child.check();
                    continue;
                }
                while(pending && req.count<k::MaxEvents) {
                    const auto e=queue[head++%queue.size()];
                    --pending;
                    req.events[req.count++]=e;
                    held.set(e.key,e.velocity!=0);
                }
            }
            const auto issued=ring.clock();
            auto packet=child.pull(req);
            // Tag the request with the audio cursor, not wall time. A child
            // waking after more than the look-ahead cannot replay a late attack.
            if(!ring.push(job.session,job.track,packet,issued,(depth+1)*k::Frames))
                throw std::runtime_error("Live audio queue overflow.");
            ring.expect(held.any()?job.session:0);
            // Let note-off decay without rendering forever while idle.
            if(req.count){tail=3*k::RateHz/k::Frames;quiet=0;}
            if(held.none() && tail) {
                --tail;
                if(std::any_of(packet.stereo.begin(),packet.stereo.end(),
                               [](float v){return std::abs(v)>1.e-6f;}))quiet=0;
                else if(++quiet==12)tail=0;
            }
        }
    }
};

LiveMonitor::LiveMonitor()=default;
LiveMonitor::~LiveMonitor()=default;
bool LiveMonitor::start(const QString& worker,const QString& bundle,int track,
                        std::shared_ptr<const ayaori::VstBinding> binding,int frames) {
    if(track<0 || track>=ayaori::devices::Master || !binding || !binding->valid() ||
       !QFileInfo(worker).isExecutable() || !QFileInfo(bundle).exists()) {
        stop();
        return false;
    }
    if(!control)control=std::make_unique<Control>(ring);
    auto& c=*control;
    std::lock_guard lock(c.mutex);
    c.reset();
    if(++c.nextSession==0)++c.nextSession;
    auto depth=unsigned((std::clamp(frames,64,4096)+k::Frames-1)/k::Frames+2);
    c.next=Job{QFileInfo(worker).absoluteFilePath(),QFileInfo(bundle).absoluteFilePath(),
               std::move(binding),track,depth,c.nextSession};
    c.active.store(c.nextSession);
    ring.allow(c.nextSession);
    c.state.store(State::Starting);
    c.wake.notify_one();
    return true;
}
void LiveMonitor::stop() {
    if(!control)return;
    std::lock_guard lock(control->mutex);
    control->reset();
    control->wake.notify_one();
}
bool LiveMonitor::note(int key,int velocity) {
    if(!control || key<0 || key>=128 || velocity<0 || velocity>=128)return false;
    auto& c=*control;
    std::lock_guard lock(c.mutex);
    if(!c.active.load())return false;
    if(c.pending==c.queue.size()) {
        c.reset("Live note queue full. Play mode stopped to avoid stuck notes.");
        c.wake.notify_one();
        return false;
    }
    c.queue[(c.head+c.pending++)%c.queue.size()]={uint8_t(key),uint8_t(velocity)};
    c.wake.notify_one();
    return true;
}
LiveMonitor::State LiveMonitor::state() const {
    return control?control->state.load():State::Off;
}
QString LiveMonitor::error() const {
    if(!control)return {};
    std::lock_guard lock(control->mutex);
    return control->failure;
}
int LiveMonitor::mix(float* out,int frames,const ayaori::Plan* plan,
                     ayaori::devices::Player* graph,int position) noexcept {
    int track=-1;
    auto gains=[&](int t) noexcept {
        if(!plan || t<0 || t>=ayaori::MaxTracks || !plan->usesVst[t])return LiveRing::Gains{0,0};
        track=t;
        const auto level=(graph ? 1.f : plan->master*.01f)*plan->vstGain[t]*.01f;
        return LiveRing::Gains{level*std::min(1.f,(100-plan->balance[t])/50.f),
                               level*std::min(1.f,plan->balance[t]/50.f)};
    };
    if(!graph || !plan)return ring.mix(out,frames,gains);
    int total=0;
    while(frames>0) {
        const int n=std::min(frames,ayaori::devices::Block);
        std::array<float,2*ayaori::devices::Block> samples{};
        const unsigned session=ring.session();
        track=-1;
        total+=ring.mix(samples.data(),n,gains);
        if(track>=0 && session && session==ring.session())
            graph->monitor(*plan,track,position,samples.data(),n,out,session);
        frames-=n;out+=2*n;
    }
    return total;
}
}
