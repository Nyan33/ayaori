// SPDX-License-Identifier: GPL-3.0-only
#include "update_internal.hpp"
#include "../third_party/ayplug/catalog.hpp"
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QVersionNumber>

namespace ui::updates::detail {
namespace {
struct Pin {
    const char* id;
    const char* target;
    const char* version;
    qint64 size;
    const char* sha256;
    const char* inventory;
};
#include "update_pins.inc"

const Pin* releasePin(const QString& id, const QString& target,const QString& version) {
    for (const auto& pin : releasePins)
        if (id==pin.id && target==pin.target && version==pin.version) return &pin;
    return nullptr;
}

Asset assetFor(const Spec& spec, const QString& target,
               const QString& version={}, qint64 bytes=0, const QByteArray& digest={}) {
    Asset a{spec, {}, target, digest, {}};
    auto& p=a.product;
    p.id=spec.id;
    p.name=spec.name;
    p.description=spec.description;
    p.role=spec.role;
    p.version=version;
    p.bytes=bytes;
    p.studio=spec.studio();
    p.available=!digest.isEmpty();
    p.releaseUrl=spec.page() + (version.isEmpty() ? QString() : "/tag/v" + version);
    if (!p.available)
        p.reason = "No verified build for this platform. Check the official releases.";
    return a;
}
}
const QList<Spec>& allowlist() {
    // IDs double as the *only* allowed repository suffixes. Never accept a
    // repository, URL, filesystem path or command from a project or preset.
    static const QList<Spec> rows = {
        {"ginny", "Ginny", "FM and chip bass, drums and leads inspired by the Mega Drive.",
         "Ginny", "org.ayaori.ginny", true, "Instrument · FM synth"},
        {"nessie", "Nessie", "NES-style pulse, triangle and noise for chip arrangements.",
         "Nessie", "org.ayaori.nessie", true, "Instrument · Chip synth"},
        {"noref", "NoRef", "Record vowels and edit sliced chromatic vocal banks.",
         "NoRef", "org.ayaori.noref", true, "Instrument · Vocal sampler"},
        {"kinu", "Kinu", "A wavetable synthesizer with modulation and effects.",
         "Kinu", "org.ayaori.kinu", false, "Instrument · Wavetable synth"},
        {"noire-roku", "Noire Roku", "A six-string electric guitar with playable articulations.",
         "NoireSix", "org.ayaori.noire-six", false, "Instrument · Guitar"},
        {"neptunia", "Neptunia", "Pitch and formant correction for audio, with MIDI note control.",
         "Neptunia", "org.ayaori.neptunia", true, "Effect · Pitch correction"},
        {"ivory-cart", "Ivory Cart", "Play your SoundFont files. Bring a local .sf2 bank.",
         "IvoryCart", "org.ayaori.ivory-cart", false, "Instrument · SoundFont"},
        {"adagio", "Adagio", "An acoustic felt upright with velocity layers and half-pedal control.",
         "Adagio", "org.ayaori.adagio", false, "Instrument · Piano"},
        {"blanc-forge", "Blanc Forge", "A sample-free drum kit with interactive 3D and live room microphones.",
         "BlancForge", "org.ayaori.blanc-forge", false, "Instrument · Drum kit"},
        {"vesper-veil", "Vesper Veil", "A sampled chamber choir with silent syllable keyswitches.",
         "VesperVeil", "org.ayaori.vesperveil", false, "Instrument · Choir"},
        {"studio", "Ayaori Studio", "Stage a separate copy. Exit Studio before opening the new version.",
         "AyaoriStudio", {}, false, {}}
    };
    return rows;
}
QString platform() {
    return QString::fromStdString(std::string(ayaori::sdk::platform()));
}
QString Spec::filename(const QString& target, const QString& version) const {
    // Kinu's official factory workflow uses these exact x64 names.
    if (id=="kinu" && target=="windows-x86_64") return stem+"-"+version+"-Windows-x64.zip";
    if (id=="kinu" && target=="linux-x86_64") return stem+"-"+version+"-Linux-x64.zip";
    return stem + "-" + version + "-" + target + (qualified ? ".ayplug.zip" : ".zip");
}
QUrl Asset::url() const {
    return QUrl(spec.page()+"/download/v"+product.version+"/"+spec.filename(target, product.version));
}
Assets bundled(const QString& target) {
    Assets result;
    for (const Spec& spec : allowlist()) {
        if (spec.studio()) continue;
        Asset asset=assetFor(spec,target);
        QString published;
        bool windowsOnly=true;
        for (const auto& pin : releasePins) {
            if (spec.id!=pin.id) continue;
            // The generator places current releases before migration-only pins.
            if (target==pin.target) {
                asset=assetFor(spec,target,pin.version,pin.size,pin.sha256);
                asset.shippedInventory=pin.inventory;
                break;
            }
            if (published.isEmpty() ||
                QVersionNumber::fromString(pin.version)>QVersionNumber::fromString(published))
                published=pin.version;
            windowsOnly=windowsOnly && QString::fromLatin1(pin.target).startsWith("windows-");
        }
        // Display a known stable version even on an unsupported platform.
        // Never borrow a different platform's URL, digest or install status.
        if (!asset.product.available) {
            asset=assetFor(spec,target,published);
            if (published.isEmpty()) asset.product.reason="Not released yet";
            else if (windowsOnly && !target.startsWith("windows-"))
                asset.product.reason="Windows only";
        }
        result.insert(spec.id,asset);
    }
    return result;
}
QByteArray knownReleaseInventory(const QString& id,const QString& target,const QString& version) {
    if (const auto* pin=releasePin(id,target,version)) return pin->inventory;
    return {};
}
bool validVersion(const QString& version) {
    static const QRegularExpression stable(R"(\A(0|[1-9][0-9]{0,5})(\.(0|[1-9][0-9]{0,5})){2}\z)");
    return stable.match(version).hasMatch();
}
std::optional<Asset> readRelease(const Spec& spec, const QString& target,
                                 const QString& installed, const QByteArray& response) {
    if (response.isEmpty()) return {}; // No stable release (GitHub 404).
    const auto invalid="Could not verify the official release for " + spec.name + ".";
    require(response.size()<=metadataLimit && validVersion(installed),invalid);
    const auto obj=QJsonDocument::fromJson(response).object();
    require(obj["draft"].isBool() && obj["prerelease"].isBool(),invalid);
    if (obj["draft"].toBool() || obj["prerelease"].toBool()) return {};
    const auto tag=obj["tag_name"].toString();
    const auto version=tag.mid(1);
    require(tag.startsWith("v") && validVersion(version) &&
            !obj["published_at"].toString().isEmpty() &&
            obj["html_url"].toString()==spec.page()+"/tag/"+tag &&
            obj["assets"].isArray(),invalid);
    if (QVersionNumber::fromString(version)<=QVersionNumber::fromString(installed)) return {};
    auto out=assetFor(spec,target,version);
    out.product.installedVersion=installed;
    if (target!="windows-x86_64" && target!="linux-x86_64") return out;
    // Studio currently accepts exactly the external Neptunia 1.0.0 profile.
    // Avoid installing newer effects the host would hide as unavailable.
    if (spec.id=="neptunia" && version!="1.0.0") {
        out.product.reason="This effect requires a newer Studio host.";
        return out;
    }
    const auto name=spec.filename(target,version);
    const auto entries=obj["assets"].toArray();
    require(entries.size()<=128, invalid);
    bool seen=false;
    for (const auto& entry : entries) {
        const auto file=entry.toObject();
        if (file["name"].toString()!=name) continue;
        require(!seen,invalid);
        seen=true;
        const auto digest=file["digest"].toString();
        static const QRegularExpression sha(R"(\Asha256:[0-9a-f]{64}\z)");
        auto bytes=file["size"].toInteger(-1);
        require(file["state"].toString()=="uploaded" && bytes>0 &&
                bytes<=(spec.studio()?192:64)*MiB &&
                file["browser_download_url"].toString()==out.url().toString(),invalid);
        if (!sha.match(digest).hasMatch()) {
            out.product.reason="No official SHA-256. Review this release manually.";
            continue;
        }
        out.digest=digest.mid(7).toLatin1();
        out.product.bytes=bytes;
        out.product.available=true;
        out.product.reason.clear();
        // Prevent re-tagging a known version from silently replacing a pin.
        if (const auto* pin=releasePin(spec.id,target,version))
            require(out.digest==pin->sha256 && bytes==pin->size,invalid);
    }
    return out;
}
bool allowedRedirect(const QUrl& url) {
    return url.isValid() && url.scheme()=="https" && url.port()==-1 &&
           url.userInfo().isEmpty() && !url.hasFragment() &&
           (url.host()=="release-assets.githubusercontent.com" ||
            url.host()=="objects.githubusercontent.com");
}
} // namespace ui::updates::detail
