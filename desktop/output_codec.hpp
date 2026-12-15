// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "export.hpp"
#include <QByteArray>
#include <QList>
#include <QString>

namespace ui::bounce {
enum Format { Wave,Flac,Mp3,Opus,FormatCount };
inline constexpr std::array names{"WAV","FLAC","MP3","Ogg Opus"};
inline constexpr std::array extensions{".wav",".flac",".mp3",".opus"};
struct Formats {
    std::array<bool,FormatCount> enabled{true,false,false,false};
    int flacBits=24,level=5,mp3Kbps=256,opusKbps=160;
    bool average=false,includeTags=false;
    int count() const{return int(std::count(enabled.begin(),enabled.end(),true));}
    bool valid() const;
};
// Deliberately separate from the Song: neither a path nor private notes
// can reach a codec, not even a locally supplied optional one.
struct Tags {
    QByteArray id3;
    QList<QPair<QByteArray,QByteArray>> comments;
    ayaori::CoverArt cover;
    explicit Tags(const ayaori::ProjectInfo* info=nullptr);
    QByteArray riff() const;
    QByteArray flac() const;
};
struct Writer {
    virtual ~Writer()=default;
    virtual void push(std::span<const float> pcm)=0;
    virtual void finish()=0;
};
QString codecRoot();
QString codecProblem(Format,const QString& root);
std::unique_ptr<Writer> openWriter(Format,const QString& file,const QString& root,
    const ayaori::ExportSpec&,const Formats&,int frames,const Tags&);
}
