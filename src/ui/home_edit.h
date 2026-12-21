#pragma once
#include <windows.h>
#include <string>
#include "home_layout.h"

// A real Unicode edit control owns the caret, clipboard, selection, undo and IME.
// Create it only when the user searches. Do not poll characters as game keys.
class LibrarySearch {
    HWND edit = nullptr;
    HFONT font = nullptr;
    int pixelSize = 0;
public:
    ~LibrarySearch() {
        if (IsWindow(edit)) DestroyWindow(edit);
        if (font) DeleteObject(font);
    }
    bool Owns(HWND hwnd) const { return edit && hwnd == edit; }
    std::string Text() const {
        wchar_t w[129] = {};
        int n = GetWindowTextW(edit, w, 129);
        char u[513] = {};
        int count = WideCharToMultiByte(CP_UTF8,0,w,n,u,512,nullptr,nullptr);
        return std::string(u, count);
    }
    void Resize() {
        if (!edit) return;
        RECT rc{};
        GetClientRect(GetParent(edit),&rc);
        if (rc.right<=0 || rc.bottom<=0) return;
        const int width=HomeLayout::Width(rc.right,rc.bottom);
        const auto r=HomeLayout(width).EditBox();
        const int px=MulDiv(14,rc.bottom,768);
        if (pixelSize!=px) {
            HFONT next=CreateFontW(-px,0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,
                                    OUT_TT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,
                                    L"Microsoft YaHei UI");
            if (next) {
                SendMessageW(edit,WM_SETFONT,(WPARAM)next,FALSE);
                if (font) DeleteObject(font);
                font=next;
                pixelSize=px;
            }
        }
        MoveWindow(edit, MulDiv(r.x,rc.right,width), MulDiv(r.y+1,rc.bottom,768),
                   MulDiv(r.w,rc.right,width), MulDiv(r.h-1,rc.bottom,768), TRUE);
    }
    bool Open(HWND parent, const std::string& query) {
        if (!edit) {
            edit=CreateWindowExW(0,L"EDIT",L"",WS_CHILD|ES_AUTOHSCROLL,0,0,1,1,
                                 parent,nullptr,GetModuleHandleW(nullptr),nullptr);
            if (!edit) return false;
            SendMessageW(edit,EM_SETLIMITTEXT,128,0);
            SendMessageW(edit,EM_SETMARGINS,EC_LEFTMARGIN|EC_RIGHTMARGIN,0);
        }
        wchar_t buf[129]={};
        MultiByteToWideChar(CP_UTF8,0,query.c_str(),-1,buf,129);
        SetWindowTextW(edit,buf);
        Resize();
        ShowWindow(edit,SW_SHOWNA);
        SetFocus(edit);
        SendMessageW(edit,EM_SETSEL,0,-1);
        return true;
    }
    void Hide() {
        if (!edit) return;
        if (GetFocus()==edit) SetFocus(GetParent(edit));
        ShowWindow(edit,SW_HIDE);
    }
};
