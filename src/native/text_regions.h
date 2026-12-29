#pragma once
#include <cmath>
#include <numeric>
#include <imm.h>

namespace zizai {
inline bool editControl(HWND hwnd){
    wchar_t name[128]{};
    if(!GetClassNameW(hwnd,name,128))return false;
    auto standard=[](const wchar_t* s){
        return !_wcsicmp(s,L"Edit")||!_wcsnicmp(s,L"RichEdit",8);
    };
    if(standard(name))return true;
    // WinForms superclasses include a generated suffix and a version.
    if(!_wcsnicmp(name,L"WindowsForms",12)){
        auto part=wcschr(name,L'.');
        if(part&&(!_wcsnicmp(part,L".EDIT.",6)||!_wcsnicmp(part,L".RichEdit",9)))return true;
    }
    return RealGetWindowClassW(hwnd,name,128)&&standard(name);
}

inline bool scintillaControl(HWND hwnd){
    wchar_t name[64]{};
    return hwnd&&GetClassNameW(hwnd,name,64)&&!_wcsicmp(name,L"Scintilla");
}

// Scintilla positions are byte offsets. Ask the control for character
// boundaries before reading a small range, even in a multi-GB document.
// SCI_GETTEXTRANGEFULL takes a pointer, so never dispatch it to another
// process or thread. Call on the owning GUI thread outside the TSF lock.
inline bool readScintilla(HWND hwnd,std::wstring& left,std::wstring& right,bool* excluded=nullptr){
    DWORD pid=0;
    if(!hwnd||GetWindowThreadProcessId(hwnd,&pid)!=GetCurrentThreadId()||
       pid!=GetCurrentProcessId()||!scintillaControl(hwnd))return false;
    constexpr UINT getLength=2006,getPos=2008,getAnchor=2009,getCodePage=2137,
                   getReadOnly=2140,getSelections=2570,positionRelative=2670,getTextRangeFull=2039;
    auto send=[&](UINT msg,WPARAM w=0,LPARAM l=0){return SendMessageW(hwnd,msg,w,l);};
    const auto selections=send(getSelections);
    if(send(getReadOnly)||selections>1){
        if(excluded)*excluded=true;
        return false;
    }
    if(selections!=1)return false;
    const auto cp=send(getCodePage);
    if(cp!=CP_UTF8&&cp!=932&&cp!=936&&cp!=949&&cp!=950&&cp!=1361)return false;
    const auto pos=send(getPos),length=send(getLength);
    if(pos<0||pos>length)return false;
    if(send(getAnchor)!=pos){
        if(excluded)*excluded=true;
        return false;
    }
    constexpr intptr_t back=4096,ahead=2048;
    const auto start=pos<=back?0:send(positionRelative,pos,-back);
    auto end=length-pos<=ahead?length:send(positionRelative,pos,ahead);
    // Notepad4 returns zero when a forward move crosses the document end.
    if(end==0&&length>pos)end=length;
    if(start<0||start>pos||end<pos||end>length||pos-start>4*back||end-pos>4*ahead)return false;
    char bytes[4*(back+ahead)+1]{};
    struct Range {intptr_t first,last;char* text;} range{start,end,bytes};
    if(end!=start&&send(getTextRangeFull,0,reinterpret_cast<LPARAM>(&range))!=end-start)return false;
    auto decode=[&](intptr_t first,intptr_t last,std::wstring& out){
        if(first==last)return true;
        out.resize(size_t(last-first));
        int n=MultiByteToWideChar(UINT(cp),MB_ERR_INVALID_CHARS,bytes+(first-start),
                                  int(last-first),out.data(),int(out.size()));
        out.resize(n);
        return n!=0;
    };
    std::wstring before,after;
    if(!decode(start,pos,before)||!decode(pos,end,after))return false;
    left=std::move(before);right=std::move(after);
    return true;
}

// Only standard Edit messages, only inside the host. Cross-thread requests
// are bounded and always run outside the TSF edit lock.
inline bool readEditControl(HWND hwnd,std::wstring& left,std::wstring& right,bool& blocked){
    DWORD pid=0;
    if(!GetWindowThreadProcessId(hwnd,&pid)||pid!=GetCurrentProcessId()||!editControl(hwnd))return false;
    auto style=GetWindowLongPtrW(hwnd,GWL_STYLE);
    if(style&ES_PASSWORD){blocked=true;return false;}
    if(style&ES_READONLY){blocked=true;return false;}
    DWORD_PTR result=0;
    auto send=[&](UINT msg,WPARAM w=0,LPARAM l=0){
        return SendMessageTimeoutW(hwnd,msg,w,l,SMTO_ABORTIFHUNG|SMTO_BLOCK|SMTO_ERRORONEXIT,60,&result)!=0;
    };
    if(!send(EM_GETPASSWORDCHAR)||result){blocked=true;return false;}
    if(!send(WM_GETTEXTLENGTH)||result>65535)return false;
    std::vector<wchar_t> text(result+1);
    DWORD start=MAXDWORD,end=MAXDWORD;
    if(!send(EM_GETSEL,reinterpret_cast<WPARAM>(&start),reinterpret_cast<LPARAM>(&end))||
       !send(WM_GETTEXT,text.size(),reinterpret_cast<LPARAM>(text.data()))||
       start>end||end>result||result>=text.size())return false;
    auto n=std::min<DWORD>(start,8192);
    left.assign(text.data()+start-n,n);
    right.assign(text.data()+end,std::min<size_t>(1024,result-end));
    return true;
}

// WM_IME_REQUEST is the host's own IME interface. It can provide a paragraph
// even when the focused HWND does not implement the Edit control protocol.
inline bool splitDocumentFeed(const RECONVERTSTRING& feed,size_t capacity,
                              std::wstring& left,std::wstring& right){
    const size_t offset=feed.dwStrOffset,bytes=feed.dwSize;
    if(feed.dwVersion||bytes>capacity||offset<sizeof(feed)||offset>bytes||
       offset%sizeof(wchar_t)||feed.dwCompStrOffset%sizeof(wchar_t)||
       feed.dwStrLen>(bytes-offset)/sizeof(wchar_t))return false;
    const size_t pos=feed.dwCompStrOffset/sizeof(wchar_t);
    if(pos>feed.dwStrLen||feed.dwCompStrLen>feed.dwStrLen-pos)return false;
    const size_t end=pos+feed.dwCompStrLen;
    auto str=reinterpret_cast<const wchar_t*>(reinterpret_cast<const BYTE*>(&feed)+offset);
    size_t first=pos>8192?pos-8192:0,last=std::min<size_t>(feed.dwStrLen,end+1024);
    if(first<pos&&IS_LOW_SURROGATE(str[first]))++first;
    if(last>end&&IS_HIGH_SURROGATE(str[last-1]))--last;
    left.assign(str+first,pos-first);
    right.assign(str+end,last-end);
    return true;
}

inline bool readDocumentFeed(HWND hwnd,std::wstring& left,std::wstring& right){
    // Two synchronous messages on the owning thread. No pointer is ever
    // passed to a different thread, retained by a timeout or sent globally.
    if(!hwnd||GetFocus()!=hwnd||GetWindowThreadProcessId(hwnd,nullptr)!=GetCurrentThreadId()||
       !IsWindowUnicode(hwnd)||GetAncestor(hwnd,GA_ROOT)!=GetForegroundWindow())return false;
    const auto bytes=SendMessageW(hwnd,WM_IME_REQUEST,IMR_DOCUMENTFEED,0);
    if(bytes<LRESULT(sizeof(RECONVERTSTRING))||bytes>65536||GetFocus()!=hwnd||
       GetWindowThreadProcessId(hwnd,nullptr)!=GetCurrentThreadId()||
       GetAncestor(hwnd,GA_ROOT)!=GetForegroundWindow())return false;
    std::vector<DWORD> buffer((bytes+sizeof(DWORD)-1)/sizeof(DWORD));
    auto feed=reinterpret_cast<RECONVERTSTRING*>(buffer.data());
    feed->dwSize=DWORD(bytes);
    auto used=SendMessageW(hwnd,WM_IME_REQUEST,IMR_DOCUMENTFEED,reinterpret_cast<LPARAM>(feed));
    return used>0&&used<=bytes&&splitDocumentFeed(*feed,size_t(bytes),left,right);
}
}
