// SPDX-License-Identifier: GPL-3.0-only
#include "catalog.hpp"
#include <algorithm>
#include <charconv>
#include <fstream>
#include <map>
#include <array>
#include <utility>
#include <stdexcept>
namespace ayaori::sdk {
std::string_view reason(Status s) noexcept {
    switch(s) {
    case Status::ok:return "ready";
    case Status::legacy:return "legacy-abi1";
    case Status::bad_path:return "unsafe-path";
    case Status::missing_manifest:return "missing-manifest";
    case Status::oversize:return "manifest-too-large";
    case Status::malformed:return "invalid-manifest";
    case Status::unsupported_abi:return "unsupported-abi";
    case Status::unsupported_target:return "unsupported-target";
    case Status::missing_module:return "missing-module";
    case Status::duplicate:return "duplicate-id";
    case Status::io_error:return "io-error";
    case Status::too_many_entries:return "directory-too-large";
    }
    return "unknown";
}
std::string_view platform() noexcept {
#if defined(__ANDROID__) && defined(__aarch64__)
    return "android-arm64";
#elif defined(_WIN32) && (defined(_M_X64) || defined(__x86_64__))
    return "windows-x86_64";
#elif defined(__linux__) && defined(__x86_64__) && !defined(__ANDROID__)
    return "linux-x86_64";
#elif defined(__linux__) && defined(__aarch64__)
    return "linux-arm64";
#else
    return "unsupported";
#endif
}
namespace {
struct Bad {};
void need(bool good) { if(!good)throw Bad{}; }
bool digit(char c) { return '0'<=c && c<='9'; }
bool lower(char c) {return 'a'<=c && c<='z';}
bool letter(char c){return lower(c)||(c>='A'&&c<='Z');}
bool stem(std::string_view value) {
    if(value.empty()||value.size()>63||!letter(value.front()))return false;
    for(char c:value)if(!(letter(c)||digit(c)||c=='-'||c=='_'))return false;
    return true;
}
bool identifier(std::string_view value) {
    if(value.empty()||value.size()>127)return false;
    bool start=true;int dots=0;char prev=0;
    for(char c:value) {
        if(start&&!lower(c))return false;
        if(c=='.'){if(prev=='-')return false;++dots;}
        else if(!lower(c)&&!digit(c)&&c!='-')return false;
        start=c=='.';prev=c;
    }
    return !start && prev!='-' && dots>=2;
}
bool version(std::string_view v) {
    for(int i=0;i<3;i++) {
        const auto n=v.find('.');
        if((n==std::string_view::npos)!=(i==2))return false;
        auto part=v.substr(0,n);
        if(part.empty()||part.size()>5||(part[0]=='0'&&part.size()!=1))return false;
        unsigned value=0;
        for(char c:part){if(!digit(c))return false;value=value*10+unsigned(c-'0');}
        if(value>65535)return false;
        if(i<2)v.remove_prefix(n+1);
    }
    return true;
}
void append(std::string& out,unsigned c) {
    // Metadata labels are single-line, printable UTF-8. Reject bidi overrides.
    need(c>=32 && !(c>=127&&c<=159) && c<=0x10ffff && !(c>=0xd800&&c<=0xdfff) &&
         !(c>=0x2028&&c<=0x202e) && !(c>=0x2066&&c<=0x2069));
    if(c<128)out+=char(c);
    else {
        if(c>=65536){out+=char(240|(c>>18));out+=char(128|((c>>12)&63));}
        else if(c>=2048)out+=char(224|(c>>12));
        else out+=char(192|(c>>6));
        if(c>=2048)out+=char(128|((c>>6)&63));
        out+=char(128|(c&63));
    }
}
enum class Kind { text, integer, boolean };
struct Item { Kind kind;std::string value; };
struct Parser {
    std::string_view src;
    void space(){while(!src.empty() && std::string_view(" \n\t\r").find(src.front())!=src.npos)src.remove_prefix(1);}
    bool take(char c){if(src.empty()||src.front()!=c)return false;src.remove_prefix(1);return true;}
    unsigned byte(){need(!src.empty());unsigned c=static_cast<unsigned char>(src.front());src.remove_prefix(1);return c;}
    unsigned hex4() {
        unsigned n=0;
        for(int i=0;i<4;i++){
            unsigned c=byte();unsigned v= c>='0'&&c<='9'?c-'0':c>='a'&&c<='f'?c-'a'+10:
                c>='A'&&c<='F'?c-'A'+10:16;
            need(v<16);n=n*16+v;
        }
        return n;
    }
    std::string text() {
        need(take('"'));std::string out;
        while(!take('"')) {
            auto c=byte();
            if(c=='\\') {
                c=byte();
                if(c=='u'){
                    c=hex4();
                    if(c>=0xd800&&c<=0xdbff){
                        need(take('\\')&&take('u'));auto d=hex4();need(d>=0xdc00&&d<=0xdfff);
                        c=0x10000+((c-0xd800)<<10)+(d-0xdc00);
                    }
                } else need(c=='"'||c=='/'||c=='\\');
            } else if(c>=128) {
                need(c>=194&&c<=244);
                unsigned count=c<224?1:c<240?2:3;
                c&=count==1?31u:count==2?15u:7u;
                for(unsigned j=0;j<count;j++){auto next=byte();need((next&192)==128);c=(c<<6)|(next&63);}
                need(c>=(count==1?128u:count==2?2048u:65536u));
            }
            append(out,c);need(out.size()<=128);
        }
        return out;
    }
    Item item() {
        space();need(!src.empty());
        if(src.front()=='"')return {Kind::text,text()};
        for(auto literal:{std::string_view("true"),std::string_view("false")})
            if(src.starts_with(literal)){src.remove_prefix(literal.size());return {Kind::boolean,std::string(literal)};}
        auto n=src.find_first_not_of("0123456789");
        need(n>=1&&n<=10&&(n==1||src.front()!='0'));
        auto num=std::string(src.substr(0,n));src.remove_prefix(n);return {Kind::integer,std::move(num)};
    }
    std::map<std::string,Item> read() {
        std::map<std::string,Item> fields;
        space();need(take('{'));
        do {
            space();auto key=text();space();need(take(':'));
            need(fields.size()<13 && fields.emplace(key,item()).second);space();
        }while(take(','));
        need(take('}'));space();need(src.empty());return fields;
    }
};
bool safe(const fs::path& dir) {
    return dir.is_absolute() && !fs::is_symlink(dir) && fs::is_directory(dir) && fs::canonical(dir)==dir;
}
}
Result parse(std::string_view manifest,std::string_view target) {
    Result out;
    if(manifest.size()>manifest_limit){out.status=Status::oversize;return out;}
    try {
        auto fields=Parser{manifest}.read();
        auto get=[&](const char* key,Kind kind=Kind::text) {
            auto it=fields.find(key);
            need(it!=fields.end() && it->second.kind==kind && !it->second.value.empty());
            return it->second.value;
        };
        auto number=[&](const char* key) {
            auto s=get(key,Kind::integer);std::uint32_t result{};
            auto r=std::from_chars(s.data(),s.data()+s.size(),result);
            need(r.ec==std::errc{} && r.ptr==s.data()+s.size());return result;
        };
        Metadata m;
        need(get("format")=="ayplug");m.abi=number("abi");
        if(m.abi!=1&&m.abi!=2){out.status=Status::unsupported_abi;return out;}
        m.id=get("id");m.module=get("module");m.sha256=get("sha256");m.target=get("target");
        need(identifier(m.id) && m.sha256.size()==64 && std::all_of(m.sha256.begin(),m.sha256.end(),
            [](char c){return digit(c)||(c>='a'&&c<='f');}));
        const bool win=m.target=="windows-x86_64";
        if(!win&&m.target!="linux-x86_64"&&m.target!="linux-arm64"&&m.target!="android-arm64") {
            out.status=Status::unsupported_target;return out;
        }
        const std::string suffix=win?".dll":".so";
        need(m.module.ends_with(suffix));
        const auto key=m.module.substr(0,m.module.size()-suffix.size());
        need(stem(key));
        if(m.abi==1) {
            need(fields.size()==6 && ((key=="Nessie" && m.id=="org.ayaori.nessie") ||
                                      (key=="Ginny" && m.id=="org.ayaori.ginny")));
            m.name=key;m.vendor="Ayaori";m.role="instrument";m.outputs=2;m.midi=true;
        } else {
            need(fields.size()==13);
            m.name=get("name");m.vendor=get("vendor");m.role=get("role");m.version=get("version");
            m.inputs=number("inputs");m.outputs=number("outputs");m.midi=get("midi",Kind::boolean)=="true";
            need(m.name.size()<=96 && m.vendor.size()<=96 && m.name.find_first_not_of(' ')!=std::string::npos &&
                 m.vendor.find_first_not_of(' ')!=std::string::npos && version(m.version) && m.outputs==2 &&
                 ((m.role=="instrument" && m.inputs==0)||(m.role=="effect" && m.inputs==2)));
        }
        out.status=m.target!=target?Status::unsupported_target:m.abi==1?Status::legacy:Status::ok;
        out.meta=std::move(m);
    } catch(const Bad&) { out.status=Status::malformed; }
    return out;
}
Result inspect(const fs::path& package,std::string_view target) {
    Result out;out.package=package;
    try {
        if(package.extension()!=".ayplug" || !safe(package) || !stem(package.stem().string())) {
            out.status=Status::bad_path;return out;
        }
        auto file=package/"manifest.json";
        if(fs::is_symlink(file)){out.status=Status::bad_path;return out;}
        if(!fs::is_regular_file(file)){out.status=Status::missing_manifest;return out;}
        std::array<char,manifest_limit+1> bytes{};
        std::ifstream in(file,std::ios::binary);
        in.read(bytes.data(),std::streamsize(bytes.size()));
        if(in.bad()||(!in.eof()&&in.fail())){out.status=Status::io_error;return out;}
        out=parse({bytes.data(),std::size_t(in.gcount())},target);out.package=package;
        if(out.status==Status::ok||out.status==Status::legacy) {
            const auto mod=package/out.meta.module;
            if(package.stem()!=mod.stem() || fs::is_symlink(mod))out.status=Status::bad_path;
            else if(!fs::is_regular_file(mod))out.status=Status::missing_module;
        }
    } catch(const fs::filesystem_error&) {out.status=Status::io_error;}
    return out;
}
std::vector<Result> catalog(const fs::path& directory,std::string_view target) {
    std::vector<Result> entries;
    try {
        if(!safe(directory))return {{directory,Status::bad_path,{}}};
        std::size_t count=0;
        for(auto& child:fs::directory_iterator(directory)) {
            if(++count>directory_limit)return {{directory,Status::too_many_entries,{}}};
            if(child.path().extension()==".ayplug")entries.push_back(inspect(child.path(),target));
        }
    } catch(const fs::filesystem_error&) {return {{directory,Status::io_error,{}}};}
    std::sort(entries.begin(),entries.end(),[](auto& a,auto& b){return a.package<b.package;});
    std::map<std::string,std::size_t> first;
    for(std::size_t i=0;i<entries.size();i++) {
        auto& e=entries[i];
        if(e.status!=Status::ok&&e.status!=Status::legacy)continue;
        auto [it,unique]=first.emplace(e.meta.id,i);
        if(!unique)entries[it->second].status=e.status=Status::duplicate;
    }
    return entries;
}
} // namespace ayaori::sdk
