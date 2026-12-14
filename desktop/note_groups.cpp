// SPDX-License-Identifier: GPL-3.0-only
#include "window.hpp"
#include "group_paint.hpp"
#include <QBoxLayout>
#include <QGridLayout>
#include <QKeyEvent>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QScreen>
#include <QWidgetAction>

namespace ui {
namespace {
class GroupKey final : public Button {
public:
    explicit GroupKey(Window& owner):Button(G::More,"Note group",true),w(owner){
        setObjectName("noteGroup");
        setFixedSize(34,32);setPopupMode(QToolButton::InstantPopup);
    }
    void paintEvent(QPaintEvent*) override{
        QPainter p(this);p.setRenderHint(QPainter::Antialiasing);
        const bool down=isDown();
        drawKeycap(p,rect().adjusted(1,2,-1,-2),down,false,underMouse(),keyboard.visible(this));
        paintGroupKey(p,rect(),w.roll?w.roll->colorGroup:0,down);
    }
private:
    Window& w;
};
class ApplyGroup final : public QPushButton {
public:
    ApplyGroup():QPushButton("Apply to selected notes"){
        setObjectName("applyNoteGroup");setFont(type(11,true));
        setFocusPolicy(Qt::StrongFocus);setAutoDefault(false);
    }
    void paintEvent(QPaintEvent*) override{
        QPainter p(this);
        drawKeycap(p,rect().adjusted(1,2,-1,-2),isDown(),false,isEnabled()&&underMouse(),hasFocus());
        p.setPen(isEnabled()?ink:dim);
        p.drawText(rect().translated(0,isDown()?1:0),Qt::AlignCenter,text());
    }
};
class GroupMenu final : public QMenu {
    class Chip final : public QToolButton {
    public:
        Chip(GroupMenu& parent,int number):owner(parent),index(number){
            setObjectName(QString("groupChoice%1").arg(number+1));
            const auto group=QString("Group %1").arg(number+1);
            setAccessibleName(group);setAccessibleDescription("Choose for new notes. Shift also colours selected notes.");
            setToolTip(group+"  ·  Shift to apply to selected notes");
            setCheckable(true);setFocusPolicy(Qt::StrongFocus);
            connect(this,&QToolButton::clicked,this,[this]{owner.choose(index,shift);});
        }
        void mouseReleaseEvent(QMouseEvent* e) override{
            shift=e->modifiers().testFlag(Qt::ShiftModifier);
            QToolButton::mouseReleaseEvent(e);shift=false;
        }
        void keyPressEvent(QKeyEvent* e) override{
            if(!owner.navigate(index,e))QToolButton::keyPressEvent(e);
        }
        void paintEvent(QPaintEvent*) override{
            QPainter p(this);paintGroupCell(p,rect(),index,isChecked(),underMouse(),isDown(),hasFocus());
        }
    private:
        GroupMenu& owner;
        int index;
        bool shift=false;
    };
    Window& w;
    GroupKey* key;
    std::array<Chip*,NoteGroups> cells{};
    QPushButton* apply;
    QWidget* content;
    void choose(int index,bool recolor){
        close();
        w.roll->setColorGroup(index,recolor);
        w.roll->setFocus();
    }
    bool navigate(int index,QKeyEvent* e){
        switch(e->key()){
        case Qt::Key_Home:index=0;break;
        case Qt::Key_End:index=NoteGroups-1;break;
        case Qt::Key_Left:if(index%4)--index;break;
        case Qt::Key_Right:if(index%4<3)++index;break;
        case Qt::Key_Up:if(index>=4)index-=4;break;
        case Qt::Key_Down:
            if(index<12){index+=4;break;}
            if(apply->isEnabled())apply->setFocus(Qt::TabFocusReason);
            return true;
        case Qt::Key_Space:case Qt::Key_Enter:case Qt::Key_Return:
            if(!e->isAutoRepeat())choose(index,e->modifiers().testFlag(Qt::ShiftModifier));
            return true;
        case Qt::Key_Escape:close();w.roll->setFocus();return true;
        default:return false;
        }
        cells[index]->setFocus(Qt::TabFocusReason);return true;
    }
    void keyPressEvent(QKeyEvent* event) override{
        if(apply->hasFocus()){
            if(event->key()==Qt::Key_Up){cells[w.roll->colorGroup]->setFocus(Qt::BacktabFocusReason);return;}
            if(event->key()==Qt::Key_Return || event->key()==Qt::Key_Enter){apply->click();return;}
        }
        for(int i=0;i<NoteGroups;++i)if(cells[i]->hasFocus() && navigate(i,event))return;
        QMenu::keyPressEvent(event);
    }
    void showEvent(QShowEvent* event) override{
        QMenu::showEvent(event);
        auto available=key->screen()->availableGeometry();
        auto anchor=key->mapToGlobal(QPoint(key->width()/2,key->height()+2));
        if(anchor.y()+height()>available.bottom())anchor.ry()-=height()+key->height()+4;
        auto at=QPoint(anchor.x()-width()/2,anchor.y());
        at.setX(std::clamp(at.x(),available.left(),std::max(available.left(),available.right()+1-width())));
        at.setY(std::clamp(at.y(),available.top(),std::max(available.top(),available.bottom()+1-height())));
        move(at);
        cells[w.roll->colorGroup]->setFocus(Qt::TabFocusReason);
    }
    void paintEvent(QPaintEvent*) override{
        QPainter p(this);hardware::popup(p,rect());
    }
public:
    GroupMenu(Window& owner,GroupKey* trigger):QMenu(trigger),w(owner),key(trigger){
        setObjectName("noteGroupPicker");
        content=new QWidget;
        auto grid=new QGridLayout(content);
        grid->setContentsMargins(4,4,4,4);grid->setSpacing(0);
        for(int i=0;i<NoteGroups;++i){
            cells[i]=new Chip(*this,i);
            grid->addWidget(cells[i],i/4,i%4);
        }
        apply=new ApplyGroup;
        connect(apply,&QPushButton::clicked,this,[this]{choose(w.roll->colorGroup,true);});
        grid->addWidget(apply,4,0,1,4);
        auto* panel=new QWidgetAction(this);panel->setDefaultWidget(content);addAction(panel);
        connect(this,&QMenu::aboutToShow,this,[this,panel]{
            const bool touch=w.prefs.touch;
            const int cw=touch?44:40,ch=touch?44:36,footer=touch?44:30;
            for(int i=0;i<NoteGroups;++i){
                cells[i]->setChecked(i==w.roll->colorGroup);
                cells[i]->setFixedSize(cw,ch);
            }
            apply->setFixedSize(4*cw,footer);
            const auto& notes=w.clip().notes;
            apply->setEnabled(!w.roll->gesture() && std::any_of(notes.begin(),notes.end(),[this](const auto& n){return w.roll->chosen(n.id);}));
            content->setFixedSize(4*cw+8,4*ch+8+footer);
            // QMenu caches QWidgetAction rectangles across calls. A change
            // to the child widget alone does not invalidate this cache.
            // Declare the new extent on the action before popup placement.
            panel->setData(content->size());
        });
    }
};
}
void Window::addGroupKey(QBoxLayout* keys){
    auto* key=new GroupKey(*this);
    key->banked=dynamic_cast<KeyBank*>(keys->parentWidget())!=nullptr;
    key->setMenu(new GroupMenu(*this,key));keys->addWidget(key);colorKey=key;
}
void Roll::syncGroupKey(){
    const auto name=QString("Group %1").arg(colorGroup+1);
    w.colorKey->setAccessibleName("Note group " + QString::number(colorGroup+1));
    w.colorKey->setToolTip(name+" · New notes and slide targets\nShift-click a colour to also apply it to selected notes.");
    w.colorKey->update();
}
void Roll::setColorGroup(int group,bool recolor){
    if(gesture() || group<0 || group>=NoteGroups)return;
    if(recolor && selected>=0){
        auto before=std::make_unique<Song>(w.song);
        for(auto& n:w.clip().notes)if(chosen(n.id))n.colorGroup=group;
        if(*before!=w.song && !w.commit(*before))return;
    }
    colorGroup=group;syncGroupKey();update();
}
}
