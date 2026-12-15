// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <array>
#include <memory>
#include <string>
#include <string_view>

namespace ayaori {
// Cover art is immutable. History and render snapshots never duplicate the
// image or retain its source path. The importer normalizes JPEG/PNG to PNG.
class CoverArt {
    std::shared_ptr<const std::string> bytes_;
public:
    static constexpr std::size_t MaxBytes=6*1024*1024;
    static constexpr int MaxSide=2048;
    CoverArt()=default;
    explicit CoverArt(std::string png);
    explicit operator bool() const noexcept {return bool(bytes_);}
    std::string_view png() const noexcept {return bytes_?std::string_view(*bytes_):std::string_view{};}
    int width() const noexcept;
    int height() const noexcept;
    int depth() const noexcept;
    bool operator==(const CoverArt& other) const noexcept {
        return bytes_==other.bytes_ || png()==other.png();
    }
};
struct ProjectInfo {
    static constexpr std::size_t MaxField=1024, MaxNotes=32*1024;
    enum class Card { Automatic, Always, Never };
    Card card=Card::Automatic;
    std::string title, artist, album, albumArtist, genre, date;
    int track=0, tracks=0, disc=0, discs=0;
    CoverArt cover;
    std::string notes; // Local only. Never part of the list of exportable fields.
    static constexpr std::array fields{
        &ProjectInfo::title,&ProjectInfo::artist,&ProjectInfo::album,
        &ProjectInfo::albumArtist,&ProjectInfo::genre,&ProjectInfo::date
    };
    bool valid() const noexcept;
    bool hasTags() const noexcept {
        if(cover || track || disc)return true;
        for(auto f:fields)if(!(this->*f).empty())return true;
        return false;
    }
    bool hasInfo() const noexcept {return hasTags() || !notes.empty();}
    bool showCard() const noexcept {return card!=Card::Never && hasInfo();}
    bool empty() const noexcept {return card==Card::Automatic && !hasInfo();}
    bool operator==(const ProjectInfo&) const =default;
};
}
