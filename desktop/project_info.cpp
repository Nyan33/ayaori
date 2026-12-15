// SPDX-License-Identifier: GPL-3.0-only
#include "window.hpp"
#include "studio_switch.hpp"
#include "sheet_controls.hpp"
#include <QBuffer>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDragEnterEvent>
#include <QFileDialog>
#include <QFormLayout>
#include <QImageReader>
#include <QLineEdit>
#include <QMimeData>
#include <QPlainTextEdit>
#include <QScreen>
#include <QScrollArea>
#include <QSignalBlocker>

namespace ui {
namespace {
QString localCover(const QMimeData* data){
    const auto files=data->urls();
    return files.size()==1 && files.front().isLocalFile()?files.front().toLocalFile():QString{};
}
struct InfoSheet final:QDialog {
    using QDialog::QDialog;
    std::function<void(QString)> import;
    void dragEnterEvent(QDragEnterEvent* e) override{
        if(!localCover(e->mimeData()).isEmpty())e->acceptProposedAction();
    }
    void dropEvent(QDropEvent* e) override{
        auto file=localCover(e->mimeData());
        if(!file.isEmpty()){import(file);e->acceptProposedAction();}
    }
};
QPixmap thumbnail(const CoverArt& art,int edge){
    if(!art)return {};
    const auto bytes=art.png();
    QPixmap pix;
    if(!pix.loadFromData(reinterpret_cast<const uchar*>(bytes.data()),uint(bytes.size()),"PNG"))return {};
    return pix.scaled(edge,edge,Qt::KeepAspectRatio,Qt::SmoothTransformation);
}
CoverArt readCover(const QString& path,bool jpeg){
    QFile file(path);
    if(!QFileInfo(file).isFile() || !file.open(QFile::ReadOnly) || file.size()>32*1024*1024)
        throw std::runtime_error("Choose a readable image up to 32 MiB.");
    QImageReader reader(&file);
    reader.setDecideFormatFromContent(true);
    reader.setAutoTransform(true);
    const auto format=reader.format().toLower();
    if(format!="png" && !(jpeg && (format=="jpeg" || format=="jpg")))
        throw std::runtime_error(jpeg?"Choose a PNG or JPEG image.":"This build can open PNG covers only.");
    const auto size=reader.size();
    if(size.isEmpty() || size.width()>8192 || size.height()>8192 || qint64(size.width())*size.height()>16777216)
        throw std::runtime_error("Use a cover up to 16 megapixels and 8,192 pixels per side.");
    if(std::max(size.width(),size.height())>CoverArt::MaxSide)
        reader.setScaledSize(size.scaled(CoverArt::MaxSide,CoverArt::MaxSide,Qt::KeepAspectRatio));
    auto image=reader.read();
    if(image.isNull())throw std::runtime_error("Cannot decode this image. Your previous cover is unchanged.");
    // Draw into a fresh buffer. Do not copy EXIF, comments, paths or profiles.
    image.setDevicePixelRatio(1);
    QImage clean(image.size(),image.hasAlphaChannel()?QImage::Format_RGBA8888:QImage::Format_RGB888);
    clean.fill(Qt::transparent);
    {QPainter painter(&clean);painter.setCompositionMode(QPainter::CompositionMode_Source);painter.drawImage(0,0,image);}
    QBuffer png;
    if(!png.open(QIODevice::WriteOnly) || !clean.save(&png,"PNG") || png.size()>qint64(CoverArt::MaxBytes))
        throw std::runtime_error("Cover exceeds the 6 MiB PNG budget. Choose a smaller image.");
    return CoverArt(png.data().toStdString());
}
void appendLine(QBoxLayout* box,QString text,QColor color=ink,int size=13,bool bold=false){
    if(text.isEmpty())return;
    auto* line=label(box,{},color,size,bold);
    line->setTextFormat(Qt::PlainText);line->setWordWrap(true);line->setText(text);
    line->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
}
}
void Window::showInfoCard(){
    for(auto* old:findChildren<QDialog*>("projectCard"))old->close();
    const auto& p=song.info;
    if(file.isEmpty() || !p.showCard())return;
    auto* card=new QDialog(this,Qt::Tool|Qt::WindowCloseButtonHint);
    card->setObjectName("projectCard");card->setWindowTitle("Project Info");
    card->setAttribute(Qt::WA_ShowWithoutActivating);card->setAttribute(Qt::WA_DeleteOnClose);
    auto* body=column(card,16,10);
    auto* sheet=new QScrollArea;sheet->setWidgetResizable(true);sheet->setFrameShape(QFrame::NoFrame);
    sheet->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);body->addWidget(sheet,1);
    auto* panel=new QWidget;sheet->setWidget(panel);
    auto* stack=column(panel,0,12);stack->setAlignment(Qt::AlignTop);
    auto* heading=new QWidget;stack->addWidget(heading);
    auto* head=row(heading,0,14);
    if(p.cover){
        auto* art=label(head,{});art->setAlignment(Qt::AlignCenter);art->setFixedSize(104,104);
        art->setPixmap(thumbnail(p.cover,104));
    }
    auto* credits=new QVBoxLayout;head->addLayout(credits,1);credits->setSpacing(6);
    credits->setAlignment(Qt::AlignVCenter);
    appendLine(credits,QString::fromStdString(p.title),ink,19,true);
    appendLine(credits,QString::fromStdString(p.artist),amber,14,true);
    QStringList details;
    for(auto member:{&ProjectInfo::album,&ProjectInfo::albumArtist,&ProjectInfo::date,&ProjectInfo::genre})
        if(!(p.*member).empty())details<<QString::fromStdString(p.*member);
    auto count=[&](QString label,int n,int total){
        if(n)details<<label+QString::number(n)+(total?"/"+QString::number(total):QString{});
    };
    count("Track ",p.track,p.tracks);count("Disc ",p.disc,p.discs);
    appendLine(credits,details.join("  ·  "),dim);
    if(!p.notes.empty()){
        auto* line=new QFrame;line->setFrameShape(QFrame::HLine);line->setFixedHeight(1);
        line->setStyleSheet("background:"+grid.name()+";");stack->addWidget(line);
        appendLine(stack,QString::fromStdString(p.notes));
    }
    auto* buttons=new QDialogButtonBox;body->addWidget(buttons);
    sheetKey(buttons,"Close",QDialogButtonBox::RejectRole);
    auto* change=sheetKey(buttons,"Edit…",QDialogButtonBox::ActionRole);
    connect(change,&QPushButton::clicked,card,[this,card]{card->close();projectInfo();});
    connect(buttons,&QDialogButtonBox::rejected,card,&QDialog::close);
    const int width=std::min(460,screen()->availableSize().width()-28);
    int h=std::clamp(std::max(stack->heightForWidth(width-52),stack->sizeHint().height())+90,168,446);
    card->resize(QSize(width,h).boundedTo(screen()->availableSize()-QSize(28,66)));
    card->show();
}
void Window::projectInfo(){
    for(auto* old:findChildren<QDialog*>("projectCard"))old->close();
    InfoSheet sheet(this);sheet.setObjectName("projectInfoDialog");sheet.setWindowTitle("Project Info");
    sheet.setAcceptDrops(true);
    auto& p=song.info;
    auto draft=p;
    auto* root=column(&sheet,16,9);
    auto* area=new QScrollArea;area->setFrameShape(QFrame::NoFrame);
    area->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);area->setWidgetResizable(true);root->addWidget(area,1);
    auto* body=new QWidget;area->setWidget(body);
    auto* content=column(body,4,10);
    content->setAlignment(Qt::AlignTop);
    auto* coverPanel=new QWidget;content->addWidget(coverPanel);
    auto* coverRow=row(coverPanel,0,14);
    auto* art=label(coverRow,{},dim);art->setObjectName("coverThumbnail");art->setFixedSize(104,104);
    art->setAlignment(Qt::AlignCenter);
    art->setStyleSheet(QStringLiteral("background:%1;color:%2;border:1px solid %3;border-radius:4px;")
        .arg(floorInk.name(),dim.name(),grid.name()));
    auto* tools=new QVBoxLayout;coverRow->addLayout(tools,1);
    auto* choose=new SheetKey("Choose cover…");choose->setObjectName("chooseCover");
    auto* remove=new SheetKey("Remove cover");remove->setObjectName("removeCover");
    const bool jpeg=QImageReader::supportedImageFormats().contains("jpeg");
    label(tools,jpeg?"COVER   /   PNG · JPEG":"COVER   /   PNG",dim,11,true,true);
    tools->addWidget(choose);tools->addWidget(remove);
    coverPanel->setFixedHeight(110);
    auto* form=new QFormLayout;content->addLayout(form);
    form->setHorizontalSpacing(12);form->setVerticalSpacing(7);
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    form->setRowWrapPolicy(QFormLayout::WrapLongRows);
    std::array<QLineEdit*,ProjectInfo::fields.size()> tags{};
    constexpr std::array names{"Title","Artist","Album","AlbumArtist","Genre","Date"};
    constexpr std::array captions{"Title","Artist(s)","Album","Album artist","Genre","Date / year"};
    for(size_t i=0;i<tags.size();++i){
        auto* line=new QLineEdit(QString::fromStdString(p.*ProjectInfo::fields[i]));tags[i]=line;
        line->setObjectName("info"+QString(names[i]));line->setAccessibleName(captions[i]);
        line->setClearButtonEnabled(true);line->setMaxLength(int(ProjectInfo::MaxField));
        form->addRow(captions[i],line);
    }
    auto pair=[&](QString title,int ProjectInfo::*number,int ProjectInfo::*total){
        auto* group=new QWidget;auto* line=row(group,0,8);
        for(auto f:{number,total}){
            const auto name=f==number?title:title+" total";
            if(f==total)label(line,"of",dim);
            auto* box=new SheetNumber;box->setRange(0,9999);box->setSpecialValueText("—");box->setValue(p.*f);
            box->setObjectName("info"+title+(f==total?"Total":""));box->setAccessibleName(name);
            connect(box,&QSpinBox::valueChanged,&sheet,[&,f](int n){draft.*f=n;});
            line->addWidget(box,1);
        }
        form->addRow(title,group);
    };
    pair("Track",&ProjectInfo::track,&ProjectInfo::tracks);pair("Disc",&ProjectInfo::disc,&ProjectInfo::discs);
    label(content,"PROJECT NOTES   /   NOT EXPORTED",dim,11,true,true)->setFixedHeight(18);
    auto* notes=new QPlainTextEdit(QString::fromStdString(p.notes));notes->setTabChangesFocus(true);
    notes->setFixedHeight(82);notes->setObjectName("infoNotes");notes->setAccessibleName("Private project notes");
    notes->setStyleSheet(QStringLiteral("QPlainTextEdit{padding:4px;color:%1;background:%2;border:1px solid %3;border-radius:3px;}"
                                        "QPlainTextEdit:focus{border-color:%4;}")
        .arg(ink.name(),bed.name(),seam.name(),amber.name()));
    content->addWidget(notes);content->addStretch(1);
    auto* error=label(root,{},red);error->setObjectName("infoError");error->setWordWrap(true);error->hide();
    auto* bottom=new QHBoxLayout;root->addLayout(bottom);
    auto* show=new StudioSwitch("showInfo","Show on open");bottom->addWidget(show);
    auto* buttons=new QDialogButtonBox;
    sheetKey(buttons,"Save",QDialogButtonBox::AcceptRole)->setObjectName("saveInfo");
    sheetKey(buttons,"Cancel",QDialogButtonBox::RejectRole)->setObjectName("discardInfo");
    bottom->addStretch();bottom->addWidget(buttons);
    auto update=[&]{
        for(size_t i=0;i<tags.size();++i)draft.*ProjectInfo::fields[i]=tags[i]->text().trimmed().toStdString();
        draft.notes=notes->toPlainText().toStdString();
        if(QString::fromStdString(draft.notes).trimmed().isEmpty())draft.notes.clear();
        show->setChecked(draft.card==ProjectInfo::Card::Always || draft.showCard());
        error->hide();
    };
    auto cover=[&]{
        if(draft.cover)art->setPixmap(thumbnail(draft.cover,98));else art->setText("Drop art");
        remove->setEnabled(bool(draft.cover));update();
    };
    auto complain=[&](QString why){error->setText(why);error->show();};
    connect(show,&QCheckBox::clicked,&sheet,[&](bool on){draft.card=on?ProjectInfo::Card::Always:ProjectInfo::Card::Never;});
    for(auto* line:tags)connect(line,&QLineEdit::textChanged,&sheet,update);
    for(auto* box:body->findChildren<QSpinBox*>())connect(box,&QSpinBox::valueChanged,&sheet,update);
    connect(notes,&QPlainTextEdit::textChanged,&sheet,update);
    sheet.import=[&](QString file){
        try{draft.cover=readCover(file,jpeg);cover();}
        catch(const std::exception& e){complain(QString::fromUtf8(e.what()));}
    };
    connect(choose,&QPushButton::clicked,&sheet,[&]{
        auto path=QFileDialog::getOpenFileName(&sheet,"Cover image",{},jpeg?"Cover (*.png *.jpg *.jpeg)":"Cover (*.png)");
        if(!path.isEmpty())sheet.import(path);
    });
    connect(remove,&QPushButton::clicked,&sheet,[&]{draft.cover={};cover();});
    connect(buttons,&QDialogButtonBox::rejected,&sheet,&QDialog::reject);
    connect(buttons,&QDialogButtonBox::accepted,&sheet,[&]{
        update();
        if((draft.tracks && (!draft.track || draft.track>draft.tracks)) ||
           (draft.discs && (!draft.disc || draft.disc>draft.discs))){
            complain("Set the track or disc number first. It cannot exceed its total.");return;
        }
        if(!draft.valid()){complain("Use single-line tags up to 1 KiB each and notes up to 32 KiB.");return;}
        sheet.accept();
    });
    cover();
    sheet.resize(QSize(488,655).boundedTo(screen()->availableSize()-QSize(28,66)));
    tags[0]->setFocus();
    if(sheet.exec()==QDialog::Accepted && p!=draft)edit([&]{song.info=std::move(draft);});
}
}
