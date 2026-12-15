// SPDX-License-Identifier: GPL-3.0-only
#include "window.hpp"
#include <QKeyEvent>
#include <algorithm>

namespace ui {
namespace {
const QString typingLayout=QStringLiteral("AWSEDFTGYHUJKZX");
const QString cyrillic=QStringLiteral("ФЦЫУВАЕПНРГОЛЯЧ");

int keyIndex(const QKeyEvent* e) {
    const auto code=e->key();
    const auto ch=(code>0 && code<=0xffff)?QChar(ushort(code)).toUpper():(e->text().isEmpty()?QChar():e->text().front().toUpper());
    const auto found=typingLayout.indexOf(ch);
    return int(found<0?cyrillic.indexOf(ch):found);
}
}

void Window::keyHint() {
    if(!roll->armed())return;
    if(roll->keys.state==LiveMonitor::State::Starting) {
        status->setText("Starting live VST3…");
        return;
    }
    const auto& t=song.tracks[track];
    if(t.mute || !t.gain || !song.master) {
        status->setText("Live VST3 • Track or master is muted.");
        return;
    }
    const int first=roll->keys.base,last=std::min(first+12,HighestKey);
    const auto layout=last-first==12?"A W S E D F T G Y H U J K":"A W S E D F T G Y H U J";
    status->setText(QString("Live VST3   %1–%2     •     %3     •     Z / X   Octave     •     Esc   Stop     •     Dry monitor")
                    .arg(pitchLabel(first,prefs.noteLabels),pitchLabel(last,prefs.noteLabels),layout));
}

void Window::toggleKeys() {
    if(roll->armed()){stopKeys();return;}
    const auto& binding=song.tracks[track].external.binding;
    const auto& bundle=vstSlots[track].selectedBundle;
    if(!binding || bundle.isEmpty()){
        status->setText("Attach or relink a local VST3 instrument first.");
        syncKeys();
        return;
    }
    if(rollBox->isHidden())changeView(View::Piano);
    if(!sound.openOutput()) {
        status->setText("No compatible 48 kHz stereo output for live monitoring.");
        syncKeys();
        return;
    }
    if(!sound.liveKeys.start(vstWorkerPath(),bundle,track,binding,sound.requestedBuffer())) {
        status->setText("Check that the VST3 worker and linked instrument are installed.");
        syncKeys();
        return;
    }
    auto& k=roll->keys;
    k.track=track;
    k.binding=binding;
    k.bundle=bundle;
    roll->showKeyRange();
    roll->setFocus();
    syncKeys();
}

void Window::stopKeys() {
    sound.liveKeys.stop();
    roll->releaseKeys();
    roll->keys.track=-1;
    roll->keys.binding.reset();
    roll->keys.bundle.clear();
    roll->keys.state=LiveMonitor::State::Off;
    keyButton->setChecked(false);
    keyAction->setChecked(false);
    status->setText("Live VST3 off");
}

void Window::syncKeys() {
    const auto& binding=song.tracks[track].external.binding;
    const auto& bundle=vstSlots[track].selectedBundle;
    keyButton->setVisible(bool(binding));
    keyAction->setEnabled(binding && !bundle.isEmpty());
    keyButton->setEnabled(keyAction->isEnabled());
    keyButton->setToolTip(keyAction->isEnabled()?
        "Play VST3 on typing keyboard (Ctrl+K)\nA–K: notes · Z/X: octave · Esc: stop\nDry monitor only; clips and export are unchanged.":
        "Attach or relink this VST3 instrument first.");
    auto& k=roll->keys;
    if(roll->armed()) {
        const auto next=sound.liveKeys.state();
        if(k.track!=track || !binding || k.bundle!=bundle || next==LiveMonitor::State::Off) {
            stopKeys();
        } else if(next==LiveMonitor::State::Failed) {
            auto error=sound.liveKeys.error();
            stopKeys();
            status->setText(error+"  Press Ctrl+K to retry.");
        } else if(k.binding!=binding) {
            // Parameter edits or undo can replace processor state. Never keep
            // playing the old patch, or implicitly arm a different binary.
            const bool same=k.binding->classId==binding->classId && k.binding->binarySha==binding->binarySha;
            stopKeys();
            if(same)toggleKeys();
        } else {
            k.state=next;
            keyHint();
        }
    }
    keyButton->setChecked(roll->armed());
    keyAction->setChecked(roll->armed());
}

void Roll::showKeyRange() {
    if(rows<13)rows=13;
    auto& low=bases[w.track];
    low=std::clamp(low,keys.base+13-rows,keys.base);
    low=std::clamp(low,LowestKey,HighestKey+1-rows);
    w.keyHint();
    update();
}

void Roll::paintLiveKey(QPainter& p,QRect key,int pitch,bool black) {
    const bool pressed=keys.owners[pitch]!=0;
    if(pressed)p.fillRect(key,amber);
    const int i=pitch-keys.base;
    if(i>=0 && i<13 && key.height()>=9){
        const auto guide=scale();
        const auto legend=pressed || (guide.mode && guide.tonic(pitch))
            ?palette().highlightedText().color():black?QColor("#f8f9fa"):QColor("#111419");
        text(p,key.adjusted(7,0,0,0),typingLayout.mid(i,1),legend,
             std::min(12,key.height()),true,Qt::AlignVCenter|Qt::AlignLeft,true);
    }
}

// A held typing key and a pointer/preview may claim the same pitch. Releasing
// one must neither retrigger nor silence the other.
void Roll::keySource(int& source,int pitch,KeyOwner owner,int value) {
    if(source==pitch || pitch<0 || pitch>=128)return;
    if(source) {
        auto& mask=keys.owners[source];
        mask&=~owner;
        if(!mask)w.sound.liveKeys.note(source,0);
    }
    source=pitch;
    if(pitch) {
        auto& mask=keys.owners[pitch];
        if(!mask)w.sound.liveKeys.note(pitch,std::clamp(value,1,127));
        mask|=owner;
    }
    update();
}

void Roll::releaseKeys() {
    for(int i=0;i<128;++i)if(keys.owners[i])w.sound.liveKeys.note(i,0);
    keys.owners.fill(0);
    keys.typed.fill(0);
    keys.pointer=keys.preview=0;
    ++keys.serial;
    update();
}

void Roll::previewKey(int pitch,int value) {
    keySource(keys.preview,pitch,PreviewKey,value);
    auto id=++keys.serial;
    QTimer::singleShot(180,this,[this,id]{
        if(id==keys.serial)keySource(keys.preview,0,PreviewKey,0);
    });
}

bool Roll::typing(QKeyEvent* e,bool pressed) {
    if(!armed())return false;
    const int index=keyIndex(e);
    if(index<0)return false;
    if(pressed && (e->modifiers()&(Qt::AltModifier|Qt::ControlModifier|Qt::MetaModifier)))return false;
    e->accept();
    if(e->isAutoRepeat())return true;
    if(index>=13) {
        if(pressed) {
            releaseKeys();
            keys.base=std::clamp(keys.base+(index==13?-12:12),LowestKey,HighestKey-11);
            showKeyRange();
        }
    } else if(keys.base+index<=HighestKey)keySource(keys.typed[index],pressed?keys.base+index:0,Typing,velocity);
    return true;
}

void Roll::keyReleaseEvent(QKeyEvent* e) {
    if(!typing(e,false))QWidget::keyReleaseEvent(e);
}
}
