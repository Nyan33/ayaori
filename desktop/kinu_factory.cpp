// SPDX-License-Identifier: GPL-3.0-only
#include "kinu_factory.hpp"
#include "aypreset.hpp"
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDirIterator>
#include <QFile>
#include <QFutureWatcher>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QSignalBlocker>
#include <QVBoxLayout>
#include <QtConcurrentRun>
#include <algorithm>
#include <utility>

namespace ui::native::kinu {
Index index(const QString& folder){
    Index out;
    const QFileInfo dir(folder);
    if(folder.isEmpty() || dir.absoluteFilePath().startsWith("//") || !dir.isDir() ||
       dir.isJunction() || dir.isSymbolicLink() || dir.canonicalFilePath()!=dir.absoluteFilePath())return out;
    QDirIterator entries(folder,{"*.aypreset"},QDir::Files|QDir::NoSymLinks);
    // Inspect only small validated metadata, with a bound on total work. The
    // package's entire shipped catalog is ~50 KiB; never index its media/*.bin.
    int seen=0;qint64 remaining=8*1024*1024;
    while(entries.hasNext() && ++seen<=1024){
        const QFileInfo file(entries.next());
        if(file.isJunction() || file.isSymbolicLink() || file.canonicalFilePath()!=file.absoluteFilePath() ||
           file.size()<=0 || file.size()>qint64(ayaori::preset::max_bytes) || file.size()>remaining)continue;
        QFile in(file.absoluteFilePath());if(!in.open(QIODevice::ReadOnly))continue;
        auto raw=in.read(file.size()+1);remaining-=raw.size();
        if(raw.size()!=file.size() || in.error()!=QFile::NoError)continue;
        try{
            const auto need=ayaori::preset::required_media({reinterpret_cast<const uint8_t*>(raw.constData()),
                                                           size_t(raw.size())},"org.ayaori.kinu");
            if(need.kind!="kinu")continue;
            const auto full=file.completeBaseName();const auto split=full.indexOf(" - ");
            auto category=split>0?full.left(split).trimmed():QStringLiteral("Classic");
            auto name=split>0?full.mid(split+3).trimmed():full;
            if(name.isEmpty())name=full;
            out.push_back({file.absoluteFilePath(),category,name,need.sha256});
        }catch(const std::invalid_argument&){/* Not a valid Kinu factory entry. */}
    }
    std::sort(out.begin(),out.end(),[](const auto& a,const auto& b){
        return a.path.compare(b.path,Qt::CaseInsensitive)<0;
    });
    return out;
}
QString patchName(const Index& index,const std::string& bank){
    if(bank.empty())return {};
    const Entry* hit=nullptr;
    for(const auto& item:index)if(item.bank==bank){
        // A bank shared by distinct presets is not a unique preset identity.
        if(hit)return {};
        hit=&item;
    }
    return hit?hit->name:QString{};
}

QString browse(QWidget* parent,const Index& entries,const std::string& currentBank,Render render,
               std::function<bool(ayaori::SamplePtr)> play,std::function<void()> stopAudio){
    QDialog dlg(parent);
    dlg.setWindowTitle("Kinu · Factory presets");dlg.setObjectName("kinuFactoryBrowser");
    dlg.resize(520,440);
    auto* layout=new QVBoxLayout(&dlg);auto* filters=new QHBoxLayout;layout->addLayout(filters);
    auto* category=new QComboBox;category->setObjectName("factoryCategory");
    category->setAccessibleName("Category");category->addItem("All categories",QString{});
    QStringList categories;for(const auto& item:entries)if(!categories.contains(item.category))categories<<item.category;
    categories.sort(Qt::CaseInsensitive);
    for(const auto& c:categories)category->addItem(c,c);
    auto* search=new QLineEdit;search->setObjectName("factorySearch");search->setAccessibleName("Search presets");
    search->setPlaceholderText("Search sounds or categories…");search->setClearButtonEnabled(true);
    filters->addWidget(category);filters->addWidget(search,1);
    auto* list=new QListWidget;list->setObjectName("factorySounds");list->setAccessibleName("Factory sounds");
    list->setTextElideMode(Qt::ElideNone);list->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    layout->addWidget(list,1);
    auto* status=new QLabel;status->setObjectName("factoryStatus");status->setTextFormat(Qt::PlainText);
    layout->addWidget(status);
    auto* foot=new QHBoxLayout;layout->addLayout(foot);
    auto* prev=new QPushButton("Previous");auto* next=new QPushButton("Next");auto* hear=new QPushButton("Audition");
    prev->setObjectName("factoryPrevious");next->setObjectName("factoryNext");hear->setObjectName("factoryAudition");
    hear->setToolTip("Play a short note without changing the track");
    for(auto* b:{prev,next,hear}){b->setAutoDefault(false);foot->addWidget(b);}
    auto* buttons=new QDialogButtonBox(QDialogButtonBox::Ok|QDialogButtonBox::Cancel);
    auto* load=buttons->button(QDialogButtonBox::Ok);load->setText("Load");foot->addStretch();foot->addWidget(buttons);
    const auto selected=[&]()->const Entry*{
        auto* row=list->currentItem();return row?&entries.at(row->data(Qt::UserRole).toInt()):nullptr;
    };
    struct Preview {ayaori::SamplePtr sample;QString error;};
    QFutureWatcher<Preview> watcher;Stop cancel;QString active;bool busy=false;
    const auto silence=[&]{
        if(cancel)cancel->store(true,std::memory_order_relaxed);
        stopAudio();
    };
    auto changed=[&]{
        silence();const bool valid=bool(selected());load->setEnabled(valid);hear->setEnabled(valid && !busy);
        prev->setEnabled(list->currentRow()>0);next->setEnabled(valid && list->currentRow()+1<list->count());
        status->setText(list->count()?QString("%1 of %2 sounds").arg(list->count()).arg(entries.size()):"No matching sounds");
    };
    auto refill=[&]{
        const auto last=selected()?selected()->path:QString{};
        QSignalBlocker block(list);list->clear();int own=-1,previous=-1;
        const auto filter=category->currentData().toString();const auto query=search->text().simplified();
        for(int i=0;i<entries.size();++i){
            const auto& item=entries[i];if(!filter.isEmpty() && item.category!=filter)continue;
            if(!(item.category+" "+item.name).contains(query,Qt::CaseInsensitive))continue;
            auto* row=new QListWidgetItem(filter.isEmpty()?item.name+"  ·  "+item.category:item.name,list);
            row->setToolTip(item.name+" · "+item.category);row->setData(Qt::UserRole,i);
            if(item.bank==currentBank && own<0)own=list->count()-1;
            if(item.path==last)previous=list->count()-1;
        }
        if(list->count())list->setCurrentRow(previous>=0?previous:own>=0?own:0);
        changed();
    };
    QObject connections; // Disconnect callbacks before their captured locals are destroyed.
    QObject::connect(search,&QLineEdit::textChanged,&connections,refill);
    QObject::connect(category,&QComboBox::currentIndexChanged,&connections,refill);
    QObject::connect(list,&QListWidget::currentRowChanged,&connections,changed);
    QObject::connect(prev,&QPushButton::clicked,&connections,[&]{list->setCurrentRow(list->currentRow()-1);});
    QObject::connect(next,&QPushButton::clicked,&connections,[&]{list->setCurrentRow(list->currentRow()+1);});
    QObject::connect(list,&QListWidget::itemDoubleClicked,&connections,[&](QListWidgetItem*){if(selected())dlg.accept();});
    QObject::connect(buttons,&QDialogButtonBox::accepted,&dlg,&QDialog::accept);
    QObject::connect(buttons,&QDialogButtonBox::rejected,&dlg,&QDialog::reject);
    QObject::connect(hear,&QPushButton::clicked,&connections,[&]{
        if(busy || !selected())return;
        silence();active=selected()->path;cancel=std::make_shared<std::atomic_bool>(false);
        busy=true;hear->setEnabled(false);status->setText("Preparing audition…");
        watcher.setFuture(QtConcurrent::run([render,file=active,token=cancel]()->Preview{
            try{return {render(file,token),{}};}
            catch(const std::exception& e){return {{},QString::fromUtf8(e.what())};}
        }));
    });
    QObject::connect(&watcher,&QFutureWatcher<Preview>::finished,&connections,[&]{
        busy=false;hear->setEnabled(bool(selected()));
        if(cancel->load() || !selected() || selected()->path!=active)return;
        const auto result=watcher.result();
        status->setText(!result.error.isEmpty()?result.error:play(result.sample)?"Auditioning · "+selected()->name:
                        "Audio output unavailable");
    });
    refill();search->setFocus();
    const auto accepted=dlg.exec()==QDialog::Accepted;
    silence();
    return accepted && selected()?selected()->path:QString{};
}
}
