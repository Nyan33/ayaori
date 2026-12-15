// SPDX-License-Identifier: GPL-3.0-only
#include "media.hpp"
#include "reference/io.hpp"
#include <chrono>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>
namespace ayaori::sdk {
namespace {
using ay::check;
void key_ok(const std::string& k) {
    check(k.size()==64 && std::all_of(k.begin(),k.end(),[](char c){
        return (c>='0'&&c<='9')||(c>='a'&&c<='f');}),"invalid media digest");
}
void directory(const fs::path& root) {
    check(root.is_absolute() && !fs::is_symlink(root) && fs::is_directory(root) &&
          fs::canonical(root)==root,"use a local canonical project directory");
}
void match(const fs::path& path,std::span<const uint8_t> want) {
    check(!fs::is_symlink(path) && fs::is_regular_file(path) && fs::file_size(path)==want.size(),
          "media size differs");
    std::ifstream in(path,std::ios::binary);
    std::array<uint8_t,65536> chunk{};
    while(!want.empty()){
        const auto n=std::min(want.size(),chunk.size());
        check(in.read(reinterpret_cast<char*>(chunk.data()),std::streamsize(n)) &&
              std::equal(want.begin(),want.begin()+n,chunk.begin()),"media content differs");
        want=want.subspan(n);
    }
    check(in.peek()==std::char_traits<char>::eof(),"media changed size");
}
// Private, per-operation sibling directory. Never remove a path we didn't create.
struct Stage {
    fs::path folder,file;
    explicit Stage(const fs::path& root):
        folder(root/(".ayaori-import-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()))),
        file(folder/"bank") {check(fs::create_directory(folder),"cannot create private staging folder");}
    ~Stage(){std::error_code ec;fs::remove(file,ec);fs::remove(folder,ec);}
};
void publish(const fs::path& project,const Bank& bank,uint64_t quota) {
    uint64_t used=bank.bytes().size();size_t count=0;
    check(used<=quota,"project media quota exceeded");
    directory(project);
    const auto root=project/"media";
    if(!fs::exists(root))fs::create_directory(root);
    directory(root);
    const auto path=root/(bank.key()+".bin");
    check(!fs::is_symlink(path),"invalid media symlink");
    if(fs::exists(path)){match(path,bank.bytes());return;}
    for(auto& child:fs::directory_iterator(root)) {
        check(++count<4096 && !child.is_symlink() && child.is_regular_file(),"invalid media directory");
        auto bytes=child.file_size();
        check(bytes<=quota-used,"project media quota exceeded");used+=bytes;
    }
    Stage stage(project);
    std::ofstream out(stage.file,std::ios::binary);
    out.write(reinterpret_cast<const char*>(bank.bytes().data()),std::streamsize(bank.bytes().size()));
    out.close();check(bool(out),"bank write failed");
    match(stage.file,bank.bytes());
    // Publish without replacing a file that might have arrived between
    // verification and this operation (another open Studio or a sync tool).
    // The staging file and destination are on one local filesystem.
    std::error_code linkError;
    fs::create_hard_link(stage.file,path,linkError);
    if(linkError){
        check(fs::exists(path) && !fs::is_symlink(path),
              "cannot publish the bank; use a local NTFS, APFS or Linux filesystem");
        match(path,bank.bytes());
    }
}
}
Bank::Bank(State source):data(std::move(source)),hex(ay::digest(data)) {
    ref.size=sizeof(ref);ref.bytes=data.size();ref.data=data.data();
    auto nibble=[](char c){return c<='9'?c-'0':10+c-'a';};
    for(size_t j=0;j<32;j++)ref.sha256[j]=uint8_t(nibble(hex[2*j])*16+nibble(hex[2*j+1]));
}
BankPtr Bank::read(const fs::path& path,size_t limit){
    check(path.is_absolute() && !fs::is_symlink(path) && fs::is_regular_file(path) &&
          fs::canonical(path)==path,"explicit canonical bank path required");
    return BankPtr(new Bank(ay::readBounded(path,std::min(limit,size_t(AY_MAX_MEDIA_V2)))));
}
BankPtr Bank::copy(std::span<const uint8_t> source){
    check(source.data() && !source.empty() && source.size()<=AY_MAX_MEDIA_V2,"invalid media size");
    return BankPtr(new Bank(State(source.begin(),source.end())));
}
struct MediaStore::Worker {
    fs::path project;
    uint64_t quota;
    std::mutex guard;
    std::condition_variable ready;
    std::deque<std::packaged_task<BankPtr()>> jobs;
    bool stopping=false;
    std::thread thread;
    Worker(fs::path p,uint64_t q):project(std::move(p)),quota(q),thread([this]{
        while(true){
            std::packaged_task<BankPtr()> task;
            {
                std::unique_lock lock(guard);
                ready.wait(lock,[this]{return stopping||!jobs.empty();});
                if(jobs.empty())return;
                task=std::move(jobs.front());jobs.pop_front();
            }
            task();
        }
    }){}
    ~Worker(){
        {std::lock_guard lock(guard);stopping=true;}
        ready.notify_one();thread.join();
    }
    std::future<BankPtr> submit(std::packaged_task<BankPtr()> task) {
        auto result=task.get_future();
        {
            std::lock_guard lock(guard);
            check(!stopping && jobs.size()<4,"project media worker busy");
            jobs.emplace_back(std::move(task));
        }
        ready.notify_one();return result;
    }
};
MediaStore::MediaStore(const fs::path& project,uint64_t quota) {
    directory(project);check(quota>0,"positive media quota required");
    worker=std::make_unique<Worker>(project,quota);
}
MediaStore::~MediaStore()=default;
std::future<BankPtr> MediaStore::import_file(fs::path selected) {
    return worker->submit(std::packaged_task<BankPtr()>(
        [project=worker->project,quota=worker->quota,file=std::move(selected)] {
            auto bank=Bank::read(file,size_t(std::min<uint64_t>(AY_MAX_MEDIA_V2,quota)));
            publish(project,*bank,quota);return bank;
        }));
}
std::future<BankPtr> MediaStore::open(std::string key) {
    return worker->submit(std::packaged_task<BankPtr()>(
        [project=worker->project,quota=worker->quota,k=std::move(key)] {
            key_ok(k);directory(project);const auto root=project/"media";directory(root);
            auto bytes=ay::readBounded(root/(k+".bin"),size_t(std::min<uint64_t>(AY_MAX_MEDIA_V2,quota)));
            BankPtr bank(new Bank(std::move(bytes)));
            check(bank->key()==k,"wrong bank digest");return bank;
        }));
}
std::future<BankPtr> MediaStore::persist(BankPtr bank){
    return worker->submit(std::packaged_task<BankPtr()>(
        [project=worker->project,quota=worker->quota,bank=std::move(bank)]{
            check(bool(bank),"no prepared media");
            publish(project,*bank,quota);
            return bank;
        }));
}
bool Instance::bind(BankPtr bank) {
    if(!api().bind || api().bind(data,bank?&bank->view():nullptr)!=AY_OK)return false;
    media=std::move(bank);return true;
}
} // namespace ayaori::sdk
