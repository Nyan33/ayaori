// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "plugin_data.hpp"
#include <QCoreApplication>
#include <QCheckBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QLabel>
#include <QFontMetrics>
#include <QLineEdit>
#include <QPushButton>
#include <QVBoxLayout>
#include <functional>

namespace ayaori::portable {
inline fs::path filePath(const QString& path) {
#ifdef _WIN32
    return path.toStdWString();
#else
    return path.toStdString();
#endif
}
inline QString display(const fs::path& path) {
#ifdef _WIN32
    return QDir::toNativeSeparators(QString::fromStdWString(path.native()));
#else
    return QString::fromStdString(path.native());
#endif
}
// Opening a legacy file elsewhere must not redirect future saves to it.
inline QString initialFolder(const Location& location) {
    return display(location.present() ? location.directory() : location.parent());
}

// Save New intentionally has no "replace" or unchecked path field. The
// persistent application preferences, current project and media are unrelated.
inline QString saveDialog(QWidget* owner, Location& location, const QString& title,
                          const QString& extension, std::span<const unsigned char> data,
                          std::function<void(const Location&)> copyBank = {}) {
    QDialog d(owner);
    d.setObjectName("portableSave");
    d.setWindowTitle(title);
    d.setMinimumWidth(460);
    auto* layout = new QVBoxLayout(&d);
    auto* caption = new QLabel("&Name");
    auto* name = new QLineEdit;
    name->setObjectName("presetName");
    name->setMaxLength(100);
    name->setPlaceholderText("New preset");
    caption->setBuddy(name);
    layout->addWidget(caption);
    layout->addWidget(name);
    auto* where = new QLabel;
    where->setTextFormat(Qt::PlainText);
    where->setWordWrap(true);
    where->setObjectName("presetLocation");
    where->setTextInteractionFlags(Qt::TextSelectableByMouse);
    where->setAccessibleName("Full preset destination");
    layout->addWidget(where);
    auto* choose = new QPushButton("Choose another data &folder…");
    choose->setToolTip("Use a different local folder for this editor session only.");
    choose->setObjectName("chooseDataFolder");
    layout->addWidget(choose, 0, Qt::AlignLeft);
    QCheckBox* withMedia=nullptr;
    if(copyBank){
        withMedia=new QCheckBox("Save with audio · copy the playback bank beside Presets");
        withMedia->setObjectName("presetWithMedia");
        withMedia->setToolTip("Off: save settings and the bank fingerprint only. No raw project files are copied.");
        layout->addWidget(withMedia);
    }
    auto* notice = new QLabel;
    notice->setTextFormat(Qt::PlainText);
    notice->setWordWrap(true);
    notice->setObjectName("saveStatus");
    layout->addWidget(notice);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel);
    buttons->button(QDialogButtonBox::Save)->setText("Save new");
    layout->addWidget(buttons);
    auto dest = location;
    QString result;
    auto update = [&] {
        const auto folder = display(dest.directory());
        where->setText("Save in\n" + where->fontMetrics().elidedText(folder, Qt::ElideMiddle, 422));
        where->setToolTip(folder.toHtmlEscaped());
        where->setAccessibleDescription(folder);
        where->setMinimumHeight(where->fontMetrics().lineSpacing()*2+6);
        try {
            dest.checkBase();
            notice->setText("Creates a new ." + extension + " file. Existing presets are never overwritten.");
            buttons->button(QDialogButtonBox::Save)->setEnabled(true);
        } catch (const std::exception& e) {
            notice->setText(QString::fromUtf8(e.what()));
            d.adjustSize();
            buttons->button(QDialogButtonBox::Save)->setEnabled(false);
        }
    };
    QObject::connect(choose, &QPushButton::clicked, &d, [&] {
        const auto start = buttons->button(QDialogButtonBox::Save)->isEnabled()
            ? display(dest.parent()) : QCoreApplication::applicationDirPath();
        const auto dir = QFileDialog::getExistingDirectory(&d, "Choose local data folder", start,
            QFileDialog::ShowDirsOnly | QFileDialog::DontResolveSymlinks | QFileDialog::DontUseNativeDialog);
        if (!dir.isEmpty()) { dest = location.at(filePath(dir)); update(); }
    });
    QObject::connect(buttons, &QDialogButtonBox::rejected, &d, &QDialog::reject);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &d, [&] {
        try {
            auto leaf = name->text();
            if (leaf.endsWith("." + extension, Qt::CaseInsensitive)) leaf.chop(extension.size()+1);
            if (!detail::safeName(leaf.toStdString())) throw std::runtime_error(detail::badName);
            const auto name=filePath(leaf + "." + extension);
            if(withMedia && withMedia->isChecked()){
                detail::require(!fs::exists(dest.file(Kind::Presets,name)),detail::blocked);
                copyBank(dest);
            }
            auto final = dest.saveNew(Kind::Presets, name, data);
            result = display(final);
            location = dest;
            d.accept();
        } catch (const std::exception& e) {
            notice->setText(QString::fromUtf8(e.what()));
            name->selectAll(); name->setFocus();
        }
    });
    update();
    name->setFocus();
    buttons->button(QDialogButtonBox::Save)->setDefault(true);
    d.exec();
    return result;
}
} // namespace ayaori::portable
