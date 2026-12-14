// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <QComboBox>

namespace ui {
// Keep QComboBox's popup, keyboard navigation, activation and accessibility.
// Only the non-editable Studio selector and its list are painted here.
class Selector : public QComboBox {
public:
    explicit Selector(QWidget* parent=nullptr);
    void showPopup() override;
    void hidePopup() override;
    QSize sizeHint() const override;
protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
private:
    bool pressed=false;
};
}
