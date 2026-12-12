// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "hardware.hpp"
#include <QInputDialog>

namespace ay::ui {
class Steps final:public QWidget {
    static constexpr int head=24;
    int rows=0,row=0,col=0,before=0,origin=0;
    bool dragging=false;
    const AyParam* p[3]{};
    int left() const {return width()<440?54:78;}
    double cell() const{return (width()-left())/16.;}
    int rowHeight() const{return 34;}
    void locate(QPoint pos){
        col=qBound(0,int((pos.x()-left())/cell()),15);
        row=qBound(0,(pos.y()-head)/rowHeight(),rows-1);update();
    }
    void store(int val){
        int next=qBound(int(p[row]->minimum),val,int(p[row]->maximum));
        if(int(value(p[row]->id+col))!=next || col>=int(value(120))) {
            if(col>=int(value(120))) set(120,col+1);
            set(p[row]->id+col,next);
        }
        update();
    }
    void entry(){
        bool ok=false;
        int n=QInputDialog::getInt(this,"Step "+QString::number(col+1),name(p[row]->name),
            int(value(p[row]->id+col)),int(p[row]->minimum),int(p[row]->maximum),1,&ok);
        if(ok) {begin();store(n);commit();}
    }
public:
    QColor accent;
    std::function<float(U)> value;
    std::function<void(U,int)> set;
    std::function<void()> begin,commit;
    Steps(QColor color,QWidget* parent):QWidget(parent),accent(color){
        setFocusPolicy(Qt::StrongFocus);setObjectName("macro");
        setAccessibleName("Step editor");
        setToolTip("Drag a value up/down. Arrow keys move; +/- changes; Return enters a number; Backspace resets.");
    }
    void bind(const AyParam* x,const AyParam* y,const AyParam* z){
        rows=0;
        for(auto entry:{x,y,z}) if(entry) p[rows++]=entry;
        row=col=0;setFixedHeight(head+rowHeight()*rows+2);update();
    }
    void mousePressEvent(QMouseEvent* e) override {
        auto pt=e->position().toPoint();
        if(pt.x()<left() || !rows) return;
        locate(pt);begin();
        if(pt.y()<head){set(120,col+1);commit();return;}
        if(e->button()==Qt::RightButton) {store(int(p[row]->initial));commit();return;}
        before=int(value(p[row]->id+col));origin=pt.y();dragging=true;
        store(before);
    }
    void mouseMoveEvent(QMouseEvent* e) override {
        if(dragging) store(before+(origin-int(e->position().y()))/4);
    }
    void mouseDoubleClickEvent(QMouseEvent* e) override {
        if(!rows || e->position().x()<left() || e->position().y()<head) return;
        if(dragging) {dragging=false;commit();}
        locate(e->position().toPoint());entry();
    }
    void mouseReleaseEvent(QMouseEvent*) override {if(dragging){dragging=false;commit();}}
    void keyPressEvent(QKeyEvent* e) override {
        if(!rows){QWidget::keyPressEvent(e);return;}
        switch(e->key()) {
        case Qt::Key_Left:col=qMax(0,col-1);break;
        case Qt::Key_Right:col=qMin(15,col+1);break;
        case Qt::Key_Up:row=qMax(0,row-1);break;
        case Qt::Key_Down:row=qMin(rows-1,row+1);break;
        case Qt::Key_Enter:case Qt::Key_Return:entry();break;
        case Qt::Key_Plus:case Qt::Key_Equal:case Qt::Key_Minus:
            begin();store(int(value(p[row]->id+col))+(e->key()==Qt::Key_Minus?-1:1));commit();break;
        case Qt::Key_Backspace:begin();store(int(p[row]->initial));commit();break;
        default:QWidget::keyPressEvent(e);
        }
        update();
    }
    void paintEvent(QPaintEvent*) override {
        QPainter q(this);q.setRenderHint(QPainter::Antialiasing);
        int n=int(value(120)),start=int(value(122));
        q.setFont(type(width()<480?10:12));
        for(int i=0;i<rows;i++){
            int y=head+i*rowHeight();
            q.setPen(QColor("#cfd4dc"));
            q.drawText(QRect(2,y,left()-2,rowHeight()),Qt::AlignVCenter|Qt::AlignLeft,name(p[i]->name));
        }
        for(int j=0;j<16;j++) {
            double x=left()+j*cell();
            q.setPen(j>=n?QColor("#767d85"):(j==start-1?accent:QColor("#c0c6cd")));
            q.drawText(QRectF(x,0,cell(),head-2),Qt::AlignCenter,QString::number(j+1));
            if(j==start-1 && j<n) q.fillRect(QRectF(x+2,head-4,cell()-4,2),accent);
            for(int i=0;i<rows;i++) {
                double y=head+i*rowHeight();
                QRectF r(x+1,y+1,cell()-2,rowHeight()-2);
                bool highlight=i==row && j==col && hasFocus();
                q.setPen(highlight?QPen(accent,1.3):QPen(Qt::NoPen));
                q.setBrush(j>=n?QColor("#212429"):j%4?QColor("#333942"):QColor("#3c424c"));
                q.drawRoundedRect(r,3,3);
                int val=int(value(p[i]->id+j));
                if(j<n && (val!=0 || p[i]->minimum>=0)) {
                    double span=qMax(1.,double(p[i]->maximum));
                    auto color=accent;color.setAlpha(96);
                    double fraction=qMin(1.,std::abs(val)/span);
                    q.fillRect(r.adjusted(1,(1.-fraction)*(r.height()-1),-1,-1),color);
                }
                q.setPen(j>=n?QColor("#828891"):QColor("#f1f3f5"));
                q.drawText(r,Qt::AlignCenter,p[i]->minimum==-1 && val==-1?QString("·"):QString::number(val));
            }
        }
    }
};
}
