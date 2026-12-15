// SPDX-License-Identifier: GPL-3.0-only
#include "src/devices/ui/finish_art.hpp"
#include "studio_finish.hpp"
#include <QApplication>
#include <QPalette>
#include <QPixmapCache>
#include <algorithm>
#include <array>
#include <cmath>

namespace ui {
namespace {
// Preview, settings and the editor all read these same finishes. On light
// panels the accent is a printed legend, not the bright face of a lamp.
const auto& finishes() {
    static const std::array<StudioFinish,7> items{{
        {{Theme::Graphite,"classic","Classic","#24282e","#30343b","#ffb85a","#eef0f3"},
         "#1f2227","#191c20","#111419","#41454d","#aab1bb","#929aa6","#45494f",false},
        {{Theme::Midnight,"midnight-navy","Midnight Navy","#1a2433","#28394d","#8acaff","#edf5ff"},
         "#15202d","#0f1721","#080e15","#344c63","#b9cada","#9aafc4","#344d67",false},
        {{Theme::Blackout,"blackout","Blackout","#0c0c10","#18191e","#ff4048","#f2f2f5"},
         "#090a0d","#040507","#010204","#30323c","#c5c6cf","#a1a1ad","#212226",false},
        {{Theme::SakuraMilk,"sakura-milk","Sakura Milk","#fff8fa","#f2dce4","#982550","#372431"},
         "#fcf1f5","#fffafb","#806370","#d8b8c5","#634554","#765462","#fad8e5",true},
        {{Theme::SilverDesk,"silver-desk","Silver Desk","#e3e7e9","#cbd3d7","#005c4c","#16232a"},
         "#eef2f4","#fbfcfc","#5f7079","#aabac2","#354b55","#475b65","#d8e2e4",true},
        {{Theme::WarmIvory,"warm-ivory","Warm Ivory","#faf6ed","#e8dfce","#8a4205","#30281f"},
         "#f3ede1","#fffdf7","#7a6954","#cbbda8","#564736","#695842","#f2e6d0",true},
        // Retired as a new-install choice; keep its stored colour and ID.
        {{Theme::Olive,"olive","Olive","#282c28","#343b35","#b7dc85","#eef0f3"},
         "#20251f","#191e19","#121612","#435047","#aab1bb","#929aa6","#45494f",false}
    }};
    return items;
}
}
const StudioFinish& studioFinish(Theme value){
    for(const auto& item:finishes())if(item.theme.value==value)return item;
    return finishes().front();
}
const QList<FirstRunTheme>& firstRunThemes() {
    static const auto available=[]{
        QList<FirstRunTheme> list;
        for(const auto& item:finishes())
            if(item.theme.value!=Theme::Olive)list.append(item.theme);
        return list;
    }();
    return available;
}
QPixmap finishedHardware(const QString& resource) {
    if(resource.startsWith(":/ayaori/devices/key-")){
        const auto cap=ayaori::devices::finishArt(resource.section('/',-1));
        if(!cap.isNull())return cap;
    }
    const auto palette=QApplication::palette();
    const auto window=palette.color(QPalette::Window);
    const auto& all=finishes();
    const auto found=std::find_if(all.begin(),all.end(),
        [&](const StudioFinish& finish){return finish.theme.chassis==window;});
    if(found==all.end())return QPixmap(resource);
    const auto& finish=*found;
    const bool rocker=resource.contains("/format-");
    const bool jack=resource.startsWith(":/ayaori/mixer/jack-");
    if(jack && !finish.light)return QPixmap(resource);
    const bool linked=jack && resource.endsWith("linked.png");
    const bool lit=(rocker && resource.contains("/format-on")) || linked
        || (jack && resource.endsWith("source.png"));
    const auto signal=palette.color(QPalette::Highlight);
    const auto light=linked?signal.lighter(128):signal;
    const bool original=finish.theme.value==Theme::Graphite || finish.theme.value==Theme::Olive;
    if(original && (!lit || light==QColor("#ffb85a")))return QPixmap(resource);
    const auto cacheKey="ayaori/finish/"+finish.theme.id+(lit?light.name():QString())+resource;
    QPixmap result;
    if(QPixmapCache::find(cacheKey,&result))return result;
    auto image=QImage(resource).convertToFormat(QImage::Format_ARGB32);
    if(image.isNull())return {};
    // Routing hardware uses pearl-gray / rose-gray metal, not the lamp tint.
    // The same shading is retained for all four independent states.
    QColor face=jack?finish.grid:finish.key;
    int midpoint=jack?91:rocker?90:72;
    if(resource.endsWith("/popup.png")){face=finish.theme.chassis;midpoint=54;}
    else if(resource.contains("/row-")){
        midpoint=resource.endsWith("hover.png")?81:59;
        face=resource.endsWith("hover.png")?finish.key:finish.theme.surface;
    }
    // A transfer curve retains the original cast shadows, satin grain and
    // rolled highlights. Build it once per physical key state, not per frame.
    std::array<QRgb,256> transfer{};
    for(int n=0;n<256;++n){
        auto tint=[&](int channel){
            const auto v=n<midpoint ? channel*std::pow(double(n)/midpoint,finish.light?(rocker?.9:.62):1.)
                : channel+(255-channel)*(1.-std::exp(-double(n-midpoint)/(finish.light?34.:158.)));
            return std::clamp(qRound(v),0,255);
        };
        transfer[n]=qRgb(tint(face.red()),tint(face.green()),tint(face.blue()));
    }
    for(int y=0;y<image.height();++y){
        auto* row=reinterpret_cast<QRgb*>(image.scanLine(y));
        for(int x=0;x<image.width();++x){
            const auto pixel=row[x];
            auto tonal=original?pixel:transfer[qGray(pixel)];
            // The recessed lamp is the only amber pigment in the switch
            // render. Relight its lens, preserving its specular highlight
            // and the independent detent/shadow of all four artwork states.
            const auto pigment=linked?qGreen(pixel)-qRed(pixel):qRed(pixel)-qBlue(pixel);
            if(lit && pigment>12){
                const auto amount=std::clamp((pigment-12)/95.,0.,1.);
                const auto value=std::clamp((qGray(pixel)-127)/128.,0.,1.);
                const auto lens=[&](int material,int tint){
                    const double glow=tint*(.48+.92*value)+(255-tint)*std::pow(value,3.);
                    return qRound(std::lerp(double(material),std::min(255.,glow),amount));
                };
                tonal=qRgb(lens(qRed(tonal),light.red()),lens(qGreen(tonal),light.green()),
                           lens(qBlue(tonal),light.blue()));
            }
            row[x]=qRgba(qRed(tonal),qGreen(tonal),qBlue(tonal),qAlpha(pixel));
        }
    }
    result=QPixmap::fromImage(image);
    QPixmapCache::insert(cacheKey,result);
    return result;
}
}
