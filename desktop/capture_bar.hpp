// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "controls.hpp"
#include <QHideEvent>
#include <QLineEdit>
#include <QAbstractSpinBox>
#include <QMenu>
#include <QPointer>
#include <QShortcut>
#include <cstdint>

namespace ui {
// A single arm belongs to an editor, never to the globally selected strip.
// The host list also works for instruments without editor gesture callbacks.
class CaptureBar final : public QWidget {
    inline static QPointer<CaptureBar> active;
    Button* arm;
    Button* list;
    QLabel* caption;
    QMenu* menu;
    QShortcut* escape;
    std::function<void()> choose;
    uint64_t epoch=0;
    void updateArm(bool on){
        ++epoch;
        if(on){
            if(active && active!=this)active->cancel();
            active=this;
        }else if(active==this)active.clear();
        const QString hint=on?"Waiting for a control · Esc to cancel":"Create automation from next control";
        escape->setEnabled(on);
        arm->setAccessibleName(hint);arm->setToolTip(hint);
        caption->setText(on?"Move a control  ·  Esc":"Automation");
        caption->setToolTip(hint);
        update();
        if(onArm)onArm(on);
    }
    void paintEvent(QPaintEvent*) override{
        // Part of the host chrome, never a floating pair of keycaps.
        QPainter p(this);
        QLinearGradient fill(0,0,0,height());
        fill.setColorAt(0,slab);fill.setColorAt(1,bed);
        p.fillRect(rect(),fill);
        line(p,0,height()-1,width()-1,height()-1,armed()?amber:seam);
    }
    void hideEvent(QHideEvent* e) override{
        ++epoch;cancel();QWidget::hideEvent(e);
    }
public:
    std::function<void(bool)> onArm;
    explicit CaptureBar(QWidget* parent,bool touch):QWidget(parent){
        setObjectName("captureBar");
        setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Fixed);
        setFixedHeight(touch?50:38);
        auto* row=new QHBoxLayout(this);row->setContentsMargins(8,3,8,3);row->setSpacing(6);
        arm=new Button(G::Capture,"Create automation from next control",true);
        arm->setObjectName("captureArm");arm->setCheckable(true);arm->setEnabled(false);
        row->addWidget(arm);
        caption=new QLabel;caption->setObjectName("captureHint");caption->setTextFormat(Qt::PlainText);
        caption->setFont(type(12,true));
        row->addWidget(caption);
        list=new Button(G::More,"Choose an automatable parameter",true);
        list->setObjectName("captureList");list->setEnabled(false);row->addWidget(list);
        row->addStretch(1);
        for(auto* b:{arm,list})b->setFixedSize(touch?44:34,touch?44:32);
        menu=new QMenu(this);menu->setObjectName("automationCandidates");
        connect(list,&QToolButton::clicked,this,[this]{
            if(choose){cancel();choose();return;}
            menu->popup(list->mapToGlobal(QPoint(0,list->height())));
        });
        escape=new QShortcut(QKeySequence(Qt::Key_Escape),this);
        escape->setContext(Qt::ApplicationShortcut);
        connect(escape,&QShortcut::activated,this,[this]{cancel();});
        connect(arm,&QAbstractButton::toggled,this,[this](bool on){updateArm(on);});
        updateArm(false);
    }
    bool armed() const noexcept{return active==this && arm->isChecked() && isVisible();}
    void cancel(){arm->setChecked(false);}
    void armNext(){if(isVisible() && arm->isEnabled())arm->setChecked(true);}
    uint64_t generation() const noexcept{return epoch;}
    void fallback(){
        if(!armed())return;
        caption->setText("Use the list · Esc");
        caption->setToolTip("Native editor unavailable. Select a parameter and adjust its value.");
    }
    void picker(std::function<void()> show){
        choose=std::move(show);arm->setEnabled(true);list->setEnabled(true);
    }
    void chooseMode(bool on){
        caption->setText(on?"Choose a control · … to exit":"Automation");
    }
    void unsupported(){
        if(!armed())return;
        caption->setText("Not automatable · use …");
        caption->setToolTip("Use … to choose an automatable parameter. Esc cancels capture.");
    }
    void context(QWidget* field,uint32_t id){
        QAction* source=nullptr;
        for(auto* a:menu->actions())if(a->data().toUInt()==id){source=a;break;}
        if(!source)return;
        field->setContextMenuPolicy(Qt::CustomContextMenu);
        if(auto* spin=qobject_cast<QAbstractSpinBox*>(field))
            if(auto* text=spin->findChild<QLineEdit*>())text->setContextMenuPolicy(Qt::NoContextMenu);
        connect(field,&QWidget::customContextMenuRequested,this,[this,field,source](QPoint p){
            auto* choices=new QMenu(this);choices->setObjectName("parameterMenu");
            choices->setAttribute(Qt::WA_DeleteOnClose);
            choices->addAction("Create automation clip",source,&QAction::trigger);
            choices->popup(field->mapToGlobal(p));
        });
    }
    void add(uint32_t id,QString title,std::function<void()> picked){
        arm->setEnabled(true);list->setEnabled(true);
        auto* action=menu->addAction(title.replace("&","&&"),this,[this,picked=std::move(picked)]{
            cancel();picked();
        });
        action->setData(id);
    }
    void seal(){
        if(menu->actions().isEmpty()){
            caption->setText("No automatable controls");
            arm->setToolTip(caption->text());list->setToolTip(caption->text());
        }
    }
};
}
