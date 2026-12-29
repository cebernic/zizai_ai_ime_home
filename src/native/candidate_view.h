#pragma once
namespace zizai {
inline constexpr int aiPageSize=4,pyPageSize=6;
using Choices=std::vector<std::wstring>;
struct CandidateView {
    struct Cell {RECT r;std::wstring text;COLORREF ink,fill;int index;bool plain;bool personal=false;};
    std::vector<Cell> cells;
    HFONT font=nullptr,badgeFont=nullptr;
    // One Settings button spans the visible rows. Keep the column width
    // stable as results arrive, independent of which list is active.
    RECT settingsButton{},logo{};
    HBITMAP marks[2]{};
    int dpi=0;
    CandidateView()=default;
    CandidateView(const CandidateView&)=delete;
    CandidateView& operator=(const CandidateView&)=delete;
    ~CandidateView(){release();}
    void release(){
        if(font)DeleteObject(font);
        if(badgeFont)DeleteObject(badgeFont);
        for(auto& mark:marks){if(mark)DeleteObject(mark);mark=nullptr;}
    }
    int px(int n)const{return MulDiv(n,dpi,96);}
    void scale(HWND hwnd){
        int now=GetDpiForWindow(hwnd);
        if(!now)now=96;
        if(dpi==now)return;
        dpi=now;
        release();
        font=CreateFontW(-px(16),0,0,0,FW_NORMAL,0,0,0,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Microsoft YaHei UI");
        badgeFont=CreateFontW(-px(12),0,0,0,FW_BOLD,0,0,0,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Segoe UI");
    }
    static constexpr COLORREF white=RGB(255,255,255),blue=RGB(33,93,219),gray=RGB(88,103,125),
                              ink=RGB(26,39,61),tint=RGB(233,241,255);
    bool settingsAt(POINT pt)const{return PtInRect(&settingsButton,pt)!=FALSE;}
    // Match the Georgia bold italic Z and #244bc3 tile in settings.html.
    // Downsample once per size and DPI to smooth the rounded corners.
    static HBITMAP makeMark(HDC dc,int side){
        int n=side*4;
        auto src=CreateCompatibleDC(dc),dest=CreateCompatibleDC(dc);
        auto large=CreateCompatibleBitmap(dc,n,n),tile=CreateCompatibleBitmap(dc,side,side);
        auto type=CreateFontW(-MulDiv(n,23,40),0,0,0,FW_BOLD,TRUE,0,0,DEFAULT_CHARSET,
                              0,0,ANTIALIASED_QUALITY,0,L"Georgia");
        bool ok=false;
        if(src&&dest&&large&&tile&&type){
            auto a=SelectObject(src,large),b=SelectObject(dest,tile);
            RECT box{0,0,n,n};
            FillRect(src,&box,(HBRUSH)GetStockObject(WHITE_BRUSH));
            SelectObject(src,GetStockObject(NULL_PEN));
            SelectObject(src,GetStockObject(DC_BRUSH));
            SetDCBrushColor(src,RGB(36,75,195));
            RoundRect(src,0,0,n,n,n*3/5,n*3/5);
            SelectObject(src,type);
            SetTextColor(src,white);SetBkMode(src,TRANSPARENT);
            DrawTextW(src,L"Z",1,&box,DT_CENTER|DT_VCENTER|DT_SINGLELINE|DT_NOPREFIX);
            SetStretchBltMode(dest,HALFTONE);SetBrushOrgEx(dest,0,0,nullptr);
            ok=StretchBlt(dest,0,0,side,side,src,0,0,n,n,SRCCOPY)!=FALSE;
            SelectObject(src,a);SelectObject(dest,b);
        }
        if(src)DeleteDC(src);
        if(dest)DeleteDC(dest);
        if(type)DeleteObject(type);
        if(large)DeleteObject(large);
        if(!ok&&tile){DeleteObject(tile);tile=nullptr;}
        return tile;
    }
    void layout(HWND hwnd,POINT point,const std::wstring& code,const Choices& ai,
                const Choices& base,bool plain,const std::wstring& status,int waiting,const std::wstring& nav,int userCount=0){
        scale(hwnd);
        MONITORINFO mi{sizeof(mi)};
        GetMonitorInfoW(MonitorFromPoint(point,MONITOR_DEFAULTTONEAREST),&mi);
        auto r=mi.rcWork;
        int maxWidth=std::max(1,int(r.right-r.left)-2*GetSystemMetrics(SM_CXBORDER)-px(8));
        int row=px(34),width=0;
        bool showPY=!base.empty()||(!code.empty()&&ai.empty());
        bool showAI=!ai.empty()||!status.empty()||!showPY;
        int rows=int(showAI)+int(showPY);
        int column=px(44),height=0;
        const int start=column+px(43);
        cells.clear();cells.reserve(20);
        auto measure=[&](const std::wstring& s){
            SIZE size{};
            HDC dc=GetDC(hwnd);
            auto old=SelectObject(dc,font);
            GetTextExtentPoint32W(dc,s.data(),int(s.size()),&size);
            SelectObject(dc,old);
            ReleaseDC(hwnd,dc);
            return size.cx;
        };
        for(int i=0;i<rows;i++){
            bool py=!showAI||i==1,active=py==plain;
            int y=height,x=start;
            cells.push_back({{column+px(8),y+px(7),column+px(36),y+px(27)},py?L"PY":L"AI",white,py?gray:blue,-1,py});
            auto label=[&](const std::wstring& s,int cap,COLORREF color){
                int w=std::min(int(measure(s))+px(12),cap);
                cells.push_back({{x,y,x+w,y+row},s,color,white,-2,py});x+=w;
            };
            if((py||!showPY)&&!code.empty()){label(code,maxWidth/4,blue);label(nav,px(118),gray);}
            auto& list=py?base:ai;
            if(!py&&!status.empty())label(status,maxWidth/2,gray);
            int count=std::min(int(list.size()),py?pyPageSize:aiPageSize);
            for(int n=0;n<count;n++){
                auto digit=std::to_wstring(n+1);
                auto s=(py&&!ai.empty()&&!plain?digit+digit:digit)+L". "+list[n];
                bool personal=py&&n<userCount;
                int w=measure(s)+px(personal?32:17);
                // Keep each numbered phrase together. Wrap at a candidate boundary
                // before resorting to an ellipsis for a single oversized phrase.
                const int right=maxWidth-px(9);
                if(x>start&&x+w>right){
                    width=std::max(width,x+px(6));
                    y+=row;x=start;
                }
                w=std::min(w,std::max(1,right-x));
                bool selected=active&&n==(waiting<0?0:waiting);
                cells.push_back({{x,y+px(3),x+w,y+row-px(3)},s,
                    selected?white:ink,selected?blue:(active||n==waiting?tint:white),n,py,personal});
                x+=w+px(3);
            }
            width=std::max(width,x+px(6));
            height=y+row;
        }
        settingsButton={0,0,column,height};
        int side=px(height==row?26:32);
        int left=(column-side)/2,top=(height-side)/2;
        logo={left,top,left+side,top+side};
        width=std::min(width,maxWidth);
        RECT box={0,0,width,height};
        AdjustWindowRectEx(&box,WS_POPUP|WS_BORDER,FALSE,WS_EX_TOOLWINDOW|WS_EX_NOACTIVATE);
        width=std::min(int(r.right-r.left),int(box.right-box.left));height=box.bottom-box.top;
        move(hwnd,point,r,width,height);
        InvalidateRect(hwnd,nullptr,FALSE);
    }
    void move(HWND hwnd,POINT point){
        MONITORINFO mi{sizeof(mi)};
        RECT box{};
        if(!GetMonitorInfoW(MonitorFromPoint(point,MONITOR_DEFAULTTONEAREST),&mi)||!GetWindowRect(hwnd,&box))return;
        move(hwnd,point,mi.rcWork,std::min(box.right-box.left,mi.rcWork.right-mi.rcWork.left),box.bottom-box.top);
    }
    void move(HWND hwnd,POINT point,RECT r,int width,int height){
        LONG y=point.y+height>r.bottom?point.y-height-px(26):point.y;
        SetWindowPos(hwnd,HWND_TOPMOST,std::clamp(point.x,r.left,r.right-width),std::max(r.top,y),
                     width,height,SWP_NOACTIVATE|SWP_SHOWWINDOW);
    }
    void draw(HDC mem,RECT r) noexcept {
        FillRect(mem,&r,(HBRUSH)GetStockObject(WHITE_BRUSH));
        if(!IsRectEmpty(&logo)){
            int side=logo.right-logo.left;
            auto& mark=marks[settingsButton.bottom>px(34)];
            if(!mark)mark=makeMark(mem,side);
            if(mark){
                auto src=CreateCompatibleDC(mem);
                auto saved=SelectObject(src,mark);
                BitBlt(mem,logo.left,logo.top,side,side,src,0,0,SRCCOPY);
                SelectObject(src,saved);DeleteDC(src);
            }
            int inset=settingsButton.bottom>px(34)?px(10):px(6);
            RECT rule{settingsButton.right,inset,settingsButton.right+px(1),settingsButton.bottom-inset};
            SetDCBrushColor(mem,RGB(222,229,240));
            FillRect(mem,&rule,(HBRUSH)GetStockObject(DC_BRUSH));
        }
        SetBkMode(mem,TRANSPARENT);
        auto pen=SelectObject(mem,GetStockObject(NULL_PEN));
        auto brush=SelectObject(mem,GetStockObject(DC_BRUSH));
        auto prev=SelectObject(mem,font);
        for(auto& c:cells){
            auto b=c.r;
            if(c.fill!=white){
                SetDCBrushColor(mem,c.fill);
                RoundRect(mem,b.left,b.top,b.right,b.bottom,px(8),px(8));
            }
            SelectObject(mem,c.index==-1?badgeFont:font);
            SetTextColor(mem,c.ink);
            if(c.personal&&b.right-b.left>=px(30)){
                int x=b.right-px(12),y=(b.top+b.bottom)/2;
                SetDCBrushColor(mem,c.ink);
                Ellipse(mem,x-px(3),y-px(7),x+px(4),y);
                RoundRect(mem,x-px(5),y+px(1),x+px(6),y+px(7),px(5),px(5));
                b.right-=px(15);
            }
            DrawTextW(mem,c.text.c_str(),-1,&b,DT_SINGLELINE|DT_CENTER|DT_VCENTER|DT_NOPREFIX|DT_END_ELLIPSIS);
        }
        SelectObject(mem,prev);SelectObject(mem,brush);SelectObject(mem,pen);
    }
    void paint(HWND hwnd) noexcept {
        PAINTSTRUCT ps{};HDC dc=BeginPaint(hwnd,&ps);
        RECT r{};GetClientRect(hwnd,&r);
        HDC mem=CreateCompatibleDC(dc);
        auto bmp=CreateCompatibleBitmap(dc,r.right,r.bottom);
        auto old=SelectObject(mem,bmp);
        draw(mem,r);
        BitBlt(dc,0,0,r.right,r.bottom,mem,0,0,SRCCOPY);
        SelectObject(mem,old);
        DeleteObject(bmp);DeleteDC(mem);EndPaint(hwnd,&ps);
    }
};
}
