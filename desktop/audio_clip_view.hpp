// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "audio_clip.hpp"
#include <QPainter>
#include <functional>
namespace ui {
struct Window;
void importAudio(Window&,int tick,QString path={},int target=-1);
bool placeAudio(Window&,int track,ayaori::SamplePtr source,const QString& caption,int tick);
void drawWaveform(QPainter&,QRect area,const ayaori::SampleSlot&,QColor,bool stereo=false,
                  const std::function<double(int)>& position={},
                  const std::function<float(int)>& gain={});
}
