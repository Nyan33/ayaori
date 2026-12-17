// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "../engine.hpp"
#include "../third_party/ayplug/media.hpp"
#include <QByteArray>
#include <QString>
#include <atomic>

namespace ui::native {
using namespace ayaori;
struct Package {
    QString path,id,name,pin,module,editor,editorPin,asset,assetPin;
    QString version{}; // Part of the local execution grant, not the project.
    bool operator==(const Package&) const=default;
};
// Inspection and pinning are passive. Opening an approved binary is separate.
Package inspect(const QString& path,const QString& id,const QString& expected);
QByteArray verifiedFile(const QString& name,const QString& pin);
struct Image;
struct Program {
    std::shared_ptr<Image> image;
    std::shared_ptr<const sdk::Module> module;
    Package pkg;
    explicit Program(const Package& approved);
    bool acceptsMedia() const noexcept;
    AyBinding binding(const sdk::State&,const std::string& bankKey={}) const;
    void restore(sdk::Instance&,const AyBinding&,const sdk::BankPtr& bank={}) const;
    void checkInstallation() const;
    void verify(const AyBinding& binding) const;
};
struct Snapshot {
    int lastFrame=0;
    uint32_t count=0;
    std::array<uint8_t,AY_METER_MAX_V1> bytes{};
};
struct Result {
    std::shared_ptr<const AyStem> stem;
    std::vector<Snapshot> meters;
    uint32_t read(int frame,uint8_t* out,uint32_t cap) const noexcept;
};
using Stop=std::shared_ptr<std::atomic_bool>;
using Events=std::vector<AyEvent>;
std::optional<ControlInfo> parameterInfo(const AyParam&,const AyBinding&,float value);
Events sequence(const Song&,int track,const ClockMap&);
Result synthesize(const Program&,const AyBinding&,int rate,int frames,Events events,
                  bool meters=true,const Stop& stop={},const sdk::BankPtr& bank={},
                  uint32_t programParameter=0,int programValue=0);
Result render(const Program&,const Song&,int track,int rate,int minimumTicks=0,
              bool meters=true,const Stop& stop={},const sdk::BankPtr& bank={});
} // namespace ui::native
