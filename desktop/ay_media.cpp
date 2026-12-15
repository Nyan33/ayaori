// SPDX-License-Identifier: GPL-3.0-only
#include "ay_media.hpp"
#include "../src/devices/soundfont.hpp"
#include <QFileInfo>
#include <QDir>
#include <QRegularExpression>
#include <algorithm>
#include <stdexcept>

namespace ui::native {
namespace fs=std::filesystem;
using namespace ayaori;
namespace {
void require(bool ok,const char* why){if(!ok)throw std::runtime_error(why);}
fs::path pathOf(const QString& name){
#ifdef _WIN32
    return name.toStdWString();
#else
    return name.toStdString();
#endif
}
QString text(std::string_view name){
    auto label=QString::fromUtf8(name.data(),qsizetype(name.size()));
    for(auto i=0;i<label.size();++i){
        const auto c=label.at(i);
        if(c.isSpace() || c.category()==QChar::Other_Control)label[i]=QLatin1Char(' ');
    }
    return label.trimmed();
}
}
QString bankTitle(std::string_view id){
    if(id==IvoryId)return "SoundFont";
    if(id==NoRefId)return "NoRef bank";
    if(id==KinuId)return "Kinu patch";
    return "media bank";
}
QString bankFilter(std::string_view id){
    if(id==IvoryId)return "SoundFont 2 (*.sf2 *.SF2)";
    if(id==NoRefId)return "NoRef playback bank (*.nrb *.NRB)";
    if(id==KinuId)return "Kinu patch (*.kinu *.KINU)";
    return "Media bank files (*)";
}
QString factoryFolder(const QString& package){
    const QFileInfo dir(QDir(package).filePath("Presets"));
    if(package.isEmpty() || dir.absoluteFilePath().startsWith("//") || !dir.isDir() ||
       dir.isSymbolicLink() || dir.isJunction() || dir.absoluteFilePath()!=dir.canonicalFilePath())return {};
    return dir.absoluteFilePath();
}
bool MediaBank::has(uint32_t b,uint32_t p) const noexcept {
    return b<=16383 && p<=127 && std::any_of(programs.begin(),programs.end(),
        [=](const auto& entry){return entry.bank==b && entry.program==p;});
}
fs::path mediaDirectory(const QString& project,bool create){
    require(!project.isEmpty(),"Save the project before making its media folder");
    const QFileInfo file(project);
    const auto parent=file.absolutePath(),canon=QFileInfo(parent).canonicalFilePath();
    require(!canon.isEmpty() && parent==canon && !parent.startsWith("//") &&
            !file.isSymbolicLink() && !file.isJunction(),"Use a local project folder without symbolic links");
    const auto dir=parent+"/"+file.fileName()+".media";
    QFileInfo info(dir);
    require(!info.isSymbolicLink() && !info.isJunction(),"Linked project media folder");
    if(create && !info.exists()){
        (void)fs::create_directory(pathOf(dir));info.refresh();
    }
    require(info.isDir() && info.canonicalFilePath()==dir,"Project media folder missing or invalid");
    const QFileInfo nested(dir+"/media");
    require(!nested.isJunction() && !nested.isSymbolicLink(),"Linked media store");
    return pathOf(dir);
}
sdk::BankPtr readMediaFile(const QString& path,bool soundFont){
    const QFileInfo info(path);
    require(info.isFile() && !info.isSymbolicLink() && !info.isJunction() &&
            !info.absoluteFilePath().startsWith("//") &&
            info.absoluteFilePath()==info.canonicalFilePath(),"Choose a regular local media file");
    return sdk::Bank::read(pathOf(info.absoluteFilePath()),
                          soundFont?devices::SoundFont::MaxFileBytes:AY_MAX_MEDIA_V2);
}
Media describeMedia(sdk::BankPtr bank,bool soundFont){
    auto result=std::make_shared<MediaBank>();
    result->bytes=std::move(bank);
    result->label="Bank "+QString::fromStdString(result->bytes->key().substr(0,8));
    if(soundFont){
        auto src=result->bytes->bytes();
        auto font=devices::SoundFont::parse({src.begin(),src.end()});
        require(font->presets().size()<=65535 && !font->presets().empty(),
                "SoundFont must contain 1–65535 programs");
        auto label=text(font->name()).split(QRegularExpression("[/\\\\]")).last().trimmed();
        if(!label.isEmpty())result->label=label;
        result->programs.reserve(font->presets().size());
        for(const auto& p:font->presets())
            result->programs.push_back({uint32_t(p.bank),uint32_t(p.program),text(p.name)});
    }
    return result;
}
Media recallMedia(const QString& project,const std::string& pin,bool soundFont){
    auto dir=mediaDirectory(project,false);
    sdk::MediaStore store(dir);
    auto bank=store.open(pin).get();
    return describeMedia(std::move(bank),soundFont);
}
}
