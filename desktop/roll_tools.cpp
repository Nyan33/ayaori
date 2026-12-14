// SPDX-License-Identifier: GPL-3.0-only
#include "window.hpp"
#include "channels.hpp"
#include "scale.hpp"
#include <QAbstractItemView>
#include <QPainterPath>
#include <QStyleOptionComboBox>

namespace ui {
namespace {
// Read-only address, never a new pattern picker. Keep the track and linked
// state visible as the browser narrows the available tool strip.
class PhraseLabel final: public QLabel {
    QString name,span,occurrence,shortPass;
    QColor accent;
public:
    PhraseLabel(){
        setObjectName("phraseAddress");
        setTextFormat(Qt::PlainText);
        setFont(type(12,true));
        setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Expanding);
        setMinimumWidth(84);
        setFocusPolicy(Qt::NoFocus);
    }
    void describe(const Window& w){
        const auto pass=w.roll->passage();
        name=w.trackTitle(w.track);
        accent=trackColor[w.track];
        const int from=w.song.meter.position(pass.first).bar;
        const int to=w.song.meter.position(pass.end-1).bar;
        span=pass.placed()?(from==to?QString::number(from):QString("%1–%2").arg(from).arg(to)):QString();
        occurrence=pass.count>1?QString("Linked · pass %1 of %2").arg(pass.index).arg(pass.count):QString();
        shortPass=pass.count>1?QString("↻%1/%2").arg(pass.index).arg(pass.count):QString();
        const auto where=pass.placed()?(from==to?"Bar ":"Bars ")+span:QString("Unplaced");
        setText(name+"  ·  "+where+(occurrence.isEmpty()?QString():"  ·  "+occurrence));
        setAccessibleName(text());
        setToolTip(text()+(occurrence.isEmpty()?QString():"\nEditing a note changes all linked passes of this phrase."));
        update();
    }
    void paintEvent(QPaintEvent*) override {
        const auto fm=fontMetrics();
        auto region=rect().adjusted(7,0,-6,0);
        const int total=region.width();
        QString detail=text().mid(name.size());
        if(fm.horizontalAdvance(text())>total){
            detail=span.isEmpty()?" · Unplaced":" · "+span;
            if(!shortPass.isEmpty())detail+="  "+shortPass;
            if(total-fm.horizontalAdvance(detail)<36 && !shortPass.isEmpty())detail=" "+shortPass;
        }
        const int labelWidth=std::max(0,total-fm.horizontalAdvance(detail));
        const auto title=fm.elidedText(name,Qt::ElideMiddle,labelWidth);
        QPainter p(this);p.setPen(accent);
        p.drawText(region,Qt::AlignVCenter|Qt::AlignLeft,title);
        region.setLeft(region.left()+fm.horizontalAdvance(title));
        p.setPen(dim);p.drawText(region,Qt::AlignVCenter|Qt::AlignLeft,detail);
    }
};
// Keep the keyboard, popup and accessibility behavior of QComboBox. Paint
// its closed state as an inset readout, not the platform's raised arrow key.
class RollSelector final : public QComboBox {
public:
    RollSelector(){
        setFont(type(12));
        setFixedHeight(32);
        setAttribute(Qt::WA_Hover);
        setCursor(Qt::ArrowCursor);
    }
    static void fitItems(QComboBox* field, bool roots=false){
        // The inset and arrow consume 31 px. Use the polished font, not
        // sample text from another platform. Reserve both root spellings
        // up front so changing key cannot move the adjacent snap button.
        field->ensurePolished();
        const auto fm=field->fontMetrics();
        int widest=0;
        for(int i=0;i<field->count();++i){
            widest=std::max(widest,fm.horizontalAdvance(field->itemText(i)));
            if(roots)for(int mode=0;mode<int(modes.size());++mode)
                widest=std::max(widest,fm.horizontalAdvance(tonicName(i,mode)));
        }
        field->setFixedWidth(std::max(field->minimumWidth(),widest+34));
    }
    void paintEvent(QPaintEvent*) override {
        QStyleOptionComboBox style;
        initStyleOption(&style);
        const bool active=hasFocus() || style.state.testFlag(QStyle::State_On);
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        QRectF frame=QRectF(rect()).adjusted(1.5,2.5,-1.5,-2.5);
        p.setBrush(floorInk);
        p.setPen(active ? amber : isEnabled() && underMouse() ? grid.lighter(145) : seam);
        p.drawRoundedRect(frame,3,3);
        if(!active)line(p,6,height()-4,width()-7,height()-4,grid);
        auto color=isEnabled() ? ink : low;
        p.setPen(color);
        const auto label=rect().adjusted(9,0,-22,0);
        p.drawText(label,Qt::AlignVCenter|Qt::AlignLeft,
                   fontMetrics().elidedText(currentText(),Qt::ElideRight,label.width()));
        QPainterPath arrow; qreal x=width()-12.5,y=height()/2.0;
        arrow.moveTo(x-3,y-1.5);arrow.lineTo(x,y+1.5);arrow.lineTo(x+3,y-1.5);
        p.setPen(QPen(active ? amber : dim,1.5,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
        p.setBrush(Qt::NoBrush);p.drawPath(arrow);
    }
};
}

void Window::buildTools(QBoxLayout* box){
    tools=row(bar(box,42),4);
    // Keep the shell stationary; every key retains its own travel, shortcut
    // and hit rectangle. View controls contract to Return on a plain track.
    auto bank=[this](const char* id){
        auto* group=new KeyBank(QString::fromLatin1(id));
        tools->addWidget(group);
        return group->keys;
    };
    auto* editKeys=bank("pianoEditBank");
    selectTool=button(editKeys,G::Select,"Select / move notes\tV",[this]{roll->changeTool(Roll::Select);});
    pencil=button(editKeys,G::Draw,"Draw and move notes · Right-click to erase\tB",[this]{roll->changeTool(Roll::Draw);});
    rubber=button(editKeys,G::Erase,"Erase notes\tE",[this]{roll->changeTool(Roll::Erase);});
    for(auto button:{selectTool,pencil,rubber})button->setCheckable(true);
#ifdef AYAORI_HAS_NOTE_SLIDES
    slide=button(editKeys,G::Glide,"Slide a held note to a target pitch\tS",[this]{roll->changeTool(Roll::Glide);});
    slide->setCheckable(true);slide->setObjectName("slide");
#endif
    tools->addSpacing(10);
    auto* gridKeys=bank("pianoGridBank");
    const auto combo=[&](const QString& name,const QString& hint,int width){
        auto field=new RollSelector;
        field->setObjectName(name);
        field->setAccessibleName(hint);
        field->setToolTip(hint);
        field->setFixedWidth(width);
        field->setMaxVisibleItems(16);
        gridKeys->addWidget(field);
        return field;
    };
    gridSnap=combo("gridSnap","Time grid",64);
    gridSnap->addItems({"1/16","1/8","1/4","1/2"});
    connect(gridSnap,&QComboBox::activated,this,[this](int i){
        roll->step=1<<i;roll->update();roll->setFocus();
    });
    gridKeys->addSpacing(2);
    scaleRoot=combo("scaleRoot","Root note",52);
    scaleRoot->addItems({"C","C#","D","D#","E","F","F#","G","G#","A","A#","B"});
    scaleMode=combo("scaleMode","Highlight notes in this scale",150);
    for(const auto& mode:modes)scaleMode->addItem(QString::fromLatin1(mode.name));
    RollSelector::fitItems(gridSnap);
    RollSelector::fitItems(scaleRoot,true);
    RollSelector::fitItems(scaleMode);
    scaleMode->view()->setMinimumWidth(std::max(178,scaleMode->width()));
    scaleSnap=button(gridKeys,G::PitchSnap,"Snap new notes and pitch edits to the scale",[this]{
        roll->cancel();
        edit([this]{song.scaleSnap=scaleSnap->isChecked();});
        roll->setFocus();
    });
    scaleSnap->setObjectName("scaleSnap");scaleSnap->setCheckable(true);
    connect(scaleRoot,&QComboBox::activated,this,[this](int i){
        roll->cancel();
        edit([this,i]{song.scaleRoot=i;});
        roll->setFocus();
    });
    connect(scaleMode,&QComboBox::activated,this,[this](int i){
        roll->cancel();
        edit([this,i]{song.scaleMode=i;if(!i)song.scaleSnap=false;});
        roll->setFocus();
    });
    tools->addSpacing(3);
    phraseTitle=new PhraseLabel;
    tools->addWidget(phraseTitle,1);
    auto* viewKeys=bank("pianoViewBank");
    ghost=button(viewKeys,G::Ghost,"Ghost notes from other tracks",[this]{
        roll->ghost=ghost->isChecked();roll->update();roll->setFocus();
    });
    ghost->setCheckable(true);ghost->setChecked(true);
    keyButton=button(viewKeys,G::Keyboard,"Play VST3 on typing keyboard\tCtrl+K",[this]{toggleKeys();});
    keyButton->setObjectName("liveVstKeyboard");
    keyButton->setCheckable(true);
    auto back=button(viewKeys,G::Return,"Return to arrangement\tF7",[this]{changeView(View::Arrange);});
    back->setObjectName("backToArrangement");
    for(auto* tool:tools->parentWidget()->findChildren<QToolButton*>())
        if(auto* key=dynamic_cast<Button*>(tool))key->hardware=true;
}
void Window::syncRollTools(){
    for(int pc=0;pc<scaleRoot->count();++pc){
        const auto name=tonicName(pc,song.scaleMode);
        if(name!=scaleRoot->itemText(pc))scaleRoot->setItemText(pc,name);
    }
    scaleRoot->setCurrentIndex(song.scaleRoot);
    scaleMode->setCurrentIndex(song.scaleMode);
    const bool melodic=!drumMap(song,track);
    scaleMode->setVisible(melodic);
    scaleRoot->setVisible(melodic);
    scaleSnap->setVisible(melodic);
    scaleMode->setEnabled(melodic);
    scaleRoot->setEnabled(melodic && song.scaleMode!=0);
    scaleSnap->setChecked(melodic && song.scaleSnap && song.scaleMode!=0);
    scaleSnap->setEnabled(melodic && song.scaleMode!=0);
    scaleSnap->setToolTip(song.scaleMode?"Snap new notes and pitch edits to the scale":"Choose a scale to enable pitch snap");
    roll->refreshGuides();
    ghost->setVisible(!roll->guides.empty());
    static_cast<PhraseLabel*>(phraseTitle)->describe(*this);
    duplicateAction->setEnabled(song.tracks[track].active && !clip().notes.empty() &&
                                song.tracks[track].clips[1-slot].notes.empty());
}
}
