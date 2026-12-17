// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "ay_runtime.hpp"
#include "ay_media.hpp"
#include "../export.hpp"
#include <QMap>
#include <QObject>
#include <QPointer>

class QStackedWidget;

class QMenu;
namespace ui {struct Window;struct Entry;}
namespace ui::native {
struct Host;
struct Panel {
    virtual ~Panel()=default;
    virtual void sync(const AyBinding&)=0;
    virtual void present()=0;
    virtual void armAutomation()=0;
};
using Code=std::shared_ptr<const Program>;
std::shared_ptr<Panel> createPanel(Host&,int,Code,const AyBinding&);
struct Printer {
    std::array<Code,MaxTracks> modules;
    std::array<sdk::BankPtr,MaxTracks> media;
    AyAudio run(const Song&,ExportSpec,ExportMonitor*) const;
};
struct Host final:QObject {
    explicit Host(Window&);
    ~Host() override;
    Window& w;
    QPointer<QStackedWidget> captureStack;
    int captureTarget() const;
    void syncCaptureSource();
    void reset();
    void refresh();
    void menu(QMenu* project);
    void attach(const Entry&,int target,bool relink=false);
    void relink(int target);
    void attachEffect(const Entry&,int bus,int anchor,bool replace,int position=-1);
    bool effectReady(const std::string& pin) const;
    devices::ExternalEffectFactory effects(const Song&,bool strict=false) const;
    void open(int target,bool armAutomation=false);
    void savePreset(int target);
    void loadPreset(int target,QString file={},bool factory=false);
    void browseFactory(int target,QWidget* editor){
        prepare(target,Source::FactoryPreset,editor,{},{},{});
    }
    void forget(int target);
    bool apply(int target,const sdk::State&);
    bool waiting() const;
    bool queuePlay();
    void stop(){playQueued=false;endPreview(previewTrack);}
    bool ready(int t) const;
    bool missing(int t) const;
    bool hasProcessor(int t) const {return t>=0 && t<MaxTracks && bool(lanes[t].code);}
    AyAudio snapshot(const Song&) const;
    Printer printer() const;
    uint32_t meters(int t,uint8_t*,uint32_t) const noexcept;
    bool preview(int t,uint64_t id,int midi,float velocity,uint32_t parameter=0,int program=0);
    Media bank(int t) const;
    int chooseBank(int t,bool relink,QWidget* dialogOwner=nullptr,
                   sdk::BankPtr generated={},std::function<bool()> stillCurrent={});
    bool saveBanks(const QString& path);
    sdk::BankPtr savedBank(const std::string& id) const;
    bool mediaReady(int t) const;
    void endPreview(int t,uint32_t id=0);
    void reviewLocalInstallation();
private:
    struct Grant {
        Package pkg;
        bool remember=false;
        Code code;
        QString error{};
        QString declinedCompanion{}; // recognition only; never authorizes an editor
        bool official=false;
    };
    struct Lane {
        Code code;
        std::shared_ptr<const Song> input;
        std::shared_ptr<const Result> audio;
        Stop pending;
        std::shared_ptr<Panel> panel;
        Media bank;
        Stop mediaJob;
        std::string checkedBank;
        int command=-1;
        QString error;
        void clear();
    };
    mutable QMap<QString,Grant> grants; // preparation/UI thread only
    QMap<std::string,Media> banks;
    bool choosing=false;
    enum class Source { NewBank, OriginalBank, Preset, FactoryPreset };
    int prepare(int target,Source,QWidget*,sdk::BankPtr,
                std::function<bool()> stillCurrent,QString file);
    bool cacheMedia(const Media&);
    void findBank(int target);
    std::array<Lane,MaxTracks> lanes;
    int previewTrack=-1;
    std::weak_ptr<const AyBinding> previewBinding;
    unsigned previewGeneration=0;
    bool playQueued=false;
    struct Review {
        Package pkg;
        std::shared_ptr<const Song> snapshot;
        std::function<void(Package,bool,QString)> apply;
        bool canUseEditor=false;
    };
    std::optional<Review> review;
    void chooseInstallation(int target,const Package&,bool keep);
    void requireReview(const Package&,bool canUseEditor,std::function<void(Package,bool,QString)>);
    void accept(int target,Package,bool remember,bool keep,QString declinedCompanion,bool official=false);
    void addEffect(Package,bool remember,bool official,int bus,int anchor,bool replace,int position);
    Code loadGrant(const Grant&) const;
    void remember();
    void readGrants();
    void schedule(int target);
};
}
