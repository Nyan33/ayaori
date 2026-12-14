// SPDX-License-Identifier: GPL-3.0-only
#include "plugin_data.hpp"
#include <array>
#include <fstream>
#include <iostream>
#include <thread>
#ifndef _WIN32
#include <csignal>
#include <sys/resource.h>
#endif
using namespace ayaori::portable;
static void check(bool valid,const char* why) { if (!valid) throw std::runtime_error(why); }
template<class F> void reject(F f) {
    try {f();} catch (const std::exception&) { return; }
    throw std::runtime_error("Expected refusal");
}
std::string read(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}
int main(int argc,char** argv) try {
    check(argc == 2, "Pass build scratch directory");
    const auto base = fs::absolute(argv[1]) / detail::stageName();
    constexpr std::array<unsigned char, 5> payload{'h','e','l','l','o'};
    constexpr std::array<unsigned char, 5> other{'w','o','r','l','d'};
    constexpr auto P = Kind::Presets, F = Kind::Files;
    for (auto s : {"C:/A", "c:/foo", "C:\\", "E:relative", "D:/a:stream", "\\\\server\\share",
                   "//remote/share", "\\\\?\\C:\\foo", "\\\\.\\D:\\a", "file://d:/", "/"})
        check(!detail::windowsDrive(s), "Windows unsafe path accepted");
    check(detail::windowsDrive("D:/Audio 1") && detail::windowsDrive("e:\\Portable"), "Valid drive");
    for (auto s : {"", ".a", "foo.", "foo ", ".", "..", "aux", "COm2.txt", "NUL.aypreset",
                   "LPT0", "CONOUT$", "PRN .txt", "foo|bar", "a:b", "a\nb", "LPT\xc2\xb9"})
        check(!detail::safeName(s), "Unsafe DOS name");
    std::cout << "Windows spelling: drive/UNC/ADS/device names rejected\n";
#ifdef _WIN32
    if (!detail::windowsDrive(detail::utf8(base))) {
        reject([&]{Location::builtin(base, "com.test").saveNew(P,"Test.kinu",payload);});
        check(!fs::exists(base), "Must not write to C:");
        std::cout<<"Writes intentionally refused on this drive. Re-run on writable non-C: storage for I/O tests.\n";
        return 0;
    }
#endif
#ifndef _WIN32
    for (auto s: {"/mnt/c", "/mnt//C/presets", "/cygdrive/c/", "/cygdrive//C/d", "//host/share"})
        reject([&]{detail::parentPolicy(s);});
#endif
    check(fs::create_directories(base), "Fresh test root");
    auto home=base/"Instruments One";
    auto pkg = home / "Nessie.ayplug";
    auto pkg2 = base/"Other copy"/"Nessie.ayplug";
    fs::create_directories(pkg);
    fs::create_directories(pkg2);
    std::ofstream(pkg/"manifest.json") << "manifest";
    std::ofstream(pkg/"Nessie.so") << "original";
    const auto loc = Location::external(pkg, "org.ayaori.nessie");
    const auto copy = Location::external(pkg2, "org.ayaori.nessie");
    const auto builtin = Location::builtin(home, "org.ayaori.kinu");
    const auto preset = home/"Nessie.ayplug.data"/"org.ayaori.nessie"/"Presets";
    check(loc.directory() == preset && !loc.present() && !fs::exists(preset.parent_path().parent_path()),
          "Lookups must not create data");
    for (auto malformed : {"", "x", "org.bad.", ".id", "org..id", "org.a/b", "org.a:b", "org.a\\b"})
        reject([&]{Location::external(pkg,malformed);});
    for (auto name : {"", ".", "..", "../escape", "/absolute", "sub/file", "file\\split", "a:stream",
                      ".hidden", "LPT1.kinu", "A\tB.kinu", "file. ", "foo."})
        reject([&]{loc.saveNew(P,name,payload);});
    for (auto dir : {home/"..", pkg, home/"../Instruments One", fs::path("relative")})
        reject([&]{loc.at(dir).saveNew(P,"bad.kinu",payload);});
    reject([&]{loc.saveNew(P,"empty",{});});
    check(!fs::exists(preset.parent_path().parent_path()), "Refusal created directories");
    auto name = fs::path(u8"Пэд Café.aypreset");
    auto first = loc.saveNew(P,name,payload);
    check(first == preset/name && loc.present() && read(first)=="hello", "Default save");
    reject([&]{loc.saveNew(P,name,other);});
    auto second = copy.saveNew(P,name,other);
    check(read(second)=="world" && read(first)=="hello", "Independent copies");
    check(read(loc.saveNew(F,"Session.pcm",other))=="world" && !fs::exists(preset/"Session.pcm"), "Auxiliary isolation");
    check(builtin.saveNew(P,"Local.kinu",payload)==home/"Ayaori.data"/"Plugins"/"org.ayaori.kinu"/"Presets"/"Local.kinu",
          "Built-in root");
    check(read(pkg/"manifest.json")=="manifest" && read(pkg/"Nessie.so")=="original" &&
          std::distance(fs::directory_iterator(pkg),fs::directory_iterator())==2, "Package modified");
    std::cout << "Pure resolution, unsafe inputs, same-ID copies, payloads, native/built-in isolation OK\n";

    // Multiple simultaneous Save New operations can publish exactly one whole payload.
    std::atomic<int> success{0};
    std::array<std::thread,8> writers;
    for (size_t i=0;i<writers.size();++i) writers[i]=std::thread([&,i]{
        try {
            std::vector<unsigned char> data(256*1024,static_cast<unsigned char>(i+1));
            loc.saveNew(P,"Racing.aypreset",data);
            ++success;
        } catch (const std::exception&) {}
    });
    for (auto& thread : writers) thread.join();
    auto race = read(preset/"Racing.aypreset");
    check(success==1 && race.size()==256*1024 && race.front()>=1 && race.front()<=8 &&
          std::all_of(race.begin(),race.end(),[&](char c){return c==race.front();}),"Atomic no-clobber");
    for (auto& file : fs::directory_iterator(preset)) check(file.path().extension()!=".tmp","Staging leak");
    std::cout << "8-way collision: exactly one complete 256 KiB payload, no staging remnants\n";
#ifndef _WIN32
    // A real short write: limit this test process to three bytes per file.
    struct rlimit prior{};
    check(::getrlimit(RLIMIT_FSIZE,&prior)==0 && prior.rlim_cur>3, "File size limit");
    auto limit=prior;limit.rlim_cur=3;
    auto old=std::signal(SIGXFSZ,SIG_IGN);
    check(old!=SIG_ERR && ::setrlimit(RLIMIT_FSIZE,&limit)==0,"Install short write");
    reject([&]{loc.saveNew(P,"Partial.aypreset",payload);});
    check(::setrlimit(RLIMIT_FSIZE,&prior)==0,"Restore size limit");
    std::signal(SIGXFSZ,old);
    check(!fs::exists(preset/"Partial.aypreset"), "Partially written file exposed");
    for (auto& file : fs::directory_iterator(preset)) check(file.path().extension()!=".tmp","Short-write staging leak");
    std::cout << "Forced real short write: no destination or staging remnant\n";
    fs::create_directory_symlink(home,base/"alias");
    reject([&]{loc.at(base/"alias").saveNew(P,"alias.aypreset",other);});
    check(!fs::exists(preset/"alias.aypreset"), "Followed parent link");
    fs::create_symlink(pkg/"Nessie.so",preset/"secret.aypreset");
    fs::create_symlink(home/"missing",preset/"dangling.aypreset");
    reject([&]{loc.saveNew(P,"secret.aypreset",other);});
    reject([&]{loc.saveNew(P,"dangling.aypreset",other);});
    check(read(pkg/"Nessie.so")=="original" && !fs::exists(home/"missing"),"Link overwrite");
    const auto shadow=base/"shadow";
    fs::create_directory(shadow);
    fs::create_directory_symlink(pkg,shadow/"Nessie.ayplug.data");
    reject([&]{loc.at(shadow).saveNew(P,"oops.aypreset",payload);});
    check(!fs::exists(pkg/"org.ayaori.nessie"), "Created files inside package");
    fs::permissions(preset,fs::perms::owner_read|fs::perms::owner_exec);
    reject([&]{loc.saveNew(P,"readonly.aypreset",other);});
    check(!fs::exists(preset/"readonly.aypreset") && read(first)=="hello", "Read-only destination changed");
    fs::permissions(preset,fs::perms::owner_all);
    fs::permissions(shadow,fs::perms::owner_read|fs::perms::owner_exec);
    reject([&]{builtin.at(shadow).saveNew(P,"readonly.kinu",other);});
    check(!fs::exists(shadow/"Ayaori.data"), "Read-only base wrote a folder");
    fs::permissions(shadow,fs::perms::owner_all);
    std::cout << "Linked parent, package redirection, existing and dangling links, read-only roots rejected\n";
#endif
    auto moved = base/"Moved folder";
    fs::rename(home,moved);
    auto relocated = Location::external(moved/"Nessie.ayplug","org.ayaori.nessie");
    check(relocated.present() && read(relocated.directory()/name)=="hello" &&
          read(relocated.directory(F)/"Session.pcm")=="world" && !loc.present(), "Relocation");
    reject([&]{loc.saveNew(P,name,other);});
    check(!fs::exists(home),"Recreated missing install");
    fs::remove_all(base); // unique, owned scratch subtree; filesystem does not follow symlinks
    std::cout << "Moved portable tree resolves both files; missing install not recreated\n";
    return 0;
} catch(const std::exception& e){std::cerr << "FAIL: " << e.what() << '\n';return 1;}
