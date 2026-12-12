// SPDX-License-Identifier: GPL-3.0-only
#include "project.hpp"
#include "waveout.hpp"
#include "editor.hpp"
#include <windowsx.h>
#include <commdlg.h>
#include <objidl.h>
#include <gdiplus.h>
#include <algorithm>
#include <cmath>
#include <future>
#include <memory>
#include <string>

using namespace ayaori;
using namespace Gdiplus;
using std::wstring;
using std::to_wstring;
namespace fs = std::filesystem;
namespace {
constexpr int W=1280, H=800, Left=185, Right=1260, Piano=96, Bottom=676, Vel=690, Floor=754;
constexpr int Row=54, TrackTop=100, Rows=25;
constexpr int Coal=0x141619, Panel=0x202328, Edge=0x34383e, Ink=0xecedef, Muted=0xa2a8b1;
constexpr int Amber=0xffb65b, Dark=0x16181c;
constexpr int color[]{0x82b5df,0x7dcbb7,0xbba2ee};
constexpr const wchar_t* names[]{L"Drums",L"Bass",L"Lead"};
constexpr int lanes[][2]={{0x233441,0x334d62},{0x1d3432,0x264842},{0x2d293e,0x453b62}};
constexpr float stepWidth = (Right-Piano)/64.f;
constexpr float clipWidth = (Right-Left)/2.f;
bool inside(float x,float y,float a,float b,float w,float h) {
    return x>=a && x<a+w && y>=b && y<b+h;
}
Color rgb(int hex) {return Color(0xff000000u|hex);}
wstring keyName(int n) {
    constexpr const wchar_t* pitch[]{L"C",L"C#",L"D",L"D#",L"E",L"F",L"F#",L"G",L"G#",L"A",L"A#",L"B"};
    return wstring(pitch[n%12])+to_wstring(n/12-1);
}
struct Draw {
    Graphics& g;
    FontFamily family{L"Segoe UI"};
    FontFamily fallback{L"Arial"};
    void rect(float x,float y,float w,float h,int c) {
        SolidBrush b(rgb(c)); g.FillRectangle(&b,x,y,w,h);
    }
    void line(float x,float y,float u,float v,int c,float width=1) {
        Pen p(rgb(c),width); g.DrawLine(&p,x,y,u,v);
    }
    void text(float x,float y,float w,float h,const wstring& s,int size=14,int c=Ink,bool bold=false,bool center=false) {
        Font f(family.IsAvailable()? &family : &fallback,float(size),bold?FontStyleBold:FontStyleRegular,UnitPixel);
        SolidBrush b(rgb(c)); StringFormat fmt;
        fmt.SetAlignment(center ? StringAlignmentCenter : StringAlignmentNear);
        fmt.SetLineAlignment(StringAlignmentCenter); fmt.SetFormatFlags(StringFormatFlagsNoWrap);
        fmt.SetTrimming(StringTrimmingEllipsisCharacter);
        g.DrawString(s.c_str(),-1,&f,RectF(x,y,w,h),&fmt,&b);
    }
    void button(float x,float y,float w,const wstring& label,bool lit=false) {
        rect(x,y,w,32,lit?Amber:0x30343a);
        text(x,y,w,32,label,14,lit?Dark:Ink,true,true);
    }
    void tri(float x,float y,float size,int c) {
        SolidBrush brush(rgb(c));
        PointF points[]={{x,y},{x,y+size},{x+size*.87f,y+size*.5f}};
        g.FillPolygon(&brush,points,3);
    }
};
enum class Drag { none, draw, move, length, velocity, gain, tempo };
struct App {
    HWND window{};
    History history;
    Song& song=history.song;
    Song before, saved;
    Output audio;
    fs::path file;
    std::future<bool> exportWorker;

    int track=2, clip=0, base[3]={30,30,49}, snap=1, selected=-1, grab=0, origin=0, initial=0;
    int oldVelocity=99, lastFrame=-1;
    Drag drag=Drag::none;
    bool ghosts=true, demoProject=true;
    wstring status=L"Draw a note or drag it to move. Pull its right edge to resize. Right-click to erase.";
    float sx=1,sy=1;
    Clip& active() { return song.tracks[track].clips[clip]; }
    Note* focus() {
        for (auto& n:active().notes) if (n.id==selected) return &n;
        return nullptr;
    }
    int pitchAt(float y) const {return std::clamp(base[track]+Rows-1-int((y-top())/height()),24,95);}
    float yAt(int pitch) const {return top()+(base[track]+Rows-1-pitch)*height();}
    int grid(float x) const {return std::clamp(int((x-Piano)/stepWidth)/snap*snap,0,64-snap);}
    enum class Pane { Notes, Mixer, Automation } pane=Pane::Notes;
    bool testing=false, full=false, legacy=false;
    int lane=-1;
    int top() const {return full?140:352;}
    float height() const {return (Bottom-top())/float(Rows);}
    void show(Pane p) {
        full=false;pane=p;
        status=p==Pane::Mixer ? L"Drag a gain fader. Right-click a parameter to automate it." :
               p==Pane::Automation ? L"Double-click a clip to edit points. Right-click to remove or edit." :
               L"Drag to draw. Right-click a note to remove. F7 expands the editor.";
        InvalidateRect(window,nullptr,FALSE);
    }
    void toggle() {bool expand=!full;show(Pane::Notes);full=expand;}
    wstring targetName(Target t) const {
        return (t.owner?wstring(names[t.owner-1])+L" / ":L"")+describe(t)->name;
    }
    void editLane(int i) {
        if(i<0 || i>=int(song.automation.size())) return;
        lane=i;
        auto& current=song.automation[i];
        AutomationEditor editor{current,L"Automation / "+targetName(current.target),testing};
        if(!editor.open(window)) return;
        auto old=song;
        current=std::move(editor.draft);
        if(history.commit(old)) {status=L"Automation updated.";update();}
    }
    int popup(HMENU menu,float x,float y) {
        POINT p{LONG(x*sx),LONG(y*sy)};
        ClientToScreen(window,&p);
        int result=testing?GetMenuItemID(menu,0):TrackPopupMenu(menu,TPM_RETURNCMD|TPM_RIGHTBUTTON,p.x,p.y,0,window,nullptr);
        DestroyMenu(menu);return result;
    }
    bool parameter(Target t,float x,float y,bool right) {
        auto* a=song.find(t);
        if(!right && !a) return false;
        int i=a?int(a-song.automation.data()):-1;
        if(!right) {show(Pane::Automation);lane=i;return true;}
        auto menu=CreatePopupMenu();
        if(a) {
            AppendMenuW(menu,MF_STRING,2,L"Edit automation clip...");
            AppendMenuW(menu,MF_STRING,3,L"Remove automation clip");
        } else AppendMenuW(menu,MF_STRING,1,L"Create automation clip");
        int command=popup(menu,x,y);
        auto old=song;
        if(command==1 && song.create(t)) {
            lane=int(song.automation.size())-1;history.commit(old);show(Pane::Automation);
            status=L"Created "+targetName(t)+L". Double-click the clip to edit points.";update();
        } else if(command==2 && i>=0) {
            show(Pane::Automation);editLane(i);
        } else if(command==3 && i>=0) {
            song.automation.erase(song.automation.begin()+i);lane=-1;
            history.commit(old);status=L"Automation removed. The original control value is active.";update();
        }
        return true;
    }
    void menu(int item) {
        auto m=CreatePopupMenu();
        if(item==0) {
            AppendMenuW(m,MF_STRING,1,L"&New\tCtrl+N");
            AppendMenuW(m,MF_STRING,2,L"&Open...\tCtrl+O");
            AppendMenuW(m,MF_STRING,3,L"&Save\tCtrl+S");
            AppendMenuW(m,MF_STRING,4,L"Save &as...\tCtrl+Shift+S");
            auto sub=CreatePopupMenu();
            AppendMenuW(sub,MF_STRING,5,L"&WAV...\tCtrl+E");
            AppendMenuW(m,MF_POPUP,reinterpret_cast<UINT_PTR>(sub),L"&Export");
        } else if(item==1) {
            AppendMenuW(m,MF_STRING,6,L"&Undo\tCtrl+Z");
            AppendMenuW(m,MF_STRING,7,L"&Redo\tCtrl+Y");
        } else {
            AppendMenuW(m,MF_STRING,8,L"&Arrangement");
            AppendMenuW(m,MF_STRING,9,L"&Piano roll\tF7");
            AppendMenuW(m,MF_STRING,10,L"&Mixer\tF9");
            AppendMenuW(m,MF_STRING,11,L"A&utomation\tF8");
        }
        switch(popup(m,10+item*55,50)) {
            case 1: load(true);break; case 2:load(false);break;
            case 3: save();break; case 4:save(true);break; case 5:exportAudio();break;
            case 6:undo();break; case 7:undo(true);break;
            case 8:show(Pane::Notes);break;
            case 9:show(Pane::Notes);full=true;break;
            case 10:show(Pane::Mixer);break;
            case 11:show(Pane::Automation);break;
        }
    }
    static constexpr int LaneTop=334,LaneH=60;
    void lanesUI(Draw& d,int tick) {
        d.rect(0,274,W,45,Panel);
        d.text(16,274,260,45,L"Automation",19,Ink,true);
        d.text(Left,274,840,45,L"Double-click a clip to edit points. Right-click a parameter to create a clip.",14,Muted);
        d.button(1130,280,130,L"Piano roll");
        if(song.automation.empty()) {
            d.text(0,450,W,38,L"No automation clips",19,Ink,true,true);
            d.text(0,489,W,38,L"Right-click BPM, a track mute button or a gain fader in the mixer.",15,Muted,false,true);
            return;
        }
        int index=0;
        for(auto& a:song.automation) {
            const auto* dsc=describe(a.target);
            int y=LaneTop+index*LaneH;
            int col=a.target.owner?color[a.target.owner-1]:Amber;
            d.rect(12,y,Left-16,LaneH-3,lane==index?0x34383f:Panel);d.rect(12,y,3,LaneH-3,col);
            d.text(24,y+4,Left-30,24,targetName(a.target),14,Ink,true);
            d.text(24,y+27,Left-30,22,to_wstring(song.value(a.target,tick)),14,col,true);
            d.rect(Left,y,Right-Left,LaneH-3,Panel);
            for (int j=0;j<8;++j) d.rect(Left+j*clipWidth/4,y,1,LaneH-3,Edge);
            float lastX=0,lastY=0;bool hold=false;
            for(auto& k:a.keys) {
                float x=Left+(Right-Left)*float(k.tick)/SongTicks;
                float yy=y+48-39.f*(k.value-dsc->min)/(dsc->max-dsc->min);
                if(lastX!=0) {
                    d.line(lastX,lastY,x,hold?lastY:yy,col,2);
                    if(hold) d.line(x,lastY,x,yy,col,2);
                }
                SolidBrush b(rgb(col)); d.g.FillEllipse(&b,x-4,yy-4,8.f,8.f);
                lastX=x;lastY=yy;hold=k.hold;
            }
            ++index;
        }
        d.rect(Left+(Right-Left)*float(tick)/SongTicks,LaneTop,1,index*LaneH-3,Amber);
    }
    void mixUI(Draw& d,int tick) {
        d.rect(0,274,W,45,Panel); d.text(16,274,220,45,L"Mixer",19,Ink,true);
        d.text(Left,274,840,45,L"Drag a fader to set gain. Right-click to create or edit an automation clip.",14,Muted);
        d.button(1130,280,130,L"Piano roll");
        for(int i=0;i<4;i++) {
            int x=20+i*310, cx=x+152;
            d.rect(x,332,305,420,Panel);
            d.rect(x,332,305,3,i==3?Muted:color[i]);
            d.text(x,345,305,32,i==3?L"Output":names[i],18,Ink,true,true);
            if(i==3) {
                int level=audio.playing?audio.peak.load():0;
                d.rect(cx-36,390,72,253,0x101215);
                for(int j=0;j<50;j++) d.rect(cx-31,635-5*j,62,3,j*2<level?(j>41?Amber:0x9fc8b9):Edge);
                d.text(x,657,305,34,L"Peak   "+to_wstring(level)+L"%",15,Muted,true,true);
                continue;
            }
            Target gain{Param::Gain,i+1},mute{Param::Mute,i+1};
            int level=song.value(gain,tick);
            d.rect(cx-6,388,12,258,0x0b0c0e); d.rect(cx+6,388,1,258,0x484b52);
            for(int j=0;j<=20;++j) {
                int y=640-j*12;d.rect(cx+16,y,j%5?7:13,1,Muted);
                if(!(j%5)) d.text(cx+36,y-10,52,20,to_wstring(j*5),12,Muted);
            }
            int y=640-int(level*2.4f);
            d.rect(cx-24,y-16,52,40,0x101114);
            d.rect(cx-25,y-19,50,38,0x51555d);
            d.rect(cx-25,y-19,50,2,0x848994);
            for(int k:{-11,-7,7,11}) d.rect(cx-20,y+k,40,2,0x383b42);
            d.rect(cx-25,y-1,50,2,color[i]);
            d.text(x,661,305,30,L"Gain   "+to_wstring(level)+L" %",16,song.find(gain)?Amber:Ink,true,true);
            d.button(cx-51,703,102,L"Mute",song.value(mute,tick)!=0);
        }
    }
    void toggleMute(int t) {
        auto old=song;
        song.tracks[t].mute=!song.tracks[t].mute;history.commit(old);update();
    }
    void clickPane(float x,float y,bool right,bool twice) {
        if(inside(x,y,1130,280,130,32)) {show(Pane::Notes);return;}
        if(pane==Pane::Automation) {
            int i=int(y-LaneTop)/LaneH;
            if(y<LaneTop || i>=int(song.automation.size())) return;
            lane=i;
            if(right) parameter(song.automation[i].target,x,y,true);
            else if(twice) editLane(i);
            return;
        }
        int t=int(x-20)/310;
        if(t<0 || t>=3) return;
        int cx=172+310*t;
        if(inside(x,y,cx-51,703,102,32)) {
            if(!parameter({Param::Mute,t+1},x,y,right)) toggleMute(t);
        } else if(inside(x,y,cx-85,378,170,316)) {
            if(parameter({Param::Gain,t+1},x,y,right)) return;
            track=t;selected=-1;initial=song.tracks[t].gain;
            origin=int(y);begin(Drag::gain);
            if(std::abs(y-(640-initial*2.4f))>20 && y<=650) {
                initial=std::clamp(int(std::lround((640-y)/2.4f)),0,100);
                song.tracks[t].gain=initial;
            }
        }
    }

    void title() {
        wstring s=file.empty()? (demoProject ? L"Night shuttle" : L"Untitled") : file.stem().wstring();
        if (song!=saved) s+=L" *";
        SetWindowTextW(window,s.c_str());
    }
    void update() { audio.publish(song); title(); InvalidateRect(window,nullptr,FALSE); }
    void init(bool sound) {
        song=demo(); saved=song;
        update();
        if (sound) audio.open();
    }
    void paint(Graphics& g) {
        g.Clear(rgb(Coal)); g.ScaleTransform(sx,sy);
        g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
        g.SetSmoothingMode(SmoothingModeAntiAlias);
        Draw d{g};
        d.rect(0,0,W,62,Panel);
        d.text(10,12,52,38,L"File",15,Ink,true,true);
        d.text(65,12,52,38,L"Edit",15,Ink,true,true);
        d.text(120,12,52,38,L"View",15,Ink,true,true);
        d.line(183,15,183,47,Edge);
        d.text(194,12,62,38,L"Undo",14,Muted,true,true);
        d.text(261,12,62,38,L"Redo",14,Muted,true,true);
        for(int x : {378,426}) {
            d.rect(x,12,44,38,0x121417);d.rect(x+1,13,42,34,0x36393f);d.rect(x+2,13,40,1,0x5c6066);
        }
        d.rect(394,25,12,12,Ink);
        if (audio.playing) { d.rect(440,23,5,16,Amber); d.rect(451,23,5,16,Amber); }
        else d.tri(442,22,18,Amber);
        int tick=audio.position.load()%SongTicks, beat=tick/PPQ;
        d.rect(488,12,108,38,Coal);
        d.text(488,12,108,38,L"0"+to_wstring(1+beat/4)+L" . "+to_wstring(1+beat%4)+L" . "+
               to_wstring(1+(tick/Step)%4),18,Ink,true,true);
        d.rect(602,12,100,38,0x31353a);
        d.text(602,12,100,38,to_wstring(song.value(Tempo,tick))+L"  BPM",16,song.find(Tempo)?Amber:Ink,true,true);
        d.button(723,15,142,full?L"Arrangement":L"Piano roll   F7",full);
        d.button(873,15,155,L"Automation   F8",pane==Pane::Automation);
        d.button(1036,15,112,L"Mixer   F9",pane==Pane::Mixer);
        for(int i=0;i<16;++i) d.rect(1162+i*6,25,4,12,
            audio.playing && i*6<audio.peak ? (i>13?Amber:color[1]) : 0x41464c);
        if(!full) {
        d.text(17,63,200,37,L"ARRANGEMENT",13,Muted,true);
        for(int i=0;i<8;i++) {
            float x=Left+i*clipWidth/4;
            d.line(x,74,x,97,Edge); d.text(x+7,64,80,35,to_wstring(i+1),14,Ink,true);
        }
        for(int t=0;t<3;++t) {
            int y=TrackTop+t*Row, col=color[t]; auto& tr=song.tracks[t];
            d.rect(12,y,Left-16,Row-2,t==track?0x30343b:Panel); d.rect(12,y,4,Row-2,col);
            bool muted=song.value({Param::Mute,t+1},tick)!=0;
            d.text(25,y+1,100,49,names[t],16,Ink,true);
            d.rect(137,y+12,30,28,muted?Amber:0x41464c);
            d.text(137,y+12,30,28,L"M",13,muted?Dark:Ink,true,true);
            if(song.find({Param::Mute,t+1})) d.rect(137,y+40,30,2,Amber);
            for (int c=0;c<2;++c) {
                auto& slot=tr.clips[c];
                float x=Left+c*clipWidth; bool on=t==track && c==clip;
                if(on) d.rect(x,y,clipWidth-2,Row-2,col);
                d.rect(x+1,y+1,clipWidth-4,Row-4,muted?Panel:lanes[t][on]);
                d.text(x+7,y+1,130,19,wstring(names[t])+(c?L" B":L" A"),12,muted?Muted:col,true);
                for (int i=1;i<4;i++) d.rect(x+i*clipWidth/4,y+2,1,Row-6,Coal);
                int hi=0,lo=127;
                for(auto& n:slot.notes) {hi=std::max(hi,n.pitch); lo=std::min(lo,n.pitch);}
                for(auto& n:slot.notes) {
                    float nx=x+3+n.tick*(clipWidth-7)/ClipTicks;
                    d.rect(nx,y+21+(hi-n.pitch)*23.f/std::max(1,hi-lo),
                           n.length*(clipWidth-7)/ClipTicks-1,2.7f,muted?Muted:col);
                }
            }
        }
        d.rect(Left+tick*(Right-Left)/float(SongTicks),74,2,TrackTop+3*Row-77,Amber);
        }
        if(pane==Pane::Mixer) mixUI(d,tick);
        else if(pane==Pane::Automation) lanesUI(d,tick);
        else {
        const int Top=top();
        const float rowHeight=height();
        GraphicsState header=g.Save();
        if(full) g.TranslateTransform(0,-212);
        d.rect(0,274,W,45,Panel);
        d.text(17,274,144,45,L"Piano roll",19,Ink,true);
        d.rect(153,288,4,17,color[track]);
        d.text(166,274,145,45,wstring(names[track])+(clip?L" B":L" A"),16,color[track],true);
        d.text(300,274,186,45,to_wstring(active().notes.size())+L" notes",13,Muted);
        d.button(542,280,148,clip?L"Copy B to A":L"Copy A to B");
        d.button(696,280,96,L"Clear clip");
        d.button(804,280,88,L"Ghosts",ghosts);
        d.button(904,280,117,L"Snap  1/"+to_wstring(16/snap));
        d.button(1033,280,60,L"- 12"); d.button(1099,280,60,L"+ 12"); d.button(1170,280,90,L"Delete");
        d.text(16,319,76,33,L"Pitch",12,Muted,true);
        for(int i=0;i<16;++i) {
            float x=Piano+i*stepWidth*4;
            d.text(x+5,319,65,33,to_wstring(clip*4+i/4+1)+L"."+to_wstring(i%4+1),13,i%4?Muted:Ink,!bool(i%4));
        }
        g.Restore(header);
        g.SetSmoothingMode(SmoothingModeNone);
        for(int i=0;i<Rows;++i) {
            int p=base[track]+Rows-1-i; float y=Top+i*rowHeight;
            bool black=(0x54a>> (p%12))&1;
            d.rect(Piano,y,Right-Piano,rowHeight,black?0x1b1e22:0x24272c);
            d.rect(13,y,Piano-15,rowHeight-1,black?0x343840:0xc2c7d0);
            d.rect(13,y+rowHeight-1,Right-13,1,p%12?0x181a1d:0x4d525a);
            bool drum=track==0 && (p==36 || p==38 || p==42);
            if (p%12==0 || drum || i%2==0) {
                wstring label=drum?(p==36?L"Kick":p==38?L"Snare":L"Hat"):keyName(p);
                d.text(13,y-1,Piano-16,rowHeight+2,label,11,black?Ink:Dark,true,true);
            }
        }
        d.rect(13,Vel,Piano-14,Floor-Vel,Panel); d.text(12,Vel,83,Floor-Vel,L"Velocity",13,Muted,true,true);
        d.rect(Piano,Vel,Right-Piano,Floor-Vel,0x1b1e22);
        for(int i=0;i<=64;++i) {
            float x=Piano+i*stepWidth;
            int c=i%16==0?0x676d76:i%4==0?0x41464e:0x2b2e34;
            d.rect(x,Top,i%16?1:2,Bottom-Top,c); d.rect(x,Vel,1,Floor-Vel,c);
        }
        for(int pass=0;pass<2;++pass) for(int t=0;t<3;++t) {
            if ((t==track)!=bool(pass) || (t!=track && !ghosts)) continue;
            for(auto& n:song.tracks[t].clips[clip].notes) {
                float y=yAt(n.pitch),x=Piano+1+n.tick*stepWidth/Step;
                float width=n.length*stepWidth/Step-1.5f;
                bool selectedHere=n.id==selected;
                int col=selectedHere?Amber:color[t];
                if(n.pitch>=base[track] && n.pitch<base[track]+Rows) {
                    if(t!=track) d.rect(x,y+3,width,rowHeight-6,0x49505d);
                    else {
                        d.rect(x,y+1,width,rowHeight-2,col);
                        d.rect(x+width-4,y+3,2,rowHeight-6,lanes[t][0]);
                        if(width>29) d.text(x+2,y-1,width-5,rowHeight+2,keyName(n.pitch),11,Dark,true);
                    }
                }
                if(t==track) {
                    float h=n.velocity*(Floor-Vel)/127.f;
                    d.rect(x,Floor-h,4,h,col); d.rect(x,Floor-h,11,3,col);
                }
            }
        }
        float local=tick*2.f/SongTicks-clip;
        if(local>=0 && local<1) d.rect(Piano+(Right-Piano)*local,Top-31,2,Floor-Top+31,Amber);
        }
        d.rect(0,766,W,34,Panel);
        d.text(15,766,973,34,audio.failed?L"No audio device.  "+status:status,13,
               audio.failed?Amber:Muted);
        d.text(1000,766,270,34,L"48 kHz    /    16-bit    /    Stereo",13,Muted,true,true);
    }
    void error(const wchar_t* message) {
        MessageBoxW(window,message,L"Ayaori",MB_OK|MB_ICONWARNING);
    }
    fs::path choose(bool write,bool wav=false) {
        wchar_t path[32768]{};
        OPENFILENAMEW dialog{sizeof dialog};
        dialog.hwndOwner=window; dialog.lpstrFile=path; dialog.nMaxFile=32768;
        dialog.lpstrFilter=wav?L"Wave audio (*.wav)\0*.wav\0":L"Ayaori project (*.ayaori)\0*.ayaori\0";
        dialog.lpstrDefExt=wav?L"wav":L"ayaori";
        dialog.Flags=OFN_EXPLORER|OFN_NOCHANGEDIR|OFN_PATHMUSTEXIST|(write?OFN_OVERWRITEPROMPT:OFN_FILEMUSTEXIST);
        if (!(write?GetSaveFileNameW(&dialog):GetOpenFileNameW(&dialog))) return {};
        fs::path p(path);
        if (_wcsicmp(p.extension().c_str(),wav?L".wav":L".ayaori")!=0) {
            error(wav?L"Use the .wav extension.":L"Use the .ayaori extension."); return {};
        }
        return p;
    }
    bool save(bool as=false) {
        auto path=(file.empty()||as||legacy)?choose(true):file;
        if(path.empty()) return false;
        try {
            saveSong(song,path); file=path; legacy=false; saved=song; title();
            status=L"Saved "+file.filename().wstring(); return true;
        } catch(...) {
            error(L"Save failed. Use Ctrl+Shift+S to choose a new file. Unknown project versions are protected.");
            return false;
        }
    }
    bool discard() {
        if(song==saved) return true;
        auto choice=MessageBoxW(window,L"Save changes to this project?",L"Ayaori",MB_YESNOCANCEL|MB_ICONQUESTION);
        return choice==IDNO || (choice==IDYES && save());
    }
    void load(bool fresh) {
        if (!discard()) return;
        fs::path path=fresh?fs::path{}:choose(false);
        if(!fresh && path.empty()) return;
        try {
            int version=2;
            Song next=fresh?Song{}:readSong(path,&version);
            if(version>=4){
                error(L"Open projects with devices or note expression in AyaoriStudio.exe.");
                return;
            }
            legacy=version<2;
            audio.stop(); demoProject=false; history=History{}; song=next; saved=song; file=path;
            clip=0; selected=-1; lane=-1;show(Pane::Notes);status=fresh?L"Empty eight-bar project":L"Opened "+file.filename().wstring();
            if(legacy) status=L"Opened a v1 project. Save under a new name to keep the original.";
            update();
        } catch(...) { error(L"Cannot open this file. Your current session is unchanged."); }
    }
    void exportAudio() {
        if(exportWorker.valid()) { status=L"An export is already running."; return; }
        auto path=choose(true,true); if (path.empty()) return;
        exportWorker=std::async(std::launch::async,[path,s=song]{
            try { writeWav(compile(s),path); return true; } catch(...) { return false; }
        });
        status=L"Rendering eight bars to WAV...";
    }
    void play() {
        if(!audio.failed) audio.playing=!audio.playing;
    }
    void undo(bool redo=false) {
        if(redo?history.redo():history.undo()) {
            selected=-1; status=redo?L"Redone":L"Undone"; update();
        }
    }
    void erase() {
        if(!focus()) {status=L"Select a note first."; return;}
        auto previous=song;
        std::erase_if(active().notes,[&](auto& n){return n.id==selected;});
        selected=-1; history.commit(previous); status=L"Note removed"; update();
    }
    void scroll(int semitones) { base[track]=std::clamp(base[track]+semitones,24,96-Rows); }
    void begin(Drag action) {
        before=song; drag=action; SetCapture(window);
    }
    void finish(bool cancel=false) {
        if(drag==Drag::none) return;
        if(drag==Drag::tempo) status=L"Tempo: "+to_wstring(song.bpm)+L" BPM";
        drag=Drag::none;
        if(cancel) { song=before; status=L"Edit cancelled."; }
        else if(before!=song && !history.commit(before)) status=L"Clip limit reached. Edit cancelled.";
        if(GetCapture()==window) ReleaseCapture();
        update();
    }
    void auditionNote(const Note& n) {
        int tick=clip*ClipTicks+n.tick;
        if(!song.value({Param::Mute,track+1},tick))
            audio.hit(track,n.pitch,n.velocity*song.value({Param::Gain,track+1},tick)/100);
    }
    void motion(float x,float y) {
        if(drag==Drag::none) return;
        if(drag==Drag::gain || drag==Drag::tempo) {
            int value=initial+origin-int(y);
            if(drag==Drag::gain) {
                int previous=song.tracks[track].gain;
                song.tracks[track].gain=std::clamp(initial+int(std::lround((origin-y)/2.4f)),0,100);
                status=wstring(names[track])+L" level: "+to_wstring(song.tracks[track].gain)+L"%";
                if(song.tracks[track].gain!=previous) audio.publish(song);
            } else {
                song.bpm=std::clamp(value,60,200); status=L"Release to change tempo.";
            }
            return;
        }
        auto* n=focus(); if(!n) return;
        int previous=n->pitch;
        switch(drag) {
        case Drag::move:
            n->tick=std::clamp((grid(x)-grab)*Step,0,ClipTicks-n->length);
            n->pitch=pitchAt(y); break;
        case Drag::draw:
        case Drag::length:
            n->length=std::clamp((grid(x)+snap)*Step-n->tick,Step,ClipTicks-n->tick); break;
        case Drag::velocity:
            n->velocity=std::clamp(int(127*(Floor-y)/(Floor-Vel)),1,127); oldVelocity=n->velocity; break;
        default: break;
        }
        if(previous!=n->pitch) auditionNote(*n);
        status=keyName(n->pitch)+L"     Length: "+to_wstring(n->length/Step)+L" / 16     Velocity: "+to_wstring(n->velocity);
    }
    void down(float x,float y,bool right=false,bool twice=false) {
        if(drag!=Drag::none) return;
        int Top=top();
        if(y>=12 && y<50) {
            if(x>=602 && x<702) {
                if(!parameter(Tempo,x,y,right)) {
                    initial=song.bpm; origin=int(y); begin(Drag::tempo); status=L"Drag vertically to set BPM.";
                }
            } else if(!right) {
                if(x>=10 && x<175) menu(int(x-10)/55);
                else if(x>=194 && x<256) undo();
                else if(x>=261 && x<323) undo(true);
                else if(x>=378 && x<422) audio.stop();
                else if(x>=426 && x<470) play();
                else if(x>=723 && x<865) toggle();
                else if(x>=873 && x<1028) show(pane==Pane::Automation?Pane::Notes:Pane::Automation);
                else if(x>=1036 && x<1148) show(pane==Pane::Mixer?Pane::Notes:Pane::Mixer);
            }
            return;
        }
        if(!full && inside(x,y,12,TrackTop,Right-12,3*Row)) {
            track=int(y-TrackTop)/Row; selected=-1;
            if(x>=Left) {clip=(x>=Left+clipWidth);show(Pane::Notes);}
            else if(x>=137 && x<167 && !parameter({Param::Mute,track+1},x,y,right)) toggleMute(track);
            return;
        }
        if(!full && inside(x,y,Left,64,Right-Left,TrackTop-64)) {
            if(!right) audio.jump(int((x-Left)*128/(Right-Left))*Step);
            return;
        }
        if(pane!=Pane::Notes) {clickPane(x,y,right,twice);return;}
        if(inside(x,y,Piano,Top,Right-Piano,Bottom-Top)) {
            int pitch=pitchAt(y);
            selected=-1;
            for (auto it=active().notes.rbegin();it!=active().notes.rend();++it) {
                float start=Piano+it->tick*stepWidth/Step;
                float end=start+it->length*stepWidth/Step;
                if(it->pitch==pitch && x>=start && x<end) {
                    selected=it->id;
                    if(right) {erase(); return;}
                    grab=grid(x)-it->tick/Step;
                    begin(x>end-6 ? Drag::length : Drag::move);
                    auditionNote(*it);
                    status=L"Drag to move. Pull the right edge to resize. Delete removes the selected note.";
                    return;
                }
            }
            if(right) return;
            begin(Drag::draw); selected=song.nextId++;
            active().notes.push_back({selected,grid(x)*Step,snap*Step,pitch,oldVelocity});
            auditionNote(active().notes.back()); motion(x,y); return;
        }
        if(right) return;
        if(inside(x,y,13,Top,Piano-15,Bottom-Top)) {
            audio.hit(track,pitchAt(y),oldVelocity); return;
        }
        if(inside(x,y,Piano,Vel,Right-Piano,Floor-Vel)) {
            float best=stepWidth;
            int id=-1;
            for(auto& n:active().notes) {
                float dist=std::abs(x-Piano-n.tick*stepWidth/Step-4);
                if(dist<best || (dist==best && n.id==selected)) {id=n.id;best=dist;}
            }
            if(id!=-1) {selected=id; begin(Drag::velocity); motion(x,y);}
            return;
        }
        if(inside(x,y,Piano,Top-33,Right-Piano,33)) {
            audio.jump(clip*ClipTicks+grid(x)*Step);return;
        }
        if(full) y+=212;
        if(y>=280 && y<312) {
            if(x>=542 && x<690) {
                auto old=song; song.duplicate(track,clip); clip=1-clip; selected=-1;
                history.commit(old); status=L"Replaced the other clip with an independent copy. Undo restores it."; update();
            } else if(x>=696 && x<792) {
                auto old=song; active().notes.clear(); selected=-1;
                history.commit(old); status=L"Clip cleared. Press Ctrl+Z to undo."; update();
            } else if(x>=804 && x<892) ghosts=!ghosts;
            else if(x>=904 && x<1021) snap=snap==4?1:snap*2;
            else if(x>=1033 && x<1093) scroll(-12);
            else if(x>=1099 && x<1159) scroll(12);
            else if(x>=1170 && x<1260) erase();
        }
    }
    void key(int k) {
        if(k==VK_ESCAPE) {finish(true);return;}
        if(drag!=Drag::none) return;
        if(GetKeyState(VK_CONTROL)<0) {
            switch(k) {
            case 'Z':undo(GetKeyState(VK_SHIFT)<0);break;
            case 'Y':undo(true);break;
            case 'N':load(true);break;
            case 'O':load(false);break;
            case 'S':save(GetKeyState(VK_SHIFT)<0);break;
            case 'E':exportAudio();break;
            }
        } else if(k==VK_F7) toggle();
        else if(k==VK_F8) show(pane==Pane::Automation?Pane::Notes:Pane::Automation);
        else if(k==VK_F9) show(pane==Pane::Mixer?Pane::Notes:Pane::Mixer);
        else if(k==VK_SPACE) play();
        else if((k==VK_DELETE || k==VK_BACK) && pane==Pane::Notes) erase();
        else if(k==VK_HOME) audio.stop();
        else if(k==VK_UP || k==VK_DOWN) scroll(k==VK_UP?1:-1);
    }
    int smoke() {
        testing=true;
        auto original=song;
        down(Piano+5*stepWidth+2,yAt(55)+3); motion(Piano+8*stepWidth+1,yAt(55)+3); finish();
        if(!focus() || focus()->length!=4*Step || focus()->pitch!=55) return 3;
        auto changed=song;
        undo(); if(song!=original) return 4;
        undo(true); if(song!=changed) return 5;
        saveSong(song,L"ayaori-smoke.ayaori");
        if(readSong(L"ayaori-smoke.ayaori")!=changed) return 6;
        writeWav(compile(song),L"ayaori-smoke.wav");
        undo(); status=L"Draw a note or drag it to move. Pull its right edge to resize. Right-click to erase.";
        auto capture=[&](const wchar_t* name) {
            Bitmap image(W,H,PixelFormat32bppARGB);
            { Graphics g(&image); sx=sy=1; paint(g); }
            CLSID png{0x557cf406,0x1a04,0x11d3,{0x9a,0x73,0x00,0x00,0xf8,0x1e,0xf3,0x2e}};
            return image.Save(name,&png,nullptr)==Ok;
        };
        if(!capture(L"ayaori-smoke.png")) return 7;
        auto click=[&](UINT msg,int x,int y) {
            SendMessageW(window,msg,0,MAKELPARAM(int(std::lround(x*sx)),int(std::lround(y*sy))));
        };
        SendMessageW(window,WM_KEYDOWN,VK_F7,0);
        if(!full || !capture(L"ayaori-smoke-piano.png")) return 11;
        SendMessageW(window,WM_KEYDOWN,VK_F7,0);
        click(WM_RBUTTONDOWN,650,28);
        if(song.automation.size()!=1 || pane!=Pane::Automation) return 12;
        click(WM_LBUTTONDBLCLK,465,360);
        if(song.value(Tempo,ClipTicks)!=80 || compile(song).frames!=20*Rate) return 13;
        auto edited=song;
        undo();if(song.value(Tempo,ClipTicks)!=120) return 14;
        undo(true);if(song!=edited) return 15;
        SendMessageW(window,WM_KEYDOWN,VK_F9,0);
        if(pane!=Pane::Mixer || !capture(L"ayaori-smoke-mixer.png")) return 16;
        click(WM_RBUTTONDOWN,792,457);
        click(WM_LBUTTONDBLCLK,465,420);
        if(song.value({Param::Gain,3},ClipTicks)!=30) return 17;
        click(WM_RBUTTONDOWN,152,126);
        click(WM_LBUTTONDBLCLK,465,480);
        if(song.value({Param::Mute,1},ClipTicks)!=1) return 18;
        saveSong(song,L"ayaori-smoke-automation.ayaori");
        auto loaded=readSong(L"ayaori-smoke-automation.ayaori");
        if(loaded!=song) return 19;
        writeWav(compile(loaded),L"ayaori-smoke-automation.wav");
        if(!capture(L"ayaori-smoke-automation.png")) return 20;
        return 0;
    }
};
LRESULT CALLBACK procedure(HWND window,UINT msg,WPARAM wp,LPARAM lp) {
    if(msg==WM_NCCREATE) {
        auto* app=static_cast<App*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
        app->window=window;
        SetWindowLongPtrW(window,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(app));
    }
    auto* a=reinterpret_cast<App*>(GetWindowLongPtrW(window,GWLP_USERDATA));
    if(!a) return DefWindowProcW(window,msg,wp,lp);
    float x=GET_X_LPARAM(lp)/a->sx, y=GET_Y_LPARAM(lp)/a->sy;
    switch(msg) {
    case WM_GETMINMAXINFO: reinterpret_cast<MINMAXINFO*>(lp)->ptMinTrackSize={960,652}; return 0;
    case WM_ERASEBKGND:return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps; HDC dc=BeginPaint(window,&ps); RECT r; GetClientRect(window,&r);
        if(r.right>0 && r.bottom>0) {
            a->sx=float(r.right)/W; a->sy=float(r.bottom)/H;
            Bitmap buffer(r.right,r.bottom,PixelFormat32bppPARGB);
            {Graphics g(&buffer); a->paint(g);}
            Graphics output(dc); output.DrawImage(&buffer,0,0,r.right,r.bottom);
        }
        EndPaint(window,&ps); return 0;
    }
    case WM_TIMER:
        if(a->exportWorker.valid() && a->exportWorker.wait_for(std::chrono::seconds(0))==std::future_status::ready) {
            a->status=a->exportWorker.get()?L"Export complete.":L"Export failed. Check the destination.";
        } else if(!a->audio.playing && a->lastFrame==a->audio.position.load() && !a->audio.failed) return 0;
        a->lastFrame=a->audio.position.load();
        break;
    case WM_LBUTTONDOWN:case WM_RBUTTONDOWN:case WM_LBUTTONDBLCLK:
        a->down(x,y,msg==WM_RBUTTONDOWN,msg==WM_LBUTTONDBLCLK);break;
    case WM_MOUSEMOVE:if(a->drag==Drag::none) return 0;a->motion(x,y);break;
    case WM_LBUTTONUP:a->finish();break;
    case WM_CAPTURECHANGED:case WM_CANCELMODE:a->finish(true);break;
    case WM_MOUSEWHEEL:if(a->drag==Drag::none) a->scroll(GET_WHEEL_DELTA_WPARAM(wp)>0?3:-3);break;
    case WM_KEYDOWN:if(!(lp&(1L<<30)))a->key(int(wp));break;
    case WM_CLOSE:a->finish(); if(a->discard())DestroyWindow(window); return 0;
    case WM_DESTROY:PostQuitMessage(0);return 0;
    default:return DefWindowProcW(window,msg,wp,lp);
    }
    InvalidateRect(window,nullptr,FALSE); return 0;
}
int run(HINSTANCE instance, int show, bool smoke) {
    App app;
    WNDCLASSW cls{}; cls.hInstance=instance; cls.lpszClassName=L"AyaoriEditor";
    cls.lpfnWndProc=procedure; cls.hCursor=LoadCursorW(nullptr,IDC_ARROW);
    cls.style=CS_HREDRAW|CS_VREDRAW|CS_DBLCLKS;
    if(!RegisterClassW(&cls)) return 8;
    RECT work{}; SystemParametersInfoW(SPI_GETWORKAREA,0,&work,0);
    int w=std::min(W+16,int(work.right-work.left)), h=std::min(H+40,int(work.bottom-work.top));
    auto window=CreateWindowExW(0,cls.lpszClassName,L"Ayaori",WS_OVERLAPPEDWINDOW,
        work.left+(work.right-work.left-w)/2,work.top+(work.bottom-work.top-h)/2,w,h,
        nullptr,nullptr,instance,&app);
    if(!window) return 9;
    app.init(!smoke);
    if(smoke) {int result=app.smoke(); DestroyWindow(window); return result;}
    SetTimer(window,1,33,nullptr); ShowWindow(window,show); UpdateWindow(window);
    MSG message{};
    while(GetMessageW(&message,nullptr,0,0)>0) { TranslateMessage(&message); DispatchMessageW(&message); }
    return int(message.wParam);
}
}
int WINAPI wWinMain(HINSTANCE instance,HINSTANCE,LPWSTR cmd,int show) {
    SetProcessDPIAware();
    GdiplusStartupInput input; ULONG_PTR token{};
    if(GdiplusStartup(&token,&input,nullptr)!=Ok) return 1;
    int result=10;
    try{ result=run(instance,show,wstring(cmd)==L"--smoke"); }
    catch(...) { if(wstring(cmd)!=L"--smoke") MessageBoxW(nullptr,L"Unable to start Ayaori.",L"Ayaori",MB_ICONERROR); }
    GdiplusShutdown(token); return result;
}
