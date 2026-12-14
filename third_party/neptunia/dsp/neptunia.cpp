// SPDX-License-Identifier: AGPL-3.0-only
#include "neptunia.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <limits>
#include <numbers>
#include <utility>

namespace neptunia {
namespace {
constexpr double tau=2*std::numbers::pi_v<double>;
constexpr int maxNotes=256;
struct Stereo {
    float l=0,r=0;
};
struct EventFrame {
    Stereo audio;
    Parameters p;
    float midi=-1;
    uint32_t phrase=0;
};
struct Note {
    uint32_t id=0,lane=0;
    float midi=0;
};
float clean(float value,float lo,float hi,float fallback=0) noexcept {
    return std::isfinite(value)?std::clamp(value,lo,hi):fallback;
}
Stereo safe(Stereo x) noexcept {
    return {clean(x.l,-8,8),clean(x.r,-8,8)};
}
struct Pitch {
    double hz=0,confidence=0;
    bool valid() const noexcept {return hz>0;}
};
double hzToMidi(double hz) noexcept {return 69.+12.*std::log2(hz/440.);}
double midiToHz(double midi) noexcept {return 440.*std::exp2((midi-69.)/12.);}
// Steps above the tonic. Each mask repeats across the octave; do not
// clip a legal note in the neighbouring octave at a pitch-class wrap.
constexpr unsigned scaleMask(int a,int b,int c,int d,int e,int f,int g) noexcept {
    return (1u<<a)|(1u<<b)|(1u<<c)|(1u<<d)|(1u<<e)|(1u<<f)|(1u<<g);
}
constexpr unsigned scales[]{
    0xfffu,
    scaleMask(0,2,4,5,7,9,11),
    scaleMask(0,2,3,5,7,8,10),
    scaleMask(0,2,3,5,7,8,11)
};
// Measured is the positive finite detector output in MIDI units. At a
// cold exact tie prefer the upper note (as in the old chromatic round).
// A held target instead gets five cents beyond the actual midpoint,
// whether its neighbour is one, two or three semitones away.
constexpr int scaleTarget(double measured,int tonic,int scale,int previous) noexcept {
    measured=std::clamp(measured,0.,127.);
    const unsigned mask=scales[scale];
    const auto legal=[=](int key){return mask&(1u<<((key+12-tonic)%12));};
    int a=int(measured),b=a+1;
    while(a>=0&&!legal(a))--a;
    while(b<=127&&!legal(b))++b;
    if(a<0)return b;
    if(b>127)return a;
    const double midpoint=(a+b)*.5;
    if(previous==a&&measured<=midpoint+.05)return a;
    if(previous==b&&measured>=midpoint-.05)return b;
    return measured<midpoint?a:b;
}
static_assert(scaleTarget(61,0,1,-1)==62 && scaleTarget(61,0,1,60)==60);
static_assert(scaleTarget(69.5,0,3,-1)==71 && scaleTarget(69.54,0,3,68)==68);
static_assert(scaleTarget(0,2,1,-1)==1 && scaleTarget(127,1,1,-1)==126);
struct Controller {
    double key=0,goal=0,step=0,adjust=0,chromatic=-1;
    double destination=0,shift=0;
    float lastSpeed=-1;
    double speed=1;
    int residual=0,lastScale=0,lastTonic=0;
    uint32_t phrase=0;
    bool held=false;

    void tune(const EventFrame& f,double hz,uint32_t rate) noexcept {
        const auto& p=f.p;
        if(f.midi>=0){
            if(!held||phrase!=f.phrase){
                key=goal=f.midi;residual=0;
            }else if(goal!=f.midi){
                goal=f.midi;
                residual=int(std::lround(double(rate)*p.glideMs*.001));
                if(residual>0)step=(goal-key)/residual;else key=goal;
            }
            if(residual>0){
                key+=step;
                if(--residual==0)key=goal;
            }
            held=true;phrase=f.phrase;
        }else held=false;
        if(hz<=0){destination=shift=adjust=0;chromatic=-1;return;}
        const double measured=hzToMidi(hz);
        const bool active=held||p.chromatic;
        if(!held&&p.chromatic){
            if(p.scale!=lastScale||(p.scale&&p.tonic!=lastTonic))chromatic=-1;
            lastScale=p.scale;lastTonic=p.tonic;
            if(p.scale==0){
                // Keep the original chromatic path (including rounding).
                if(chromatic<0||std::abs(measured-chromatic)>.55)chromatic=std::round(measured);
            }else chromatic=scaleTarget(measured,p.tonic,p.scale,int(chromatic));
        }else chromatic=-1;
        const double correction=active?((held?key:chromatic)-measured)*p.correction:0;
        if(lastSpeed!=p.speedMs){
            lastSpeed=p.speedMs;
            speed=p.speedMs>0?-std::expm1(std::log(.05)*1000./(rate*double(p.speedMs))):1.;
        }
        // Speed is the time to cover 95% of a step in semitones. Glide
        // changes the target linearly *before* this tracking filter.
        if(!active||p.correction==0)adjust=0;
        else adjust+=speed*(correction-adjust);
        const auto hi=std::min(3500.,.42*rate);
        destination=std::clamp(midiToHz(measured+correction+p.transposeSemitones),32.,hi);
        shift=std::clamp(adjust+p.transposeSemitones,
                         12.*std::log2(32./hz),12.*std::log2(hi/hz));
    }
};
constexpr int cycleSize=512, maxPartial=128;
using Complex=std::complex<double>;
using Cycle=std::array<Complex,cycleSize>;
struct Analysis {
    Pitch pitch;
    Cycle cycle{};
    double stability=0;
};
struct Transform {
    // Pack the two real channels into one complex transform. Twiddle
    // factors and the permutation are built during prepare, never in RT.
    std::array<Complex,cycleSize/2> factors{};
    std::array<int,cycleSize> order{};
    Transform() noexcept {
        for(int i=0;i<cycleSize/2;i++)factors[i]=std::polar(1.,-tau*i/cycleSize);
        for(int i=1;i<cycleSize;i++)order[i]=(order[i>>1]>>1)|((i&1)*(cycleSize/2));
    }
    void run(Cycle& samples,bool inverse) const noexcept {
        for(int i=0;i<cycleSize;++i)if(order[i]>i)std::swap(samples[i],samples[order[i]]);
        for(int half=1;half<cycleSize;half*=2){
            const int stride=cycleSize/(half*2);
            for(int j=0;j<half;j++){
                const auto twiddle=inverse?std::conj(factors[j*stride]):factors[j*stride];
                for(int pos=j;pos<cycleSize;pos+=2*half){
                    auto even=samples[pos],odd=twiddle*samples[pos+half];
                    samples[pos]=even+odd;samples[pos+half]=even-odd;
                }
            }
        }
    }
};
Complex cubic(Complex a,Complex b,Complex c,Complex d,double t) noexcept {
    return b+(.5*t)*((c-a)+t*((2.*a-5.*b+4.*c-d)+t*(3.*(b-c)+d-a)));
}
Complex atPhase(const Cycle& table,double phase) noexcept {
    auto u=(phase-std::floor(phase))*cycleSize;
    const auto index=int(u);const auto mask=cycleSize-1;
    return cubic(table[(index-1)&mask],table[index&mask],table[(index+1)&mask],table[(index+2)&mask],u-index);
}
Complex asPair(Stereo x) noexcept {return {x.l,x.r};}
struct StereoPartial {
    Complex left{},right{};
    double level=0;
};
}

struct Engine::State {
    uint32_t rate=0;
    int delay=0,capacity=0,write=0,warm=0,history=0,hop=0,tick=0;
    std::unique_ptr<EventFrame[]> ring;
    Parameters config{};
    Telemetry meters{};
    std::array<Note,maxNotes> held{};
    int keys=0;
    uint32_t phrase=0;
    Analysis a{},b{};
    Controller control;
    Transform transform;
    double delta=0,wet=0;
    bool initialized=false;

    explicit State(uint32_t r)
        : rate(r),delay(int(Engine::latencyFor(r))),capacity(2*delay+8),
          hop(int(Engine::analysisHopFor(rate))),ring(new EventFrame[capacity]){
        clear();
    }
    void clear() noexcept {
        // Old samples become unreadable. No unbounded clear of a delay line
        // is needed on a transport discontinuity.
        write=warm=history=tick=keys=0;phrase=0;
        meters={};meters.latencyFrames=uint32_t(delay);
        a=b={};initialized=false;control={};delta=wet=0;
    }
    int index(int offset) const noexcept {
        int n=write-delay+offset;
        return n<0?n+capacity:n;
    }
    Stereo sample(int t) const noexcept {
        return t < -history || t>delay ? Stereo{} : safe(ring[index(t)].audio);
    }
    void discard(int i) noexcept {
        --keys;
        for(;i<keys;i++)held[i]=held[i+1];
    }
    void on(uint32_t id,float midi,uint32_t lane) noexcept {
        if(!id||lane>=16||!std::isfinite(midi)||midi<0||midi>127)return;
        if(!keys)++phrase;
        for(int i=0;i<keys;i++)if(held[i].id==id&&held[i].lane==lane){discard(i);break;}
        if(keys==maxNotes)discard(0);
        held[keys++]={id,lane,midi};
    }
    void off(uint32_t id,uint32_t lane) noexcept {
        for(int i=0;i<keys;++i)if(held[i].id==id&&held[i].lane==lane){discard(i);break;}
    }
    // Estimate a single pitch from the stronger channel. Averaging the
    // channels first would turn a polarity-inverted vocal into silence.
    Pitch estimate(int ahead) const noexcept {
        const int stride=int((rate+11999u)/12000u);
        const double clock=double(rate)/stride;
        const int maxLag=int(std::ceil(clock/64.))+1;
        const int minLag=std::max(3,int(clock/980.));
        const int window=maxLag+4,total=2*maxLag+10;
        std::array<Stereo,400> pair;
        double l=0,r=0,ll=0,rr=0;
        for(int i=0;i<total;++i){
            const int pos=ahead+(i-total/2)*stride;
            Stereo value{};
            for(int j=1-stride;j<stride;j++){
                const auto x=sample(pos+j);
                const float weight=float(stride-std::abs(j));
                value.l+=x.l*weight;value.r+=x.r*weight;
            }
            value.l/=float(stride*stride);value.r/=float(stride*stride);
            pair[i]=value;
            l+=value.l;r+=value.r;ll+=double(value.l)*value.l;rr+=double(value.r)*value.r;
        }
        const bool right=(rr-r*r/total)>(ll-l*l/total);
        const auto mean=(right?r:l)/total;
        std::array<double,400> wave;
        double power=0,local=0;
        const int radius=std::max(3,int(clock*.002));
        for(int i=0;i<total;i++){
            const double x=(right?pair[i].r:pair[i].l)-mean;
            wave[i]=x;power+=x*x;
            if(std::abs(i-total/2)<=radius)local+=x*x;
        }
        if(power<total*2.5e-9||local*total<power*(2*radius+1)*.025)return {};
        double sum=0;
        std::array<double,200> difference;
        difference[0]=1;
        for(int lag=1;lag<=maxLag;lag++){
            const int from=(total-window-lag)/2;
            double d=0;
            for(int i=from;i<from+window;i++){
                double delta=wave[i]-wave[i+lag];d+=delta*delta;
            }
            sum+=d;difference[lag]=sum>1.e-20?d*lag/sum:1.;
        }
        int best=0;
        for(int k=minLag;k<maxLag;k++){
            if(difference[k]<=difference[k-1]&&difference[k]<difference[k+1]){
                if(difference[k]<.135){best=k;break;}
                if(!best||difference[k]<difference[best])best=k;
            }
        }
        if(!best||difference[best]>.25)return {};
        // Rescue a strongly periodic longer cycle when a weaker local
        // minimum is actually a harmonic of the fundamental.
        for(int multiple=2;multiple<=4&&best*multiple<=maxLag+2;multiple++){
            int candidate=0;
            for(int j=std::max(minLag,best*multiple-2);j<=std::min(maxLag-1,best*multiple+2);++j)
                if(!candidate||difference[j]<difference[candidate])candidate=j;
            if(candidate&&difference[best]>.065&&difference[candidate]<.27*difference[best]){
                best=candidate;break;
            }
        }
        // Three least-squares steps on a cubic-interpolated lag. This
        // avoids integer-lag pitch stair steps even at low device rates.
        double lag=best;
        const int begin=(total-window-best)/2;
        for(int pass=0;pass<3;pass++){
            int k=int(lag);double z=lag-k;
            double xy=0,xx=0;
            for(int i=begin;i<begin+window;++i){
                const double* p=&wave[i+k];
                double c=.5*(p[1]-p[-1]);
                double b=p[-1]-2.5*p[0]+2*p[1]-.5*p[2];
                double a=.5*(p[2]-p[-1])+1.5*(p[0]-p[1]);
                double f=((a*z+b)*z+c)*z+p[0];
                double derivative=(3*a*z+2*b)*z+c;
                xx+=derivative*derivative;
                xy+=(wave[i]-f)*derivative;
            }
            if(xx<1.e-15)return {};
            lag=std::clamp(lag+std::clamp(xy/xx,-.65,.65),best-.99,best+.99);
        }
        const double pitch=clock/lag;
        if(pitch<63.9||pitch>981.)return {};
        const double confidence=std::clamp(1.-difference[best],0.,1.);
        return {pitch,confidence};
    }
    Complex interpolate(double pos) const noexcept {
        const int base=int(std::floor(pos));
        return cubic(asPair(sample(base-1)),asPair(sample(base)),asPair(sample(base+1)),
                     asPair(sample(base+2)),pos-base);
    }
    double coherentPart(int ahead,double period) const noexcept {
        // Check the whole interval on either side of the anchor. An
        // isolated plosive inside an otherwise periodic window must disable
        // *both* adjacent tables, not get recognized as a vocal partial.
        double peak=0,error=0,all=0,residual=0;
        int zeros=0;
        for(int i=ahead-hop;i<=ahead+hop;i++){
            const Stereo v=sample(i);
            if(v.l==0&&v.r==0){
                if(++zeros>=3)return 0;
            }else zeros=0;
            const auto x=asPair(v);
            const auto predicted=.5*(interpolate(i-period)+interpolate(i+period));
            double power=std::norm(x);
            double diff=std::norm(x-predicted);
            peak=std::max(peak,power);error=std::max(error,diff);
            all+=power;residual+=diff;
        }
        auto fade=[](double t){
            const auto x=std::clamp(t,0.,1.);return 1.-x*x*(3.-2.*x);
        };
        if(peak<1.e-10||all<1.e-10)return 0;
        return fade((error/peak-.075)/.14)*fade((residual/all-.025)/.1);
    }
    Analysis analyze(int ahead) noexcept {
        Analysis frame{};
        frame.pitch=estimate(ahead);
        if(!frame.pitch.valid())return frame;
        // A 2-period Hann window is folded into one pitch-synchronous
        // cycle. The table origin is the exact current input frame.
        const double period=rate/frame.pitch.hz;
        frame.stability=coherentPart(ahead,period);
        if(frame.stability==0)return frame;
        for(int j=0;j<cycleSize;j++){
            const double x=double(j)/cycleSize;
            const double weight=.5+.5*std::cos(tau*x);
            frame.cycle[j]=weight*interpolate(ahead+x*period)+
                           (1.-weight)*interpolate(ahead+(x-1.)*period);
        }
        return frame;
    }
    void envelope(Analysis& frame,double shift,double formant) noexcept {
        if(!frame.pitch.valid()||frame.stability==0)return;
        auto& table=frame.cycle;
        const double pitchRatio=std::exp2(shift/12.);
        const auto mapping=std::exp2((shift-formant)/12.);
        const auto limit=std::min(maxPartial,int(rate*.48/frame.pitch.hz));
        const auto outLimit=std::min(maxPartial,int(rate*.48/(frame.pitch.hz*pitchRatio)));
        // Frequency-dependent gain is common to L/R. Keep harmonic phase
        // and inter-channel relationships instead of synthesizing a carrier.
        transform.run(table,false);
        std::array<StereoPartial,maxPartial+2> partials{};
        double total=0;
        for(int k=1;k<=limit;++k){
            const auto upper=table[k],lower=std::conj(table[cycleSize-k]);
            auto& bin=partials[k];
            bin.left=(upper+lower)/double(cycleSize);
            bin.right=(upper-lower)*Complex{0.,-1./cycleSize};
            const double power=std::norm(bin.left)+std::norm(bin.right);
            bin.level=std::sqrt(power);total+=power;
        }
        table.fill({});
        if(total<1.e-15)return;
        // A single resolved partial has no independently identifiable
        // formants. Preserve its amplitude across up/down transposition.
        const bool sinusoid=partials[1].level*partials[1].level>.996*total;
        const auto& fundamental=partials[1];
        // A shared phase increment from adjacent harmonics is invariant to
        // channel order and polarity. Picking one channel's fundamental
        // here would flip even synthesized harmonics for anti-phase input.
        Complex principal{};
        for(int k=2;k<=limit;k++){
            principal+=partials[k].left*std::conj(partials[k-1].left)
                      +partials[k].right*std::conj(partials[k-1].right);
        }
        const auto phase=std::abs(principal)>1.e-5*total?principal/std::abs(principal):Complex{1.,0.};
        Complex anchor{1.,0.};
        double energy=0;
        for(int h=1;h<=outLimit;h++){
            const double source=sinusoid?h:h*mapping;
            const int k=int(source);
            auto& bin=partials[h];
            double target=k>limit?0.:std::lerp(partials[k].level,partials[k+1].level,source-k);
            if(h==1)target=std::max(target,.42*fundamental.level);
            Complex left,right;
            if(bin.level>std::max(1.e-9,std::sqrt(total)*.0004)){
                left=bin.left*(target/bin.level);right=bin.right*(target/bin.level);
            }else if(target>0){
                // If this harmonic was absent, transfer the nearest
                // measured stereo shape and rotate by the fundamental.
                int near=std::clamp(int(std::round(source)),1,limit);
                const auto& ref=partials[near];
                if(fundamental.level>1.e-8){
                    left=fundamental.left*anchor*(target/fundamental.level);
                    right=fundamental.right*anchor*(target/fundamental.level);
                }else if(ref.level>1.e-8){
                    left=ref.left*(target/ref.level);right=ref.right*(target/ref.level);
                }
            }
            anchor*=phase;
            energy+=std::norm(left)+std::norm(right);
            table[h]=.5*(left+Complex(0,1)*right);
            table[cycleSize-h]=.5*(std::conj(left)+Complex(0,1)*std::conj(right));
        }
        const double gain=std::clamp(std::sqrt(total/std::max(energy,1.e-15)),.32,2.4);
        transform.run(table,true);
        for(auto& x:table)x*=gain;
    }
    Stereo render(const EventFrame& f) noexcept {
        const bool first=!initialized;
        if(!tick){
            a=initialized?b:analyze(0);b=analyze(hop);initialized=true;
        }
        const double pos=double(tick)/hop;
        const auto& pitch=pos<.5?a.pitch:b.pitch;
        const double hz=a.pitch.valid()&&b.pitch.valid()?
            std::lerp(a.pitch.hz,b.pitch.hz,pos):pitch.hz;
        control.tune(f,hz,rate);
        meters.noteActive=f.midi>=0;
        meters.midiNote=meters.noteActive?int(std::lround(f.midi)):-1;
        meters.chromaticNote=control.chromatic<0?-1:int(control.chromatic);
        meters.voiced=pitch.valid();
        meters.confidence=float(pitch.confidence);
        meters.inputHz=float(hz);
        meters.targetHz=float(control.destination);
        meters.appliedSemitones=float(control.shift);
        if(!tick){
            if(first)envelope(a,control.shift,f.p.formantSemitones);
            envelope(b,control.shift,f.p.formantSemitones);
        }
        const bool requested=std::abs(control.shift)>1.e-5||std::abs(f.p.formantSemitones)>1.e-5;
        const auto ramp=1./(.004*rate);
        wet=std::clamp(wet+(requested&&pitch.valid()?ramp:-ramp),0.,1.);
        Stereo y=f.audio;
        if(wet>0&&(a.pitch.valid()||b.pitch.valid())){
            const auto start=a.pitch.valid()?a.pitch.hz:b.pitch.hz;
            const auto end=b.pitch.valid()?b.pitch.hz:a.pitch.hz;
            const double distance=.5*(start+end)*hop/rate;
            const double phase=delta+tick*(start+(end-start)*.5*pos)/rate;
            const auto w=pos*pos*(3.-2.*pos);
            const auto wa=a.stability*(1.-w);
            const auto wb=b.stability*w;
            auto result=wa*atPhase(a.cycle,phase)+wb*atPhase(b.cycle,phase-distance);
            const auto blend=wet*wet*(3.-2.*wet);
            const double dry=1.-blend*(wa+wb);
            y={float(f.audio.l*dry+result.real()*blend),float(f.audio.r*dry+result.imag()*blend)};
            const double input=std::lerp(start,end,(tick+.5)/hop);
            delta+=(std::exp2(control.shift/12.)-1.)*input/rate;
            delta-=std::floor(delta);
        }else delta=0;
        if(++tick==hop)tick=0;
        return y;
    }
    Stereo step(Stereo x) noexcept {
        if(!std::isfinite(x.l))x.l=0;
        if(!std::isfinite(x.r))x.r=0;
        ring[write]={x,config,keys?held[keys-1].midi:-1.f,phrase};
        Stereo y{};
        if(warm<delay)++warm;
        else {
            const EventFrame& f=ring[index(0)];
            y=render(f);
            if(history<delay)++history;
        }
        if(++write==capacity)write=0;
        return y;
    }
};

Engine::Engine() noexcept=default;
Engine::~Engine()=default;
Engine::Engine(Engine&&) noexcept=default;
Engine& Engine::operator=(Engine&& other) noexcept {swap(other);return *this;}
void Engine::swap(Engine& other) noexcept {state_.swap(other.state_);}
bool Engine::prepare(uint32_t rate) noexcept {
    if(!latencyFor(rate))return false;
    try{
        auto s=std::make_unique<State>(rate);
        if(state_)s->config=state_->config;
        state_.swap(s);return true;
    }catch(...){return false;}
}
uint32_t Engine::latencyFrames() const noexcept{return state_?uint32_t(state_->delay):0;}
std::size_t Engine::storageBytes() const noexcept {
    return state_?sizeof(State)+sizeof(EventFrame)*std::size_t(state_->capacity):0;
}
void Engine::reset() noexcept {if(state_)state_->clear();}
void Engine::panic() noexcept {if(state_)state_->keys=0;}
void Engine::setParameters(const Parameters& p) noexcept {
    if(!state_)return;
    state_->config={clean(p.transposeSemitones,-12,12),clean(p.formantSemitones,-12,12),
        clean(p.correction,0,1,1),clean(p.speedMs,0,500,35),clean(p.glideMs,0,500,25),p.chromatic,
        std::clamp(p.tonic,0,11),std::clamp(p.scale,0,3)};
}
Parameters Engine::parameters() const noexcept{return state_?state_->config:Parameters{};}
void Engine::noteOn(uint32_t id,float midi,uint32_t lane) noexcept {if(state_)state_->on(id,midi,lane);}
void Engine::noteOff(uint32_t id,uint32_t lane) noexcept {if(state_)state_->off(id,lane);}
void Engine::process(const float* in,float* out,uint32_t frames) noexcept {
    if(!out)return;
    for(uint32_t i=0;i<frames;i++){
        Stereo x=in?Stereo{in[0],in[1]}:Stereo{};
        if(in)in+=2;
        auto y=state_?state_->step(x):Stereo{};
        *out++=y.l;*out++=y.r;
    }
}
Telemetry Engine::telemetry() const noexcept {return state_?state_->meters:Telemetry{};}
} // namespace neptunia
