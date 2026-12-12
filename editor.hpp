// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "automation_dialog.h"
#include "engine.hpp"
#include <algorithm>
#include <string>
#include <windows.h>

namespace ayaori {
// One transactional editor for all targets. Only IDOK publishes to History.
struct AutomationEditor {
    Automation draft;
    std::wstring title;
    bool test=false, loading=false, dirty=false;
    int index=0;
    HWND dialog=nullptr;
    using text=std::wstring;
    void hint(const wchar_t* message) {SetDlgItemTextW(dialog,ID_HINT,message);}
    void load(int i) {
        if(i<0 || i>=int(draft.keys.size())) return;
        loading=true;
        index=i;
        auto& k=draft.keys[i];
        SetDlgItemInt(dialog,ID_BAR,k.tick/(4*PPQ)+1,FALSE);
        SetDlgItemInt(dialog,ID_BEAT,(k.tick/PPQ)%4+1,FALSE);
        SetDlgItemInt(dialog,ID_TICK,k.tick%PPQ,FALSE);
        SetDlgItemInt(dialog,ID_VALUE,k.value,FALSE);
        SendDlgItemMessageW(dialog,ID_MODE,CB_SETCURSEL,k.hold,0);
        EnableWindow(GetDlgItem(dialog,ID_REMOVE),i>0 && i+1<int(draft.keys.size()));
        hint(L"To insert a point, type its position and value, then Add point. Update edits the selected point. Apply saves the whole clip.");
        dirty=false; loading=false;
    }
    void list(int selection) {
        SendDlgItemMessageW(dialog,ID_POINTS,LB_RESETCONTENT,0,0);
        for(auto& k:draft.keys) {
            text line=std::to_wstring(k.tick/(4*PPQ)+1)+L":"+std::to_wstring((k.tick/PPQ)%4+1)+
                L":"+std::to_wstring(k.tick%PPQ)+L"     /     "+std::to_wstring(k.value)+L"     /     "+
                (k.tick==SongTicks?L"End":k.hold?L"Hold":L"Linear");
            SendDlgItemMessageW(dialog,ID_POINTS,LB_ADDSTRING,0,reinterpret_cast<LPARAM>(line.c_str()));
        }
        SendDlgItemMessageW(dialog,ID_POINTS,LB_SETCURSEL,selection,0);
        load(selection);
    }
    bool write(bool insert) {
        auto number=[&](int id) {
            BOOL ok=FALSE;
            UINT x=GetDlgItemInt(dialog,id,&ok,FALSE);
            return ok && x<=9999?int(x):-1;
        };
        int bar=number(ID_BAR),beat=number(ID_BEAT),part=number(ID_TICK),value=number(ID_VALUE);
        const auto* d=describe(draft.target);
        int tick=((bar-1)*4+beat-1)*PPQ+part;
        if(bar<1 || beat<1 || beat>4 || part<0 || part>=PPQ || tick>SongTicks ||
           value<d->min || value>d->max) {
            hint(L"Check range. Time runs from 1:1:0 to 9:1:0. Each beat has ticks 0 through 959.");return false;
        }
        auto keys=draft.keys;
        if(!insert) keys.erase(keys.begin()+index);
        auto it=std::lower_bound(keys.begin(),keys.end(),tick,[](const Key& k,int tick){return k.tick<tick;});
        int selected=int(it-keys.begin());
        bool hold=SendDlgItemMessageW(dialog,ID_MODE,CB_GETCURSEL,0,0)==1;
        keys.insert(it,Key{tick,value,d->stepped || hold});
        Automation next{draft.id,draft.target,std::move(keys)};
        if(!next.valid()) {
            hint(L"Keep both endpoints at their original times. Each time can have one point. Maximum 256 points.");return false;
        }
        draft=std::move(next); list(selected); return true;
    }
    void init() {
        SetWindowTextW(dialog,title.c_str());
        auto* d=describe(draft.target);
        text label=text(d->name)+L"    "+std::to_wstring(d->min)+L" - "+std::to_wstring(d->max);
        SetDlgItemTextW(dialog,ID_LIMITS,label.c_str());
        for (auto item:{L"Linear",L"Hold"})
            SendDlgItemMessageW(dialog,ID_MODE,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(item));
        EnableWindow(GetDlgItem(dialog,ID_MODE),!d->stepped);
        list(0);
        if(test) PostMessageW(dialog,WM_APP+10,0,0);
    }
    INT_PTR command(int id,int event) {
        switch(id) {
        case IDCANCEL: EndDialog(dialog,IDCANCEL); break;
        case IDOK: if(!dirty || write(false)) EndDialog(dialog,IDOK); break;
        case ID_ADD: write(true); break;
        case ID_UPDATE: write(false); break;
        case ID_POINTS:
            if(event==LBN_SELCHANGE) {
                int next=int(SendDlgItemMessageW(dialog,ID_POINTS,LB_GETCURSEL,0,0));
                if(dirty) {
                    SendDlgItemMessageW(dialog,ID_POINTS,LB_SETCURSEL,index,0);
                    hint(L"Update this point or add it before changing selection. Cancel discards the whole edit.");
                } else load(next);
            }
            break;
        case ID_REMOVE:
            if(index>0 && index+1<int(draft.keys.size())) {
                draft.keys.erase(draft.keys.begin()+index); list(index-1);
            }
            break;
        default: if(!loading && (event==EN_CHANGE || (id==ID_MODE && event==CBN_SELCHANGE))) dirty=true;
        }
        return TRUE;
    }
    static INT_PTR CALLBACK procedure(HWND h,UINT msg,WPARAM wp,LPARAM lp) {
        auto* e=reinterpret_cast<AutomationEditor*>(GetWindowLongPtrW(h,DWLP_USER));
        if(msg==WM_INITDIALOG) {
            e=reinterpret_cast<AutomationEditor*>(lp); e->dialog=h;
            SetWindowLongPtrW(h,DWLP_USER,lp); e->init(); return TRUE;
        }
        if(!e) return FALSE;
        if(msg==WM_COMMAND) return e->command(LOWORD(wp),HIWORD(wp));
        if(msg==WM_CLOSE) {EndDialog(h,IDCANCEL);return TRUE;}
        if(msg==WM_APP+10 && e->test) {
            // Drive the real controls and notifications, not a second model path.
            SendDlgItemMessageW(h,ID_MODE,CB_SETCURSEL,1,0);
            SendMessageW(h,WM_COMMAND,MAKEWPARAM(ID_UPDATE,BN_CLICKED),0);
            SetDlgItemInt(h,ID_BAR,5,FALSE);
            int value=e->draft.target==Tempo?80:e->draft.target.param==Param::Gain?30:1;
            SetDlgItemInt(h,ID_VALUE,value,FALSE);
            SendMessageW(h,WM_COMMAND,MAKEWPARAM(ID_ADD,BN_CLICKED),0);
            if(e->draft.keys.size()!=3) EndDialog(h,IDCANCEL);
            else SendMessageW(h,WM_COMMAND,MAKEWPARAM(IDOK,BN_CLICKED),0);
            return TRUE;
        }
        return FALSE;
    }
    bool open(HWND owner) {
        return DialogBoxParamW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(ID_EDITOR),
                               owner,procedure,reinterpret_cast<LPARAM>(this))==IDOK;
    }
};
}
