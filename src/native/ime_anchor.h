#pragma once

#include <imm.h>
#pragma comment(lib,"imm32.lib")

namespace zizai {
// All anchors below are in the caller's screen coordinate space. Query only
// the focused control on this thread, never text, terminal contents or pixels.
inline bool controlBounds(HWND focus,RECT& box)noexcept{
    if(!focus||GetWindowThreadProcessId(focus,nullptr)!=GetCurrentThreadId()||
       !GetClientRect(focus,&box)||IsRectEmpty(&box))return false;
    MapWindowPoints(focus,nullptr,reinterpret_cast<POINT*>(&box),2);
    return true;
}
inline bool usableAnchor(RECT r,RECT bounds)noexcept{
    return r.left>=bounds.left&&r.left<bounds.right&&r.top>=bounds.top&&
           r.top<bounds.bottom&&r.bottom>r.top&&r.bottom<=bounds.bottom+2&&
           r.bottom-r.top<=256;
}
inline bool queryCharacter(HWND focus,RECT bounds,RECT& out,DWORD offset,RECT* document=nullptr)noexcept{
    IMECHARPOSITION cp{sizeof(cp),offset};
    // Synchronous on the owning thread only. cp must not survive this call.
    if(!SendMessageW(focus,WM_IME_REQUEST,IMR_QUERYCHARPOSITION,reinterpret_cast<LPARAM>(&cp))||
       GetFocus()!=focus||cp.dwSize!=sizeof(cp)||!cp.cLineHeight||cp.cLineHeight>256||
       !PtInRect(&bounds,cp.pt))return false;
    RECT r{cp.pt.x,cp.pt.y,cp.pt.x,cp.pt.y+LONG(cp.cLineHeight)};
    if(!usableAnchor(r,bounds))return false;
    if(document){
        RECT clipped{};
        if(IntersectRect(&clipped,&cp.rcDocument,&bounds)&&usableAnchor(r,clipped))
            *document=clipped;
    }
    out=r;return true;
}
inline bool immAnchor(HWND focus,RECT bounds,RECT& out)noexcept{
    auto im=ImmGetContext(focus);
    if(!im)return false;
    CANDIDATEFORM cand{};
    COMPOSITIONFORM comp{};
    LOGFONTW font{};
    bool candidate=ImmGetCandidateWindow(im,0,&cand)!=FALSE;
    bool composition=ImmGetCompositionWindow(im,&comp)!=FALSE;
    bool haveFont=ImmGetCompositionFontW(im,&font)!=FALSE;
    ImmReleaseContext(focus,im);
    if(GetFocus()!=focus)return false;
    auto dpi=GetDpiForWindow(focus);
    LONG height=haveFont&&font.lfHeight>=-128&&font.lfHeight<=128?std::abs(font.lfHeight):0;
    if(height<6)height=MulDiv(19,dpi?dpi:96,96);
    if(candidate&&(cand.dwStyle&(CFS_CANDIDATEPOS|CFS_EXCLUDE))){
        POINT pt=cand.ptCurrentPos;
        if((cand.dwStyle&CFS_EXCLUDE)&&!IsRectEmpty(&cand.rcArea))
            pt.y=cand.rcArea.bottom;
        if(ClientToScreen(focus,&pt)&&pt.y>bounds.top&&pt.y<=bounds.bottom&&
           pt.x>=bounds.left&&pt.x<bounds.right){
            out={pt.x,std::max(bounds.top,pt.y-height),pt.x,pt.y};
            return true;
        }
    }
    if(composition&&(comp.dwStyle&(CFS_POINT|CFS_FORCE_POSITION|CFS_RECT))){
        POINT pt=comp.ptCurrentPos;
        if(ClientToScreen(focus,&pt)&&PtInRect(&bounds,pt)){
            out={pt.x,pt.y,pt.x,std::min(bounds.bottom,pt.y+height)};
            return true;
        }
    }
    return false;
}

inline bool legacyAnchor(HWND focus,RECT& out,DWORD offset=0)noexcept{
    RECT bounds{};
    if(!focus||focus!=GetFocus()||!controlBounds(focus,bounds))return false;
    if(offset&&queryCharacter(focus,bounds,out,offset))return true;
    GUITHREADINFO info{sizeof(info)};
    if(GetGUIThreadInfo(GetCurrentThreadId(),&info)&&info.hwndCaret&&
       (info.hwndCaret==focus||IsChild(focus,info.hwndCaret))){
        RECT r=info.rcCaret;
        MapWindowPoints(info.hwndCaret,nullptr,reinterpret_cast<POINT*>(&r),2);
        if(usableAnchor(r,bounds)){out=r;return true;}
    }
    if(queryCharacter(focus,bounds,out,0))return true;
    return focus==GetFocus()&&immAnchor(focus,bounds,out);
}
}
