// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include "dsp/neptunia.hpp"
#include <QWidget>
#include <functional>
#include <memory>

namespace neptunia {

// All methods, including telemetry delivery, belong to the GUI thread.
// Host setters never issue edit callbacks. A drag emits begin, zero or
// more previews, then end or cancel. Cancellation restores the draft.
class Editor final : public QWidget {
public:
    explicit Editor(QWidget* parent = nullptr);
    ~Editor() override;

    void setParameters(const Parameters&);
    Parameters parameters() const;
    void setPort(int port);                      // Internal MIDI port 1..256.
    int port() const;
    void setTarget(int midi);                    // Independent of transpose. -1 = no MIDI note.
    void setTelemetry(const Telemetry& snapshot);// Copy supplied by audio owner.

    std::function<void(const Parameters&, int)> onEdited;
    std::function<void()> onBeginEdit, onEndEdit, onCancelEdit;

protected:
    void resizeEvent(QResizeEvent*) override;
    void paintEvent(QPaintEvent*) override;
    bool eventFilter(QObject*, QEvent*) override;

private:
    struct Panel;
    std::unique_ptr<Panel> panel;
};

} // namespace neptunia
