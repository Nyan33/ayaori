// SPDX-License-Identifier: GPL-3.0-only
#include "output_codec.hpp"
#include "wave_header.hpp"
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#else
#include <QLibrary>
#endif
#include <sstream>

namespace ui::bounce {
using namespace ayaori;
QString codecRoot(){return QDir(QCoreApplication::applicationDirPath()).filePath("codecs");}
namespace {
void require(bool ok,const char* why){if(!ok)throw std::runtime_error(why);}
[[noreturn]] void ioFailure(QFile& out){
    if(out.error()==QFileDevice::NoError || out.error()==QFileDevice::UnspecifiedError)
        throw std::runtime_error("Incomplete write. Check free space and write permissions.");
    throw std::runtime_error(("Cannot complete output: "+out.errorString()).toStdString());
}
struct File:Writer {
    QFile out;
    explicit File(const QString& path):out(path){
        if(!out.open(QIODevice::ReadWrite|QIODevice::NewOnly))ioFailure(out);
    }
    void bytes(const void* data,qint64 count){
        if(count>0 && out.write(static_cast<const char*>(data),count)!=count)ioFailure(out);
    }
    void append(const QByteArray& data){bytes(data.constData(),data.size());}
    void finish() override{
        if(!out.flush())ioFailure(out);
        out.close();if(out.error()!=QFile::NoError)ioFailure(out);
    }
};
struct WaveFile final:File {
    QByteArray tags;
    io::WaveHeader header;
    WaveFile(const QString& path,const ExportSpec& opts,int frames,const Tags& metadata)
        :File(path),tags(metadata.riff()),header(opts,frames,uint64_t(tags.size())){
        std::ostringstream stream(std::ios::binary);header.write(stream);
        const auto text=stream.str();bytes(text.data(),qint64(text.size()));
    }
    void push(std::span<const float> pcm) override{
        std::array<char,4096*4> packed;
        require(pcm.size()<=4096,"Oversize PCM block");
        header.pack(pcm,packed.data());bytes(packed.data(),qint64(pcm.size())*header.bytes);
    }
    void finish() override{
        if(header.pad)bytes("",1);
        append(tags);File::finish();
    }
};
// No subprocess, PATH lookup, project-controlled name, or fallback encoder.
// Check every required entry point before enabling a format. The same check
// runs again on the worker, so changes since opening the sheet fail safely.
struct Module {
#ifdef Q_OS_WIN
    HMODULE lib=nullptr;
#else
    QLibrary lib;
#endif
    Module(const Module&)=delete;
    Module& operator=(const Module&)=delete;
    explicit Module(const QString& root,Format codec){
#if defined(Q_OS_WIN)
        constexpr std::array libs{"","libFLAC.dll","libmp3lame.dll","libopusenc.dll"};
#elif defined(Q_OS_MACOS)
        constexpr std::array libs{"","libFLAC.dylib","libmp3lame.dylib","libopusenc.dylib"};
#else
        constexpr std::array libs{"","libFLAC.so.14","libmp3lame.so.0","libopusenc.so.0"};
#endif
        const auto file=QFileInfo(QDir(root).filePath(libs.at(codec)));
        if(!file.isAbsolute() || file.isSymLink() || !file.isFile())
            throw std::runtime_error(std::string("Local encoder unavailable: ")+libs.at(codec));
#ifdef Q_OS_WIN
        // Search the codec's own directory and Windows only, including for
        // its dependencies. The song folder and PATH are not library roots.
        const auto path=QDir::toNativeSeparators(file.absoluteFilePath()).toStdWString();
        lib=LoadLibraryExW(path.c_str(),nullptr,LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR|LOAD_LIBRARY_SEARCH_SYSTEM32);
        if(!lib)throw std::runtime_error(std::string("Cannot load local encoder: ")+libs.at(codec));
#else
        lib.setFileName(file.absoluteFilePath());
        lib.setLoadHints(QLibrary::ResolveAllSymbolsHint);
        if(!lib.load())throw std::runtime_error(std::string("Cannot load local encoder: ")+libs.at(codec));
#endif
    }
    ~Module(){
#ifdef Q_OS_WIN
        if(lib)FreeLibrary(lib);
#else
        lib.unload();
#endif
    }
    template<class Sig> Sig* api(const char* name){
#ifdef Q_OS_WIN
        auto f=GetProcAddress(lib,name);
#else
        auto f=lib.resolve(name);
#endif
        if(!f)throw std::runtime_error(std::string("Incompatible encoder: missing ")+name);
        return reinterpret_cast<Sig*>(f);
    }
};
// Typed, opaque C handles for optional encoders. No dependence on their
// vendor structs, platform FILE* implementations, or build-time SDKs.
struct FLACApi:Module {
    explicit FLACApi(const QString& root):Module(root,Flac){}
    struct Encoder;
    using Write=int(const Encoder*,const unsigned char*,size_t,uint32_t,uint32_t,void*);
    using Seek=int(const Encoder*,uint64_t,void*);
    using Tell=int(const Encoder*,uint64_t*,void*);
    using Meta=void(const Encoder*,const void*,void*);
    using Setting=int(Encoder*,uint32_t);
    Encoder* (*create)()=api<Encoder*()>("FLAC__stream_encoder_new");
    void (*destroy)(Encoder*)=api<void(Encoder*)>("FLAC__stream_encoder_delete");
    Setting* channels=api<Setting>("FLAC__stream_encoder_set_channels");
    Setting* rate=api<Setting>("FLAC__stream_encoder_set_sample_rate");
    Setting* bits=api<Setting>("FLAC__stream_encoder_set_bits_per_sample");
    Setting* level=api<Setting>("FLAC__stream_encoder_set_compression_level");
    int (*length)(Encoder*,uint64_t)=api<int(Encoder*,uint64_t)>("FLAC__stream_encoder_set_total_samples_estimate");
    using Open=int(Encoder*,Write*,Seek*,Tell*,Meta*,void*);
    Open* open=api<Open>("FLAC__stream_encoder_init_stream");
    using Process=int(Encoder*,const int32_t*,uint32_t);
    Process* process=api<Process>("FLAC__stream_encoder_process_interleaved");
    int (*end)(Encoder*)=api<int(Encoder*)>("FLAC__stream_encoder_finish");
};
struct FlacFile final:File {
    FLACApi api;
    std::unique_ptr<FLACApi::Encoder,decltype(api.destroy)> enc;
    int bits,channels;
    static int write(const FLACApi::Encoder*,const unsigned char* p,size_t size,uint32_t,uint32_t,void* context){
        auto& f=*static_cast<QFile*>(context);
        return f.write(reinterpret_cast<const char*>(p),qint64(size))==qint64(size)?0:1;
    }
    static int seek(const FLACApi::Encoder*,uint64_t pos,void* context){
        return static_cast<QFile*>(context)->seek(qint64(pos))?0:1;
    }
    static int tell(const FLACApi::Encoder*,uint64_t* pos,void* context){
        auto p=static_cast<QFile*>(context)->pos();
        if(p<0)return 1;
        *pos=uint64_t(p);return 0;
    }
    FlacFile(const QString& path,const QString& root,const ExportSpec& opts,const Formats& options,int frames,const Tags& tags)
        :File(path),api(root),enc(api.create(),api.destroy),bits(options.flacBits),channels(opts.channels){
        auto e=enc.get();
        require(e && api.channels(e,channels) && api.rate(e,opts.rate) && api.bits(e,bits) &&
                api.level(e,options.level) && api.length(e,frames) && !api.open(e,write,seek,tell,nullptr,&out),
                "FLAC initialization failed");
        if(tags.id3.isEmpty())return;
        // libFLAC writes STREAMINFO and a final vendor-only comment before the
        // first call to process. Replace only that empty comment; STREAMINFO
        // (including the encoder's final seek-back and MD5) stays at offset 4.
        // Leave future/unknown layouts alone rather than guessing offsets.
        const auto size=out.pos();
        if(!out.seek(0))ioFailure(out);
        const auto h=out.read(46);
        require(h.size()==46 && h.startsWith(QByteArray("fLaC\0\0\0\x22",8)) &&
                uchar(h[42])==0x84 &&
                size==46+((uchar(h[43])<<16)|(uchar(h[44])<<8)|uchar(h[45])),
                "Unsupported FLAC metadata layout");
        if(!out.resize(42) || !out.seek(42))ioFailure(out);
        append(tags.flac());
    }
    void push(std::span<const float> pcm) override{
        std::array<int32_t,4096> packed;
        require(pcm.size()<=packed.size(),"Oversize FLAC block");
        std::transform(pcm.begin(),pcm.end(),packed.begin(),[&](float v){return io::WaveHeader::pcm(v,bits);});
        require(api.process(enc.get(),packed.data(),uint32_t(pcm.size())/channels),"FLAC encode/write failed");
    }
    void finish() override{
        require(api.end(enc.get()),"FLAC finalization failed");
        enc.reset();File::finish();
    }
};
struct Mp3Api:Module {
    explicit Mp3Api(const QString& root):Module(root,Mp3){}
    struct Encoder;
    using Setting=int(Encoder*,int);
    Encoder* (*create)()=api<Encoder*()>("lame_init");
    int (*destroy)(Encoder*)=api<int(Encoder*)>("lame_close");
    Setting* channels=api<Setting>("lame_set_num_channels");
    Setting* input=api<Setting>("lame_set_in_samplerate");
    Setting* output=api<Setting>("lame_set_out_samplerate");
    Setting* mode=api<Setting>("lame_set_mode");
    Setting* bitrate=api<Setting>("lame_set_brate");
    Setting* vbr=api<Setting>("lame_set_VBR");
    Setting* mean=api<Setting>("lame_set_VBR_mean_bitrate_kbps");
    Setting* xing=api<Setting>("lame_set_bWriteVbrTag");
    void (*autoId)(Encoder*,int)=api<void(Encoder*,int)>("lame_set_write_id3tag_automatic");
    int (*open)(Encoder*)=api<int(Encoder*)>("lame_init_params");
    using Mono=int(Encoder*,const float*,const float*,int,unsigned char*,int);
    using Stereo=int(Encoder*,const float*,int,unsigned char*,int);
    Mono* mono=api<Mono>("lame_encode_buffer_ieee_float");
    Stereo* stereo=api<Stereo>("lame_encode_buffer_interleaved_ieee_float");
    using Flush=int(Encoder*,unsigned char*,int);
    using Tag=size_t(Encoder*,unsigned char*,size_t);
    Flush* end=api<Flush>("lame_encode_flush");
    Tag* header=api<Tag>("lame_get_lametag_frame");
};
struct Mp3File final:File {
    Mp3Api api;
    std::unique_ptr<Mp3Api::Encoder,decltype(api.destroy)> enc;
    int channels;
    qint64 start=0;
    std::array<unsigned char,16384> buffer{};
    Mp3File(const QString& path,const QString& root,const ExportSpec& opts,const Formats& f,const Tags& tags)
        :File(path),api(root),enc(api.create(),api.destroy),channels(opts.channels){
        auto e=enc.get();require(e,"MP3 encoder unavailable");api.autoId(e,0);
        // LAME's public enum values: MONO=3, JOINT_STEREO=1, vbr_abr=3.
        require(!api.channels(e,channels) && !api.input(e,opts.rate) && !api.output(e,std::min(opts.rate,48000)) &&
                !api.mode(e,channels==1?3:1) && !api.xing(e,1) && !api.vbr(e,f.average?3:0) &&
                !(f.average?api.mean(e,f.mp3Kbps):api.bitrate(e,f.mp3Kbps)) && api.open(e)>=0,
                "MP3 initialization failed");
        append(tags.id3);start=out.pos();
    }
    void save(int n){
        require(n>=0 && size_t(n)<=buffer.size(),"MP3 encoding failed");bytes(buffer.data(),n);
    }
    void push(std::span<const float> pcm) override{
        const int n=int(pcm.size())/channels;
        save(channels==2?api.stereo(enc.get(),pcm.data(),n,buffer.data(),int(buffer.size())):
            api.mono(enc.get(),pcm.data(),pcm.data(),n,buffer.data(),int(buffer.size())));
    }
    void finish() override{
        save(api.end(enc.get(),buffer.data(),int(buffer.size())));
        const auto size=api.header(enc.get(),buffer.data(),buffer.size());
        require(size && size<=buffer.size() && qint64(size)<=out.pos()-start,"Cannot finalize MP3 gapless timing");
        if(!out.seek(start))ioFailure(out);
        bytes(buffer.data(),qint64(size));enc.reset();File::finish();
    }
};
struct OpusApi:Module {
    explicit OpusApi(const QString& root):Module(root,Opus){}
    struct Encoder;
    struct Comments;
    Comments* (*create)()=api<Comments*()>("ope_comments_create");
    void (*release)(Comments*)=api<void(Comments*)>("ope_comments_destroy");
    using Tag=int(Comments*,const char*,const char*);
    using Art=int(Comments*,const char*,size_t,int,const char*);
    Tag* text=api<Tag>("ope_comments_add");
    Art* art=api<Art>("ope_comments_add_picture_from_memory");
    using Open=Encoder*(Comments*,int32_t,int,int,int*);
    Open* open=api<Open>("ope_encoder_create_pull");
    void (*destroy)(Encoder*)=api<void(Encoder*)>("ope_encoder_destroy");
    using Command=int(Encoder*,int,...);
    Command* ctl=api<Command>("ope_encoder_ctl");
    using Process=int(Encoder*,const float*,int);
    Process* write=api<Process>("ope_encoder_write_float");
    using Page=int(Encoder*,unsigned char**,int32_t*,int);
    Page* page=api<Page>("ope_encoder_get_page");
    int (*end)(Encoder*)=api<int(Encoder*)>("ope_encoder_drain");
};
struct OpusFile final:File {
    OpusApi api;
    std::unique_ptr<OpusApi::Encoder,decltype(api.destroy)> enc;
    int channels;
    OpusFile(const QString& path,const QString& root,const ExportSpec& opts,const Formats& f,const Tags& tags)
        :File(path),api(root),enc(nullptr,api.destroy),channels(opts.channels){
        std::unique_ptr<OpusApi::Comments,decltype(api.release)> comments(api.create(),api.release);
        require(bool(comments),"Ogg Opus comments unavailable");
        for(const auto& [key,value]:tags.comments)
            require(!api.text(comments.get(),key.constData(),value.constData()),"Ogg Opus tag failed");
        if(tags.cover){
            auto png=tags.cover.png();
            require(!api.art(comments.get(),png.data(),png.size(),3,""),"Ogg Opus artwork failed");
        }
        int error=0;
        enc.reset(api.open(comments.get(),opts.rate,channels,0,&error));
        constexpr int setBitrate=4002; // OPUS_SET_BITRATE_REQUEST
        require(enc && !error && !api.ctl(enc.get(),setBitrate,f.opusKbps*1000),"Ogg Opus initialization failed");
    }
    void pages(int flush){
        unsigned char* p=nullptr;int32_t n=0;
        for(;;){
            int result=api.page(enc.get(),&p,&n,flush);
            if(!result)return;
            require(result==1 && p && n>0,"Invalid Ogg Opus page");bytes(p,n);
        }
    }
    void push(std::span<const float> pcm) override{
        require(!api.write(enc.get(),pcm.data(),int(pcm.size())/channels),"Ogg Opus encoding failed");pages(0);
    }
    void finish() override{
        require(!api.end(enc.get()),"Ogg Opus finalization failed");pages(1);enc.reset();File::finish();
    }
};
}
QString codecProblem(Format codec,const QString& root){
    try{
        switch(codec){
        case Wave:return {};
        case Flac:{FLACApi api(root);return {};}
        case Mp3:{Mp3Api api(root);return {};}
        case Opus:{OpusApi api(root);return {};}
        default:return "Unknown encoder";
        }
    }catch(const std::exception& e){return QString::fromUtf8(e.what());}
}
std::unique_ptr<Writer> openWriter(Format codec,const QString& file,const QString& root,
    const ExportSpec& spec,const Formats& f,int frames,const Tags& tags){
    if(!f.valid() || frames<=0 || (spec.channels!=1 && spec.channels!=2) ||
       (spec.rate!=44100 && spec.rate!=48000 && spec.rate!=96000) || spec.encoding==Encoding::Midi1)
        throw std::invalid_argument("Invalid encoder settings");
    switch(codec){
    case Wave:return std::make_unique<WaveFile>(file,spec,frames,tags);
    case Flac:return std::make_unique<FlacFile>(file,root,spec,f,frames,tags);
    case Mp3:return std::make_unique<Mp3File>(file,root,spec,f,tags);
    case Opus:return std::make_unique<OpusFile>(file,root,spec,f,tags);
    default:throw std::invalid_argument("Unsupported encoder");
    }
}
}
