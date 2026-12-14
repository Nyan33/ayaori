// SPDX-License-Identifier: GPL-3.0-only
#include "selector.hpp"
#include "controls.hpp"
#include "hardware.hpp"
#include <QApplication>
#include <QListView>
#include <QMouseEvent>
#include <algorithm>
#include <QScreen>
#include <QStyle>
#include <QStyledItemDelegate>
#include <QStyleOptionComboBox>

namespace ui {
namespace {
constexpr int textLeft=10,arrowSpace=32,checkSpace=28;
void focusFrame(QPainter& p,QRect area){
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(amber,1));
    p.drawRoundedRect(QRectF(area).adjusted(2.5,2.5,-2.5,-2.5),2,2);
}
void caption(QPainter& p,QRect area,Qt::LayoutDirection direction,const QString& text,
             const QIcon& icon,bool enabled){
    if(!icon.isNull()){
        QRect iconArea(area.left(),area.center().y()-8,16,16);
        icon.paint(&p,QStyle::visualRect(direction,area,iconArea),Qt::AlignCenter,
                   enabled?QIcon::Normal:QIcon::Disabled);
        if(direction==Qt::RightToLeft)area.adjust(0,0,-20,0);
        else area.adjust(20,0,0,0);
    }
    if(area.width()<=0)return;
    p.setPen(enabled?ink:dim);
    p.drawText(area,Qt::AlignVCenter|QStyle::visualAlignment(direction,Qt::AlignLeft),
               p.fontMetrics().elidedText(text,Qt::ElideRight,area.width()));
}
class List final : public QListView {
public:
    List(){
        setFrameShape(QFrame::NoFrame);
        setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        setMouseTracking(true);
        setTextElideMode(Qt::ElideRight);
        setVerticalScrollMode(QListView::ScrollPerItem);
    }
protected:
    void paintEvent(QPaintEvent* event) override{
        {
            QPainter p(viewport());
            hardware::popup(p,viewport()->rect());
        }
        QListView::paintEvent(event);
    }
};
class Item final : public QStyledItemDelegate {
    const Selector& box;
public:
    explicit Item(Selector& owner):QStyledItemDelegate(&owner),box(owner){}
    QSize sizeHint(const QStyleOptionViewItem& o,const QModelIndex& idx) const override{
        const int room=idx.data(Qt::DecorationRole).isNull()?0:20;
        const int h=box.minimumHeight()>=42?44:32;
        return {o.fontMetrics.horizontalAdvance(idx.data().toString())+textLeft+checkSpace+room+8,
                std::max(h,o.fontMetrics.height()+12)};
    }
    void paint(QPainter* painter,const QStyleOptionViewItem& o,const QModelIndex& idx) const override{
        auto& p=*painter;
        p.save();p.setClipRect(o.rect,Qt::IntersectClip);
        const bool current=box.currentIndex()==idx.row();
        const bool enabled=(o.state&QStyle::State_Enabled) && (idx.flags()&Qt::ItemIsEnabled);
        const bool over=o.state&QStyle::State_MouseOver;
        const bool highlight=enabled && (o.state&QStyle::State_Selected);
        const bool down=enabled && over && QApplication::mouseButtons().testFlag(Qt::LeftButton);
        const auto bounds=o.rect.adjusted(4,2,-4,-2);
        hardware::row(p,bounds,current,highlight,down,enabled);
        p.setRenderHint(QPainter::Antialiasing);
        if(highlight && (o.state&QStyle::State_HasFocus))focusFrame(p,bounds);
        const auto face=bounds.translated(0,down?1:0);
        const auto text=QStyle::visualRect(o.direction,face,face.adjusted(checkSpace,0,-textLeft,0));
        auto font=o.font;
        if(current)font.setWeight(QFont::DemiBold);
        p.setFont(font);
        caption(p,text,o.direction,idx.data().toString(),qvariant_cast<QIcon>(idx.data(Qt::DecorationRole)),enabled);
        if(current){
            const auto x=o.direction==Qt::RightToLeft?face.right()-12:face.left()+12;
            const auto y=face.center().y();
            p.setPen(QPen(enabled?amber:dim,1.8,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
            p.drawPolyline(QPolygonF{{x-4.,y+.0},{x-1.,y+3.},{x+5.,y-3.}});
        }
        p.restore();
    }
};
}

Selector::Selector(QWidget* parent):QComboBox(parent){
    setAttribute(Qt::WA_Hover);
    setCursor(Qt::ArrowCursor);
    setView(new List);
    setItemDelegate(new Item(*this));
}
QSize Selector::sizeHint() const{
    auto hint=QComboBox::sizeHint();
    hint.setHeight(std::max(32,hint.height()));
    hint.rwidth()+=10;
    return hint;
}
void Selector::showPopup(){
    if(!count())return;
    const auto* screen=this->screen();
    const int limit=screen?std::max(1,screen->availableGeometry().width()-24):800;
    // The closed control may elide long paths; the popup should use the
    // available width instead, without expanding the whole toolbar.
    const int widthHint=view()->sizeHintForColumn(modelColumn())+16;
    view()->setMinimumWidth(std::min(limit,std::max(width(),widthHint)));
    view()->doItemsLayout(); // Refresh cached row heights after a density change.
    QComboBox::showPopup();
    update();
}
void Selector::hidePopup(){
    QComboBox::hidePopup();
    update();
}
void Selector::mousePressEvent(QMouseEvent* e){
    if(!isEditable() && e->button()==Qt::LeftButton && isEnabled()){
        pressed=true;repaint();
    }
    QComboBox::mousePressEvent(e);
    if(pressed){pressed=false;update();}
}
void Selector::paintEvent(QPaintEvent* event){
    if(isEditable()){QComboBox::paintEvent(event);return;}
    QStyleOptionComboBox o;
    initStyleOption(&o);
    const bool open=view()->isVisible();
    const bool rtl=layoutDirection()==Qt::RightToLeft;
    QPainter p(this);
    hardware::combo(p,rect(),open,pressed,underMouse(),isEnabled(),rtl);
    p.setRenderHint(QPainter::Antialiasing);
    if(hasFocus() && !open)focusFrame(p,rect());
    const auto face=rect().translated(0,pressed||open?1:0);
    const auto label=QStyle::visualRect(layoutDirection(),face,face.adjusted(textLeft,0,-arrowSpace,0));
    caption(p,label,layoutDirection(),o.currentText,o.currentIcon,isEnabled());
    const double x=rtl?14:width()-14,y=face.center().y()+0.5,dy=open?1.8:-1.8;
    p.setPen(QPen(!isEnabled()?dim:open||hasFocus()?amber:ink,1.6,
                  Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
    p.drawPolyline(QPolygonF{{x-4,y+dy},{x,y-dy},{x+4,y+dy}});
}
}
