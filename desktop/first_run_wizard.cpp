// SPDX-License-Identifier: GPL-3.0-only
#include "first_run_wizard.hpp"
#include "first_run_controls.hpp"
#include "library.hpp"
#include "startup.hpp"
#include "window.hpp"
#include <QApplication>
#include <QButtonGroup>
#include <QKeyEvent>
#include <utility>
#include <QDesktopServices>
#include <QDir>
#include <QFileDialog>
#include <QMenu>
#include <QPointer>
#include <QProgressBar>
#include <QPropertyAnimation>
#include <QScreen>
#include <QScrollBar>
#include <QUrl>

namespace ui::setup {
namespace {
using updates::Product;
using updates::Result;
using Callback=std::function<void()>;

const FirstRunTheme* choice(const QString& id){
    for(const auto& t:firstRunThemes())if(t.id==id)return &t;
    return nullptr;
}
class Setup;

struct Host final : QObject {
    Window& studio;
    updates::Service service;
    Ports ports;
    bool reduced;
    QPointer<Setup> prompt;
    QAction *setupAction,*checkAction;
    Host(Window&,bool,Ports*);
    void open(bool first,Callback enter={});
    void check(bool manual);
    void actions(bool enabled){
        setupAction->setEnabled(enabled);
        checkAction->setEnabled(enabled);
    }
};
class Setup final : public Shell {
    Host& owner;
    Window& studio;
    Ports& ports;
    State draft;
    const QList<Product> products;
    QStringList selected;
    Callback enter;
    QPointer<QDialog> details;
    bool busy=false,leaving=false;
    Key *exitKey=nullptr;
    Key *later,*previous,*next,*optIn,*directory,*install,*stopTransfer,*openFolder;
    QWidget *plugList;
    Finishes* finishes;
    QProgressBar* progress;
    QHash<QString,Key*> switches;
    QString staged;
    void change(Page);
    void advance();
    void help(const Product&);
    void showFolder();
    void updateSelection();
    void bindProducts();
    bool chooseRoot();
    void perform();
    void finishInstall(Result);
    void lock(bool);
    bool save(Status);
    void leave();
    void skip();
    void reject() override;
    void keyPressEvent(QKeyEvent* e) override;
public:
    Setup(Host&,State state,Callback showStudio,const Result* update=nullptr);
};

QRect screenFor(const QWidget& w){
    const auto* screen=w.screen()?w.screen():QGuiApplication::primaryScreen();
    return screen?screen->availableGeometry():QRect(0,0,1024,680);
}
Host::Host(Window& w,bool reduce,Ports* fixtures)
    :QObject(&w),studio(w),reduced(reduce){
    if(fixtures && studio.testing)ports=*fixtures;
    else {
        ports.catalog=[this] {service.clearOffers();return updates::Service::catalog();};
        ports.check=[this](QString root,updates::Done done){
            return service.check(true,root,std::move(done)); // gated by Host::check
        };
        ports.install=[this](QStringList ids,QString root,updates::Done done,updates::Progress progress){
            return service.install(ids,root,std::move(done),std::move(progress));
        };
        ports.cancel=[this]{service.cancel();};
        ports.exitStartup=[]{QCoreApplication::quit();};
        ports.chooseDirectory=[](QWidget* dialog,QString folder){
            return QFileDialog::getExistingDirectory(dialog,"Choose your Ayaori plug-in folder",folder,
                                                     QFileDialog::ShowDirsOnly);
        };
    }
    studio.optionsMenu->addSeparator();
    setupAction=studio.optionsMenu->addAction("Studio setup…",this,[this]{open(false);});
    setupAction->setObjectName("studioSetupAction");
    checkAction=studio.optionsMenu->addAction("Check for updates…",this,[this]{check(true);});
    checkAction->setObjectName("studioCheckUpdates");
}
void Host::open(bool first,Callback enter){
    if(prompt||!setupAction->isEnabled())return;
    State profile=State::read(studio.settingsPath);
    if(profile.status==Status::Complete){
        profile.page=Page::Welcome;
        profile.theme.clear(); // respect a more recent change in Options → Theme
    }
    actions(false);
    prompt=new Setup(*this,std::move(profile),std::move(enter));
    const auto screen=screenFor(studio);
    if(first){
        prompt->setGeometry(screen);
        // The parent Studio window is still hidden. Closing a transient
        // dialog alone need not trigger Qt's last-window shutdown.
        connect(prompt,&QDialog::rejected,this,ports.exitStartup);
    }
    else {
        QSize size=QSize(990,690).boundedTo(screen.size());
        prompt->resize(size);prompt->move(screen.center()-prompt->rect().center());
    }
    prompt->show();
    prompt->activateWindow();
}
void Host::check(bool manual){
    const auto state=State::read(studio.settingsPath);
    if((!manual&&!state.checkOnLaunch())||prompt||!checkAction->isEnabled())return;
    actions(false);
    if(manual)studio.status->setText("Checking for updates…");
    if(!ports.check(state.root,[this,manual,state](Result result){
        if(!result.products.isEmpty()){
            prompt=new Setup(*this,state,{},&result);
            const auto screen=screenFor(studio);
            prompt->resize(QSize(900,620).boundedTo(screen.size()));
            prompt->move(screen.center()-prompt->rect().center());
            prompt->show();
        }else{
            actions(true);
            if(manual)studio.status->setText(result.message.isEmpty()
                ?(result.ok?"Studio is up to date.":"Could not check for updates."):result.message);
        }
    })){
        actions(true);
        if(manual)studio.status->setText("Update check could not start.");
    }
}

Setup::Setup(Host& host,State state,Callback showStudio,const Result* update)
    :Shell(&host.studio,update!=nullptr),owner(host),studio(host.studio),ports(host.ports),
     draft(std::move(state)),products(update?update->products:ports.catalog()),enter(std::move(showStudio)){
    setAttribute(Qt::WA_DeleteOnClose);
    connect(this,&QDialog::finished,&owner,[&host]{
        host.prompt=nullptr;host.actions(true);
    });
    const auto* tone=updater?nullptr:choice(draft.theme);
    if(tone)applyTheme(tone->value,Accent::Automatic);

    later=new Key("setupLater",updater?"Later":"Skip setup");
    later->setToolTip(updater?"Leave everything as it is":"Continue in Studio. Resume from Options → Studio setup.");
    header->addWidget(later);
    connect(later,&QPushButton::clicked,this,[this]{skip();});
    if(enter){
        exitKey=new Key("setupExit","×");
        exitKey->setFont(face(22,true));
        exitKey->setFixedWidth(46);
        exitKey->setAccessibleName("Exit Studio");
        exitKey->setToolTip("Exit Studio and resume setup next time");
        header->addWidget(exitKey);
        connect(exitKey,&QPushButton::clicked,this,[this]{reject();});
    }

    optIn=new Key("setupUpdates","Check at startup");
    optIn->asSwitch(draft.updates);
    connect(optIn,&QPushButton::clicked,this,[this](bool on){
        draft.updates=on;save(Status::Started);
    });
    controls->addWidget(optIn);
    finishes=new Finishes(tone?tone->value:studio.prefs.theme,[this](const FirstRunTheme& t){
        draft.theme=t.id;
        applyTheme(t.value,Accent::Automatic);
        save(Status::Started);
    });
    controls->addWidget(finishes);
    bindProducts();
    transfers->addWidget(status);
    progress=new QProgressBar;progress->setObjectName("setupProgress");progress->hide();
    progress->setAccessibleName("Installation progress");
    progress->setTextVisible(false);progress->setFixedHeight(12);
    progress->setStyleSheet("QProgressBar {background:palette(base);color:palette(window-text);"
        "border:1px solid palette(shadow);border-radius:4px;text-align:center;}"
        "QProgressBar::chunk {background:palette(highlight);border-radius:3px;}");
    transfers->addWidget(progress);
    directory=new Key("setupDirectory","Folder…",G::Folder);
    directory->setAccessibleName("Plug-in destination");showFolder();
    connect(directory,&QPushButton::clicked,this,[this]{chooseRoot();});
    install=new Key("setupInstall",updater?"Update selected":"Install",G::Add,true);
    connect(install,&QPushButton::clicked,this,[this]{perform();});
    stopTransfer=new Key("setupCancelTransfer","Cancel installation",G::Stop);
    stopTransfer->hide();
    connect(stopTransfer,&QPushButton::clicked,this,[this]{
        stopTransfer->setEnabled(false);message("Cancelling safely…");ports.cancel();
    });
    openFolder=new Key("setupOpenFolder","Open folder",G::Folder);
    openFolder->hide();
    connect(openFolder,&QPushButton::clicked,this,[this]{
        if(!staged.isEmpty()&&!QDesktopServices::openUrl(QUrl::fromLocalFile(staged)))
            message("Open this folder after closing Studio: "+QDir::toNativeSeparators(staged));
    });
    auto* transfer=new QHBoxLayout;transfer->setSpacing(6);
    transfer->addWidget(directory,1);transfer->addWidget(install,1);
    transfer->addWidget(stopTransfer);transfer->addWidget(openFolder);transfers->addLayout(transfer);
    previous=new Key("setupBack","Back",G::Back);
    next=new Key("setupNext","Continue",G::Forward,true);
    navigation->addWidget(previous);navigation->addStretch();
    navigation->addWidget(next);
    connect(previous,&QPushButton::clicked,this,[this]{
        if(!busy && !leaving && int(page)>0)change(Page(int(page)-1));
    });
    connect(next,&QPushButton::clicked,this,[this]{advance();});
    if(update && !update->ok)message(update->message);
    change(updater?Page::Plugins:draft.page);
}

void Setup::bindProducts(){
    plugList=new QWidget;
    auto* list=new QVBoxLayout(plugList);list->setContentsMargins(0,0,0,0);list->setSpacing(3);
    for(const auto& product:products){
        auto* line=new QHBoxLayout;line->setSpacing(4);list->addLayout(line);
        auto* toggle=new Key("setupPick-"+product.id,product.name);
        switches.insert(product.id,toggle);
        const bool pick=product.available && (updater || draft.selected.contains(product.id));
        toggle->asSwitch(pick);toggle->setEnabled(product.available);
        if(pick)selected.append(product.id);
        if(product.available){
            toggle->annotation=product.installedVersion.isEmpty()?product.version:
                product.installedVersion+" → "+product.version;
        }else{
            // Publication and compatibility are independent. Never invent
            // a version from a different branch or offer its binary here.
            auto state=product.reason.isEmpty()||product.reason.size()>22?QString("Unavailable"):product.reason;
            toggle->annotation=product.version.isEmpty()?state:product.version+"  ·  "+state;
        }
        // In the first-run installer, show what the product *does* without
        // requiring a tooltip or opening one details dialog per instrument.
        if(!updater && !product.role.isEmpty()){
            toggle->role=product.role;
            toggle->setMinimumHeight(61);
        }
        const auto detail=product.available?product.description:toggle->annotation;
        toggle->setAccessibleDescription(toggle->role.isEmpty()?detail:toggle->role+". "+detail);
        toggle->setProperty("releaseState",toggle->annotation);
        toggle->setToolTip(product.available?product.description:product.reason);
        line->addWidget(toggle,1);
        connect(toggle,&QPushButton::clicked,this,[this,id=product.id](bool checked){
            if(checked)selected.append(id);
            else selected.removeAll(id);
            if(!updater){draft.selected=selected;save(Status::Started);}
            updateSelection();
        });
        auto* info=new Key("setupInfo-"+product.id,"?");
        info->setAccessibleName("About "+product.name);
        info->setToolTip("About "+product.name);
        info->setFixedWidth(46);line->addWidget(info);
        connect(info,&QPushButton::clicked,this,[this,product]{help(product);});
    }
    controls->addWidget(plugList);
}
void Setup::updateSelection(){
    install->setEnabled(!busy && !selected.isEmpty());
    if(page==Page::Plugins && !updater){
        next->setText(selected.isEmpty()?"Finish setup":"Skip for now");
        next->setAccessibleName(next->text());
    }
}
void Setup::showFolder(){
    const auto native=QDir::toNativeSeparators(draft.root);
    directory->setText(native.isEmpty()?"Folder…":native);
    directory->setToolTip(native.isEmpty()?"Choose the folder once for all plug-ins":native);
    directory->setAccessibleDescription(native);
}
bool Setup::chooseRoot(){
    const auto chosen=ports.chooseDirectory(this,draft.root);
    if(chosen.isEmpty())return false;
    const auto root=Folders::normalized(chosen);
    auto test=studio.prefs.folders;
    const auto check=test.add(Source::Plugins,root);
    if(check==FolderResult::Invalid || check==FolderResult::Full){
        message(check==FolderResult::Full?"Remove a plug-in folder in Options first.":"Choose a valid folder.");
        return false;
    }
    draft.root=root;showFolder();message({});
    if(!updater)save(Status::Started);
    return true;
}
void Setup::help(const Product& product){
    if(details||busy||leaving)return;
    auto* dialog=new QDialog(this);
    details=dialog;dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setObjectName("setupProductDetails");dialog->setWindowTitle(product.name);
    dialog->setWindowModality(Qt::WindowModal);
    auto* outer=new QVBoxLayout(dialog);outer->setContentsMargins(4,4,4,4);
    class DetailPanel final : public QWidget {
        void paintEvent(QPaintEvent*) override {
            QPainter p(this);p.setRenderHint(QPainter::Antialiasing);
            plate(p,QRectF(rect()).adjusted(1,1,-1,-1),palette().window().color(),11);
        }
    };
    auto* panel=new DetailPanel;outer->addWidget(panel);
    auto* layout=new QVBoxLayout(panel);layout->setSpacing(14);layout->setContentsMargins(22,18,22,18);
    auto* name=copy(product.name,23,true);name->setWordWrap(false);
    layout->addWidget(name);
    layout->addWidget(copy(product.description,16));
    if(!product.available){
        layout->addWidget(copy(product.version.isEmpty()?product.reason:
            "Version "+product.version+"  ·  "+product.reason,13));
        if(!product.releaseUrl.isEmpty()){
            auto* releases=new Key("setupReleases","Official releases",G::Forward);
            releases->setToolTip(product.releaseUrl);
            layout->addWidget(releases);
            connect(releases,&QPushButton::clicked,dialog,[url=product.releaseUrl]{
                QDesktopServices::openUrl(QUrl(url));
            });
        }
    }
    else if(product.bytes>0)layout->addWidget(copy(QString("Version %1   /   %2 MB")
            .arg(product.version).arg(product.bytes/1000000.,0,'f',1),13));
    auto* close=new Key("setupCloseHelp","Close");
    layout->addWidget(close,0,Qt::AlignRight);
    connect(close,&QPushButton::clicked,dialog,&QDialog::accept);
    connect(dialog,&QDialog::finished,this,[this]{details=nullptr;});
    dialog->setFixedWidth(std::min(430,std::max(240,width()-28)));
    dialog->resize(dialog->width(),std::max(215,outer->totalHeightForWidth(dialog->width())));
    dialog->open();close->setFocus();
}

void Setup::change(Page target){
    if(busy||leaving)return;
    if(!updater)draft.page=target;
    const bool plugins=target==Page::Plugins;
    const bool done=target==Page::Done;
    if(!updater)message({});
    optIn->setVisible(target==Page::Updates);
    finishes->setVisible(target==Page::Themes);
    plugList->setVisible(plugins);
    directory->setVisible(plugins&&!updater);
    install->setVisible(plugins);
    previous->setVisible(!updater&&target!=Page::Welcome&&!done);
    next->setVisible(!updater);
    next->setText(done?"Open Studio":"Continue");
    next->setAccessibleName(next->text());
    later->setVisible(!done);
    switch(target){
    case Page::Welcome:
        heading(target,"Welcome to Ayaori Studio",
                "Choose how Studio looks, decide when to check for updates and pick any plug-ins you want.");
        break;
    case Page::Updates:
        heading(target,"Check for updates at startup?",
            "Studio can check GitHub for new versions of Studio and your plug-ins. Nothing downloads until you approve it.");
        break;
    case Page::Themes:
        heading(target,"Choose a finish","Preview a theme here. Change it later in Options → Theme.");
        break;
    case Page::Plugins:
        heading(target,updater?"Updates available":"Choose your plug-ins",
            updater?"Select the updates you want. A new copy of Studio will stay separate from the running app.":
            "All optional. Select a plug-in, or press ? to learn more.");
        updateSelection();
        break;
    case Page::Done:
        heading(target,"OK! All set :D","Welcome to Ayaori Studio!");
        QTimer::singleShot(2200,this,[this]{if(page==Page::Done)leave();});
        break;
    }
    if(!updater && !done && !(target==Page::Welcome && draft.status==Status::Complete))
        save(Status::Started);
    if(target==Page::Updates)optIn->setFocus();
    else if(target==Page::Themes){
        if(auto* group=finishes->findChild<QButtonGroup*>()){
            if(auto* selected=group->checkedButton())selected->setFocus();
            else if(!group->buttons().isEmpty())group->buttons().front()->setFocus();
        }
    }else if(plugins){
        for(auto* button:plugList->findChildren<QPushButton*>())if(button->isEnabled()){button->setFocus();break;}
    }
    else next->setFocus();
}
void Setup::advance(){
    if(busy || leaving || updater || details)return;
    if(page==Page::Plugins){
        auto prefs=studio.prefs;
        if(const auto* chosen=choice(draft.theme)){
            prefs.theme=chosen->value;prefs.accent=Accent::Automatic;
        }
        if(prefs!=studio.prefs){
            if(!writePreferences(studio.settingsPath,prefs)){
                message("Cannot save your theme. Check folder permissions or skip setup.");return;
            }
            studio.applyPreferences(prefs);
        }
        if(!save(Status::Complete))return;
        change(Page::Done);
    }else if(page==Page::Done)leave();
    else change(Page(int(page)+1));
}
void Setup::lock(bool state){
    busy=state;
    if(exitKey)exitKey->setEnabled(!state);
    for(auto* key:{later,next,previous,directory,install})key->setEnabled(!state);
    plugList->setEnabled(!state);
    directory->setVisible(!state && !updater);
    install->setVisible(!state);
    openFolder->setVisible(!state && !staged.isEmpty());
    progress->setVisible(state);
    stopTransfer->setVisible(state);stopTransfer->setEnabled(state);
    if(state)stopTransfer->setFocus();else updateSelection();
}
void Setup::perform(){
    if(busy||leaving||selected.isEmpty()||details)return;
    const bool needFolder=std::any_of(products.begin(),products.end(),[this](const Product& p){
        return !p.studio && selected.contains(p.id);
    });
    if(needFolder && (draft.root.isEmpty()||!QDir(draft.root).exists())&&!chooseRoot())return;
    if(needFolder){
        auto copy=studio.prefs.folders;
        if(copy.add(Source::Plugins,draft.root)==FolderResult::Full){
            message("Remove a plug-in folder in Options first.");return;
        }
    }
    message("Preparing installation…");progress->setRange(0,0);
    lock(true);
    const auto guard=QPointer<Setup>(this);
    if(!ports.install(selected,draft.root,
        [guard](Result result){if(guard && guard->busy)guard->finishInstall(std::move(result));},
        [guard](QString id,int percent){
            if(!guard || !guard->busy || !guard->stopTransfer->isEnabled())return;
            guard->progress->setRange(0,100);
            guard->progress->setValue(std::clamp(percent,0,100));
            if(auto* row=guard->switches.value(id))guard->message(
                "Installing "+row->text()+"…  "+QString::number(guard->progress->value())+"%");
        })){
        lock(false);message("Installation did not start. Try again.");
    }
}
void Setup::finishInstall(Result result){
    lock(false);
    QString note=result.message;
    if(!result.installed.isEmpty()){
        auto prefs=studio.prefs;
        const auto add=prefs.folders.add(Source::Plugins,draft.root);
        if(add==FolderResult::Added && writePreferences(studio.settingsPath,prefs))studio.applyPreferences(prefs);
        else if(add==FolderResult::Duplicate)studio.library->scan(prefs.folders);
        else note+="  Add this folder in Options → Plug-in folders: "+QDir::toNativeSeparators(draft.root);
        for(const auto& id:result.installed){
            selected.removeAll(id);
            if(auto* toggle=switches.value(id)){
                toggle->setChecked(false);toggle->setEnabled(false);toggle->annotation="Installed";
                toggle->setAccessibleDescription("Installed");toggle->update();
            }
        }
        if(!updater){
            draft.selected=selected;
            if(!save(Status::Started))note+="  The setup folder could not be saved.";
        }
    }
    if(!result.studioStaged.isEmpty()){
        staged=result.studioStaged;openFolder->show();
        for(const auto& p:products)if(p.studio){
            selected.removeAll(p.id);
            auto* toggle=switches.value(p.id);
            toggle->setChecked(false);toggle->setEnabled(false);toggle->annotation="Ready";toggle->update();
        }
    }
    message(note.isEmpty()?(result.cancelled?"Installation cancelled.":result.ok?"Installed.":"Could not install."):note);
    updateSelection();
    if(updater && selected.isEmpty()){later->setText("Close");later->setAccessibleName("Close");}
    if(!updater && selected.isEmpty())next->setFocus();
    else later->setFocus();
}

bool Setup::save(Status status){
    if(updater)return true;
    auto state=draft;
    state.status=status;
    if(status==Status::Complete){state.page=Page::Done;state.theme.clear();}
    if(!state.write(studio.settingsPath)){
        message("Setup choices could not be saved. You can still skip setup.");
        return false;
    }
    draft.status=status;
    return true;
}
void Setup::leave(){
    if(busy||leaving||details)return;
    leaving=true;
    if(!updater)applyTheme(studio.prefs.theme,studio.prefs.accent);
    if(enter)std::exchange(enter,{})();
    if(owner.reduced || QApplication::platformName()=="offscreen"){
        done(QDialog::Accepted);return;
    }
    auto* out=new QPropertyAnimation(this,"windowOpacity",this);
    out->setDuration(220);out->setStartValue(1.);out->setEndValue(0.);
    connect(out,&QPropertyAnimation::finished,this,[this]{done(QDialog::Accepted);});
    out->start(QAbstractAnimation::DeleteWhenStopped);
}
void Setup::reject(){
    if(busy||leaving||details)return;
    if(!enter){skip();return;} // Options and updates belong to a running Studio.
    // Every unfinished page already has a resumable draft. X, Alt+F4 and
    // Escape must not opt in, record Skip, or invoke the workspace callback.
    leaving=true;
    enter={};
    applyTheme(studio.prefs.theme,studio.prefs.accent);
    QDialog::reject();
}
void Setup::skip(){
    if(busy||leaving||details)return;
    if(!updater && page!=Page::Done && draft.status!=Status::Complete && !save(Status::Later))
        studio.status->setText("Setup could not be saved. Check access to your preferences folder.");
    leave();
}
void Setup::keyPressEvent(QKeyEvent* event){
    if(event->key()==Qt::Key_Return || event->key()==Qt::Key_Enter){
        event->accept();
        if(event->isAutoRepeat())return;
        if(auto* button=qobject_cast<QAbstractButton*>(focusWidget())){
            if(button->isEnabled())button->click();
        }else if(!updater)advance();
        return;
    }
    QDialog::keyPressEvent(event);
}
} // namespace

void activate(Window& studio,StartupSplash& splash,
              bool reduced,Callback enter,Ports* fixtures){
    auto* host=new Host(studio,reduced,fixtures);
    if(State::read(studio.settingsPath).autoOpen()){
        splash.intoSetup(screenFor(splash),[host,&splash,enter=std::move(enter)]{
            host->open(true,enter);
            splash.hide();
        });
        return;
    }
    enter();
    QTimer::singleShot(0,host,[host]{host->check(false);});
}
}
