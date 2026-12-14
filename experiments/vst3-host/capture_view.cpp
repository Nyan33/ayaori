// SPDX-License-Identifier: GPL-3.0-only
// Only the separate VST3 worker ever hosts a third-party native editor.
#include "gesture_handler.hpp"
#include "pluginterfaces/gui/iplugview.h"
#include <QApplication>
#include <QDialog>
#include <QLabel>
#include <QPushButton>
#include <QSocketNotifier>
#include <QTimer>
#include <QVBoxLayout>
#include <cmath>
#include <stdexcept>
#include <utility>
#include <vector>

namespace ayaori::probe {
namespace {
class EditorFrame final:public U::Implements<U::Directly<IPlugFrame
#ifdef __linux__
        ,Linux::IRunLoop
#endif
        >> {
    QWidget& container;
    IPlugView& view;
#ifdef __linux__
    std::vector<std::pair<Linux::IEventHandler*,QSocketNotifier*>> notifiers;
    std::vector<std::pair<Linux::ITimerHandler*,QTimer*>> timers;
#endif
public:
    EditorFrame(QWidget& widget,IPlugView& plug):container(widget),view(plug){}
    bool size(const ViewRect& rect){
        const auto w=int64_t(rect.right)-rect.left,h=int64_t(rect.bottom)-rect.top;
        if(w<=0 || h<=0 || w>8192 || h>8192)return false;
        const auto ratio=container.devicePixelRatioF();
        container.setFixedSize(int(std::ceil(w/ratio)),int(std::ceil(h/ratio)));
        container.window()->adjustSize();
        return true;
    }
    tresult PLUGIN_API resizeView(IPlugView* source,ViewRect* rect) override{
        if(source!=&view || !rect || !size(*rect))return kInvalidArgument;
        return view.onSize(rect);
    }
#ifdef __linux__
    tresult PLUGIN_API registerEventHandler(Linux::IEventHandler* handler,Linux::FileDescriptor fd) override{
        if(!handler || fd<0 || notifiers.size()>=256)return kInvalidArgument;
        auto* n=new QSocketNotifier(fd,QSocketNotifier::Read,&container);
        notifiers.emplace_back(handler,n);
        QObject::connect(n,&QSocketNotifier::activated,n,
            [handler=IPtr<Linux::IEventHandler>(handler),fd]{handler->onFDIsSet(fd);});
        return kResultOk;
    }
    tresult PLUGIN_API unregisterEventHandler(Linux::IEventHandler* h) override{
        const auto count=std::erase_if(notifiers,[h](const auto& entry){
            if(entry.first!=h)return false;
            entry.second->setEnabled(false);entry.second->deleteLater();return true;
        });
        return count?kResultOk:kResultFalse;
    }
    tresult PLUGIN_API registerTimer(Linux::ITimerHandler* handler,Linux::TimerInterval interval) override{
        if(!handler || !interval || interval>3600000 || timers.size()>=256)return kInvalidArgument;
        auto* t=new QTimer(&container);timers.emplace_back(handler,t);
        QObject::connect(t,&QTimer::timeout,t,[handler=IPtr<Linux::ITimerHandler>(handler)]{handler->onTimer();});
        t->start(int(interval));return kResultOk;
    }
    tresult PLUGIN_API unregisterTimer(Linux::ITimerHandler* h) override{
        const auto count=std::erase_if(timers,[h](const auto& entry){
            if(entry.first!=h)return false;
            entry.second->stop();entry.second->deleteLater();return true;
        });
        return count?kResultOk:kResultFalse;
    }
#endif
};
}

std::optional<GestureResult> captureView(IEditController& controller,const std::vector<ExposedControl>& controls){
    int argc=1;char name[]="ayaori-vst3-worker";char* argv[]{name,nullptr};
#if defined(__linux__)
    // Do not invoke an unavailable Qt platform plug-in in headless builds.
    if(qEnvironmentVariableIsEmpty("DISPLAY"))throw std::runtime_error("No X11 display");
#endif
    QApplication app(argc,argv);
#ifdef _WIN32
    const auto type=kPlatformTypeHWND;
#else
    if(app.platformName()!="xcb")throw std::runtime_error("Native editor requires XEmbed");
    const auto type=kPlatformTypeX11EmbedWindowID;
#endif
    auto listener=owned(new GestureHandler(controls));
    if(controller.setComponentHandler(listener.get())!=kResultOk)throw std::runtime_error("Plugin has no edit handler");
    struct Unbind {IEditController& c;~Unbind(){c.setComponentHandler(nullptr);}} unbind{controller};
    auto view=owned(controller.createView(ViewType::kEditor));
    if(!view || view->isPlatformTypeSupported(type)!=kResultOk)throw std::runtime_error("No compatible native editor");
    QDialog host;host.setWindowTitle("Capture one control · Ayaori");
    QVBoxLayout layout(&host);layout.setSizeConstraint(QLayout::SetFixedSize);
    auto* label=new QLabel("Move a control  ·  Esc to cancel");
    auto* toolbar=new QHBoxLayout;
    label->setWordWrap(true);toolbar->addWidget(label,1);
    auto* fallback=new QPushButton("Use parameter list…");
    fallback->setAutoDefault(false);toolbar->addWidget(fallback);layout.addLayout(toolbar);
    // Keep an explicit exit even if an embedded window owns keyboard focus
    // or a plug-in simply never reports a usable gesture.
    QObject::connect(fallback,&QPushButton::clicked,&host,[&]{host.done(2);});
    auto* container=new QWidget;container->setAttribute(Qt::WA_NativeWindow);layout.addWidget(container);
    auto frame=owned(new EditorFrame(*container,*view));
    ViewRect size{};
    if(view->getSize(&size)!=kResultOk || !frame->size(size))throw std::runtime_error("Invalid editor size");
    (void)view->setFrame(frame.get());
    struct Detach {IPlugView& v;bool live{};~Detach(){if(live)v.removed();v.setFrame(nullptr);}} detach{*view};
    host.show();
    if(view->attached(reinterpret_cast<void*>(container->winId()),type)!=kResultOk)
        throw std::runtime_error("Could not attach editor");
    detach.live=true;view->onSize(&size);
    QTimer poll;
    QObject::connect(&poll,&QTimer::timeout,&host,[&]{if(listener->take())host.accept();});
    poll.start(16);
    // Initial plug-in state hydration is not a user gesture.
    QTimer::singleShot(0,&host,[&]{listener->arm();});
    const int choice=host.exec();
    if(choice==QDialog::Accepted)return listener->take();
    if(choice==2)return GestureResult{kNoParamId,0.}; // always rejected as a parameter; opens the host list
    listener->cancel();return {};
}
}
