// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "ay_runtime.hpp"
#include "../export.hpp"
#include <QMap>
#include <QObject>

class QMenu;
namespace ui {struct Window;struct Entry;}
namespace ui::native {
struct Host;
struct Panel {
    virtual ~Panel()=default;
    virtual void sync(const AyBinding&)=0;
    virtual void present()=0;
};
using Code=std::shared_ptr<const Program>;
std::unique_ptr<Panel> createPanel(Host&,int,Code,const AyBinding&);
struct Printer {
    std::array<Code,MaxTracks> modules;
    AyAudio run(const Song&,ExportSpec,ExportMonitor*) const;
};
struct Host final:QObject {
    explicit Host(Window&);
    ~Host() override;
    Window& w;
    void reset();
    void refresh();
    void menu(QMenu* project);
    void attach(const Entry&,int target,bool relink=false);
    void relink(int target);
    void open(int target);
    void savePreset(int target);
    void loadPreset(int target,QString file={});
    void forget(int target);
    bool apply(int target,const sdk::State&);
    bool waiting() const;
    bool queuePlay();
    void stop(){playQueued=false;endPreview(previewTrack);}
    bool ready(int t) const;
    bool missing(int t) const;
    AyAudio snapshot(const Song&) const;
    Printer printer() const;
    uint32_t meters(int t,uint8_t*,uint32_t) const noexcept;
    bool preview(int t,uint32_t id,int midi,float velocity);
    void endPreview(int t,uint32_t id=0);
private:
    struct Grant { Package pkg;bool remember=false;Code code;QString error{}; };
    struct Lane {
        Code code;
        std::shared_ptr<const Song> input;
        std::shared_ptr<const Result> audio;
        Stop pending;
        std::unique_ptr<Panel> panel;
        int command=-1;
        QString error;
        void clear();
    };
    QMap<QString,Grant> grants;
    std::array<Lane,MaxTracks> lanes;
    int previewTrack=-1;
    uint32_t previewId=0;
    uint64_t previewTicket=0;
    unsigned previewGeneration=0;
    bool playQueued=false;
    void consent(int target,const Package&,bool keep);
    void accept(int target,Package,bool remember,bool keep);
    void remember();
    void readGrants();
    void schedule(int target);
};
}
