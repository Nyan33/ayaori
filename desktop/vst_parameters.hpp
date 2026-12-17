// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "capture_bar.hpp"
#include "window.hpp"
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFile>
#include <QGuiApplication>
#include <QLineEdit>
#include <QListWidget>
#include <QProcess>
#include <QPushButton>
#include <QTemporaryDir>
#include <QTimer>
#include <QSignalBlocker>
#include <QVBoxLayout>
#include <cmath>
#include <limits>
#include <map>

namespace ui {
namespace vst {
struct Choice {
    enum Mode { Cancelled, Write, Held, Touched } mode=Cancelled;
    uint32_t id{};
    double amount{};
    ControlInfo descriptor;
};
struct Field {
    uint32_t id;
    QString name;
    int steps;
    double initial;
    bool automate;
    QString display;
    double quantize(double v) const noexcept {
        return steps?std::round(v*steps)/steps:v;
    }
};

// The desktop never dlopens an untrusted editor. For a capture, launch
// the same verified worker as for a print. Disarming, another gesture,
// closing the dialog or switching target invalidates this exact job.
class Parameters final:public QDialog {
    QLineEdit* search;
    QListWidget* list;
    QDoubleSpinBox* value;
    QLabel* readout;
    CaptureBar* capture;
    std::map<uint32_t,Field> fields;
    const Song& song;
    const int track;
    const bool effect;
    const QString bundle,worker;
    std::string identity;
    QPointer<QProcess> current;
    bool choosing=false;
    const Field* selected(QListWidgetItem* item) const{
        if(!item || item->isHidden())return nullptr;
        auto at=fields.find(item->data(Qt::UserRole).toUInt());
        return at==fields.end()?nullptr:&at->second;
    }
    void complete(const Field& f,double amount,Choice::Mode mode){
        // Closing a spin box can emit editingFinished again while the
        // modal dialog unwinds. Keep the first accepted gesture immutable.
        if(result.mode!=Choice::Cancelled || !isVisible() ||
           !std::isfinite(amount) || amount<0 || amount>1)return;
        amount=f.quantize(amount);
        if(mode!=Choice::Write && !f.automate){capture->unsupported();return;}
        if(mode!=Choice::Held && std::abs(amount-f.quantize(f.initial))<1.e-8)return;
        ControlInfo info{f.name.toStdString(),"%",identity,0,100,100*amount,f.steps};
        if(mode!=Choice::Write && !info.valid()){capture->unsupported();return;}
        result={mode,f.id,amount,std::move(info)};
        accept();
    }
    void cancelWorker(){
        if(!current)return;
        auto* p=current.data();current.clear();
        p->disconnect(this);
        if(p->state()!=QProcess::NotRunning)p->kill();
        p->deleteLater();
    }
    void launch(){
        if(!capture->armed() || choosing)return;
        const auto platform=QGuiApplication::platformName();
        if(platform!="windows" && platform!="xcb"){
            capture->fallback();return;
        }
        auto dir=std::make_shared<QTemporaryDir>();
        const auto input=dir->filePath("snapshot.ayaori"),output=dir->filePath("gesture.tsv");
        try{
            if(!dir->isValid()){capture->fallback();return;}
            saveWorkerSnapshot(song,pathOf(input));
        }catch(...){capture->fallback();return;}
        auto* p=new QProcess(this);current=p;
        // Keep the private snapshot alive until the child has really
        // stopped, including cancellation while its editor is closing.
        connect(p,&QObject::destroyed,[dir]{});
        p->setWorkingDirectory(dir->path());
        p->setStandardOutputFile(QProcess::nullDevice());p->setStandardErrorFile(QProcess::nullDevice());
        const auto generation=capture->generation();
        auto failed=[this,p,generation]{
            if(current!=p || capture->generation()!=generation)return;
            cancelWorker();capture->fallback();
        };
        connect(p,&QProcess::errorOccurred,this,[failed](QProcess::ProcessError){failed();});
        connect(p,&QProcess::finished,this,[this,p,generation,output,failed](int code,QProcess::ExitStatus exit){
            if(current!=p || generation!=capture->generation() || !capture->armed())return;
            QFile data(output);
            if(code || exit!=QProcess::NormalExit || !data.open(QIODevice::ReadOnly) || data.size()>128){
                failed();return;
            }
            if(!data.size()){capture->cancel();return;}
            auto parts=data.readAll().trimmed().split('\t');
            if(parts.size()!=2){failed();return;}
            bool a=false,b=false;const auto id=parts[0].toUInt(&a);
            const auto v=parts[1].toDouble(&b);
            auto it=fields.find(id);
            if(!a || !b || !std::isfinite(v) || v<0 || v>1 || it==fields.end() ||
               !it->second.automate || std::abs(it->second.quantize(v)-it->second.quantize(it->second.initial))<=1.e-8){
                failed();return;
            }
            complete(it->second,v,Choice::Touched);
        });
        QTimer::singleShot(180000,p,failed);
        p->start(worker,{effect?"capture-fx":"capture",input,QString::number(track+1),bundle,output});
    }
    void searchFields(){
        const auto query=search->text();
        for(int n=0;n<list->count();++n){
            auto* item=list->item(n);
            const auto& f=fields.at(item->data(Qt::UserRole).toUInt());
            item->setHidden((choosing&&!f.automate) || !item->text().contains(query,Qt::CaseInsensitive));
        }
        if(list->currentItem() && list->currentItem()->isHidden())list->setCurrentItem(nullptr);
    }
    void populate(const QByteArray& response){
        for(const auto& line:response.split('\n')){
            const auto parts=line.split('\t');if(parts.size()!=7 || fields.size()>=8192)continue;
            bool parsed=false,valid=false,stepsOk=false;
            const auto id=parts[0].toUInt(&parsed);
            const auto steps=parts[1].toInt(&stepsOk);
            const auto amount=parts[2].toDouble(&valid);
            if(!parsed || id==UINT32_MAX || !valid || !stepsOk || !std::isfinite(amount) ||
               amount<0 || amount>1 || steps<0 || steps>65535 || parts[3].isEmpty() ||
               parts[3].size()>512 || (parts[4]!="0" && parts[4]!="1") || fields.contains(id))continue;
            const auto name=QString::fromUtf8(parts[3]);
            auto label=QString::fromUtf8(parts[6]);
            if(!parts[5].isEmpty())label+=" "+QString::fromUtf8(parts[5]);
            auto& field=fields.emplace(id,Field{id,name,steps,amount,parts[4]=="1",label.trimmed()}).first->second;
            auto* item=new QListWidgetItem(name,list);
            item->setData(Qt::UserRole,id);
            if(!field.automate)item->setToolTip("This parameter cannot be automated");
        }
    }
public:
    Choice result;
    explicit Parameters(Window& w,const Song& snapshot,int t,bool fx,QString path,QString executable,const QByteArray& response)
        :QDialog(&w),song(snapshot),track(t),effect(fx),bundle(std::move(path)),worker(std::move(executable)){
        setWindowTitle(effect?"VST3 effect parameters":"VST3 parameters");
        setObjectName("vstParameters");
        const auto& ref=effect?song.tracks[t].externalFx.source.binding:song.tracks[t].external.binding;
        identity=ref->classId+":"+ref->binarySha;
        auto* layout=new QVBoxLayout(this);
        capture=new CaptureBar(this,w.prefs.touch);layout->addWidget(capture);
        search=new QLineEdit(this);search->setPlaceholderText("Find parameter");layout->addWidget(search);
        list=new QListWidget(this);layout->addWidget(list,1);
        list->setUniformItemSizes(true);list->setContextMenuPolicy(Qt::CustomContextMenu);
        readout=new QLabel;readout->setTextFormat(Qt::PlainText);readout->setWordWrap(true);
        layout->addWidget(readout);
        value=new QDoubleSpinBox(this);value->setSuffix(" %");value->setRange(0,100);
        value->setDecimals(6);value->setEnabled(false);value->setKeyboardTracking(false);
        layout->addWidget(value);
        auto* buttons=new QDialogButtonBox(QDialogButtonBox::Ok|QDialogButtonBox::Cancel,this);
        layout->addWidget(buttons);
        populate(response);
        if(std::any_of(fields.begin(),fields.end(),[](auto& item){return item.second.automate;})){
            capture->picker([this]{
                choosing=!choosing;
                capture->chooseMode(choosing);
                search->clear();searchFields();search->setFocus();
            });
            capture->onArm=[this](bool on){
                cancelWorker();
                if(!on)return;
                choosing=false;searchFields();
                // Wait until the modal loop is running, and do not capture
                // an initial value change caused by entering the mode.
                const auto token=capture->generation();
                QTimer::singleShot(0,this,[this,token]{if(capture->generation()==token)launch();});
            };
        }else capture->seal();
        connect(search,&QLineEdit::textChanged,this,[this]{searchFields();});
        connect(list,&QListWidget::currentItemChanged,this,[this](QListWidgetItem* item){
            auto* f=selected(item);value->setEnabled(bool(f));readout->clear();
            if(f){
                const QSignalBlocker updating(value);
                value->setSingleStep(f->steps?100./f->steps:1);
                value->setValue(100*f->initial);
                readout->setText(f->display.left(100));
            }
        });
        connect(list,&QListWidget::itemClicked,this,[this](QListWidgetItem* item){
            if(auto* f=selected(item);choosing && f)complete(*f,f->initial,Choice::Held);
        });
        connect(list,&QListWidget::customContextMenuRequested,this,[this](QPoint p){
            auto* f=selected(list->itemAt(p));if(!f || !f->automate)return;
            auto* menu=new QMenu(this);menu->setAttribute(Qt::WA_DeleteOnClose);
            menu->addAction("Create automation clip",this,[this,f]{complete(*f,f->initial,Choice::Held);});
            menu->popup(list->viewport()->mapToGlobal(p));
        });
        // An arrow or wheel step is a complete gesture. Edited text is
        // committed on Return/focus loss (keyboard tracking is disabled).
        connect(value,&QDoubleSpinBox::valueChanged,this,[this](double v){
            if(auto* f=selected(list->currentItem());capture->armed() && f)
                complete(*f,v/100,Choice::Touched);
        });
        connect(buttons,&QDialogButtonBox::accepted,this,[this]{
            auto* f=selected(list->currentItem());if(!f)return;
            if(choosing)complete(*f,f->initial,Choice::Held);
            else if(capture->armed())complete(*f,value->value()/100,Choice::Touched);
            else if(std::abs(f->quantize(value->value()/100)-f->quantize(f->initial))<1.e-8)reject();
            else complete(*f,value->value()/100,Choice::Write);
        });
        connect(buttons,&QDialogButtonBox::rejected,this,&QDialog::reject);
        resize(390,std::min(w.height()-34,470));search->setFocus();
    }
    void armAfterShow(){QTimer::singleShot(0,this,[this]{capture->armNext();});}
    ~Parameters() override{
        capture->onArm={};
        cancelWorker();
    }
};
}
}
