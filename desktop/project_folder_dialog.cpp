// SPDX-License-Identifier: GPL-3.0-only
#include "project_folders.hpp"
#include "sheet_controls.hpp"
#include "window.hpp"
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QLineEdit>
#include <QRegularExpression>
#include <QScreen>
#include <QStandardPaths>

namespace ui::project {
QString destinationError(const QString& parent,const QString& name){
    static const QRegularExpression reserved(
        R"(^(?:con|prn|aux|nul|com[1-9¹²³]|lpt[1-9¹²³]|conin\$|conout\$)(?:\.|$))",
        QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression forbidden(R"([<>:"/\\|?*\x00-\x1f\x7f])");
    if(name.isEmpty() || name.trimmed()!=name || name.startsWith('.') || name.endsWith('.') ||
       name.endsWith(".ayaori",Qt::CaseInsensitive) || name.toUtf8().size()>180 ||
       reserved.match(name).hasMatch() || forbidden.match(name).hasMatch())
        return "Use a project name without an extension, reserved characters or trailing spaces.";
    if(parent.isEmpty() || !QDir::isAbsolutePath(parent) || parent.startsWith("//") ||
       parent.startsWith("\\\\") || parent.contains(QChar(0)) ||
       !storage::checkedRoot(pathOf(parent)))
        return "Choose an existing local folder without links.";
    if(!QFileInfo(parent).fileName().compare(name,Qt::CaseInsensitive))
        return "Choose the parent folder, not the project folder itself.";
    QFileInfo target(QDir(parent).filePath(name));
    if(target.exists() || target.isSymbolicLink() || target.isJunction())
        return "That folder already exists. Use a new name or choose another location.";
    return {};
}
bool chooseFolder(Window& w){
    const auto& current=w.song.storage;
    QString initial=w.prefs.projectParent;
    if(!w.file.isEmpty()){
        auto dir=QFileInfo(w.file).dir();
        if(current.folder)dir.cdUp();
        initial=dir.absolutePath();
    }
    if(!QFileInfo(initial).isDir())initial=QStandardPaths::writableLocation(QStandardPaths::MusicLocation);
    if(!QFileInfo(initial).isDir())initial=QDir::homePath();
    QDialog d(&w);
    d.setObjectName("projectFolder");d.setWindowTitle("Save project as");
    auto* box=column(&d,18,8);
    label(box,"Save project",ink,18,true);
    auto* suggested=new QLineEdit;
    suggested->setObjectName("projectName");suggested->setAccessibleName("Project name");
    suggested->setPlaceholderText("Project name");suggested->setMaxLength(180);
    const auto name=w.file.isEmpty()?QString::fromStdString(w.song.info.title):
        QFileInfo(w.file).completeBaseName()+" copy";
    if(!name.isEmpty())suggested->setText(name);
    label(box,"PROJECT NAME",dim,11,true,true);box->addWidget(suggested);
    label(box,"SAVE IN",dim,11,true,true);
    auto* location=new QHBoxLayout;location->setSpacing(6);box->addLayout(location);
    auto* parent=new QLineEdit(QDir::toNativeSeparators(initial));
    parent->setObjectName("projectParent");parent->setAccessibleName("Parent folder");
    auto* browse=new SheetKey("Browse…");browse->setObjectName("browseProjectParent");
    auto* preview=label(box,{},dim,12);
    preview->setObjectName("projectDestination");preview->setTextFormat(Qt::PlainText);
    preview->setMinimumWidth(16);preview->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
    location->addWidget(parent,1);location->addWidget(browse);
    label(box,"PROJECT FILES",dim,11,true,true);
    Options options(box,current);
    auto* hint=label(box,{},dim,12);
    hint->setWordWrap(true);
    auto* err=label(box,{},red,12);err->setObjectName("folderError");
    err->setWordWrap(true);err->setTextFormat(Qt::PlainText);err->hide();
    auto* actions=new QDialogButtonBox;
    auto* create=sheetKey(actions,"Create project",QDialogButtonBox::AcceptRole);
    create->setObjectName("saveProjectFolder");create->setMinimumWidth(136);
    auto* cancel=sheetKey(actions,"Cancel",QDialogButtonBox::RejectRole);cancel->setMinimumWidth(90);
    box->addStretch(1);box->addWidget(actions);
    for(auto* field:{suggested,parent})field->setMinimumHeight(w.prefs.touch?44:32);
    if(w.prefs.touch)for(auto* key:{browse,create,cancel})key->setMinimumHeight(44);
    auto root=[&]{return QDir::fromNativeSeparators(parent->text());};
    auto update=[&]{
        err->hide();
        const auto n=suggested->text();
        const auto path=n.isEmpty()?QString("A new folder will be created here."):
            QDir::toNativeSeparators(n+"/"+n+".ayaori");
        preview->setText(preview->fontMetrics().elidedText(path,Qt::ElideMiddle,std::max(320,d.width()-40)));
        preview->setToolTip(path.toHtmlEscaped());
        create->setEnabled(!n.trimmed().isEmpty() && !root().isEmpty());
        hint->setText(options.collect->isChecked()?
            "Keep WAV and SF2 files with this project. Kinu patches and NoRef banks are always included.":
            "Keep new WAV and SF2 files at their original locations. Moving them will require relinking.");
    };
    QObject::connect(browse,&QPushButton::clicked,&d,[&]{
        auto path=QFileDialog::getExistingDirectory(&d,"Choose parent folder",root(),
            QFileDialog::ShowDirsOnly|QFileDialog::DontResolveSymlinks|
            (w.testing?QFileDialog::DontUseNativeDialog:QFileDialog::Options{}));
        if(!path.isEmpty())parent->setText(QDir::toNativeSeparators(path));
    });
    QObject::connect(actions,&QDialogButtonBox::rejected,&d,&QDialog::reject);
    QObject::connect(actions,&QDialogButtonBox::accepted,&d,[&]{
        auto message=destinationError(root(),suggested->text());
        if(!message.isEmpty()){err->setText(message);err->show();return;}
        if(w.saveProjectFolder(root(),suggested->text(),options.backup->isChecked(),options.collect->isChecked()))
            d.accept();
        else {err->setText(w.status->text());err->show();}
    });
    for(auto* field:{suggested,parent})QObject::connect(field,&QLineEdit::textChanged,&d,update);
    QObject::connect(options.collect,&QCheckBox::toggled,&d,update);
    d.resize(QSize(462,w.prefs.touch?476:436).boundedTo(w.screen()->availableSize()-QSize(30,58)));
    update();suggested->selectAll();suggested->setFocus();
    return d.exec()==QDialog::Accepted;
}
}
