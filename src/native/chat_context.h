#pragma once
#include <UIAutomation.h>
#include <winrt/Windows.Globalization.h>
#include <winrt/Windows.Graphics.Imaging.h>
#include <winrt/Windows.Media.Ocr.h>
#include <winrt/Windows.Storage.Streams.h>
#include "window_history.h"
#include "draft_layout.h"
#include "window_frame.h"

namespace zizai {
namespace imaging=winrt::Windows::Graphics::Imaging;
namespace ocr=winrt::Windows::Media::Ocr;

inline int hanCount(const std::wstring& text){
    return int(std::count_if(text.begin(),text.end(),[](wchar_t c){return c>=0x3400&&c<=0x9fff;}));
}

}
#include "text_regions.h"
namespace zizai {
// Explicit user privacy opt-outs only. No executable selects a capture route.
inline bool ocrAllowed(){
    wchar_t path[32768]{};
    if(!GetModuleFileNameW(nullptr,path,32768))return false;
    auto name=wcsrchr(path,L'\\');
    DWORD enabled=0,size=sizeof(enabled);
    return name&&(RegGetValueW(HKEY_CURRENT_USER,L"Software\\ZiZAI\\OCR",name+1,
        RRF_RT_REG_DWORD,nullptr,&enabled,&size)!=ERROR_SUCCESS||enabled!=0);
}

inline void normalizeCaret(RECT& caret,std::wstring& text){
    // Some custom text stores expose just an embedded object or a cursor marker.
    if(text.find_first_not_of(L" \r\n\t\uFFFC\u200B\uFEFF")==std::wstring::npos)text.clear();
    if(caret.bottom>caret.top)return;
    GUITHREADINFO info{sizeof(info)};
    if(GetGUIThreadInfo(GetCurrentThreadId(),&info)&&info.hwndCaret&&info.hwndCaret==info.hwndFocus&&
       info.rcCaret.bottom>info.rcCaret.top&&GetAncestor(info.hwndCaret,GA_ROOT)==GetForegroundWindow()){
        caret=info.rcCaret;
        MapWindowPoints(info.hwndCaret,nullptr,reinterpret_cast<POINT*>(&caret),2);
    }else if(caret.left||caret.top){
        // A point extent is still a text-service anchor, unlike the mouse.
        auto dpi=GetDpiForWindow(GetFocus());
        caret.top=caret.bottom-MulDiv(26,dpi?dpi:96,96);
    }
}

struct ChatText {
    std::wstring edit,source,notice;
    Provider provider=Provider::Unknown;
    bool blocked=false;
    RECT editor{};
    CaretLine line;
    std::wstring after;
    DraftLayout layout;
    bool recovered=false;
    bool retryCapture=false,offerCapture=false;
    bool nativeText=false,skipFallback=false;
    int elapsed=0;
    RECT uiaCaret{};
};

// Isolate only the continuous line immediately preceding the caret.
inline std::wstring readLine(ocr::OcrEngine const& engine,const BYTE* src,int stride,CaretLine line){
    using winrt::Windows::Storage::Streams::Buffer;
    if(!line)return {};
    int pad=std::max(16,line.height());
    // Estimate the CJK advance from the ink height. Small spaces between
    // cells prevent adjacent radicals merging in the recognizer.
    auto cuts=cellCuts(src,stride,line);
    int columns=int(cuts.size())+1;
    int space=std::clamp(line.height()/8,1,4);
    int width=line.width()+2*pad+(columns-1)*space,height=line.height()+2*pad;
    if(width>int(ocr::OcrEngine::MaxImageDimension()))return {};
    Buffer gray(width*height*4);
    gray.Length(gray.Capacity());
    auto dst=gray.data();
    memset(dst,255,gray.Length());
    for(int y=0;y<line.height();y++){
        int cell=0;
        for(int x=0;x<line.width();x++){
            if(cell<columns-1&&x>=cuts[cell])++cell;
            int v=intensity(src+4*((line.top+y)*stride+x+line.left));
            int lum=line.background<128?255-v:v;
            auto p=dst+4*((pad+y)*width+pad+x+space*cell);
            p[0]=p[1]=p[2]=BYTE(std::clamp((lum-128)*5/4+128,0,255));
        }
    }
    auto cropped=imaging::SoftwareBitmap::CreateCopyFromBuffer(gray,imaging::BitmapPixelFormat::Bgra8,width,height,imaging::BitmapAlphaMode::Ignore);
    std::wstring text;
    auto result=engine.RecognizeAsync(cropped).get();
    for(auto const& row:result.Lines())for(auto const& word:row.Words())text+=word.Text().c_str();
    return text;
}

inline void recognizeChat(imaging::SoftwareBitmap const& bitmap,RECT caret,ChatText& out,int em=18,int chatLeft=0,RECT editor={},RECT popup={}){
    using winrt::Windows::Globalization::Language;
    using winrt::Windows::Storage::Streams::Buffer;
    auto engine=ocr::OcrEngine::TryCreateFromLanguage(Language(L"zh-Hans-CN"));
    if(!engine){out.notice=L"未安装中文 OCR";return;}
    int w=bitmap.PixelWidth(),h=bitmap.PixelHeight();
    Buffer raw(w*h*4);
    bitmap.CopyToBuffer(raw);
    auto pixels=raw.data();
    RECT clip{},area{0,0,w,h};
    if(IntersectRect(&clip,&popup,&area)){
        for(int j=clip.top;j<clip.bottom;j++)
            memset(pixels+4*(j*w+clip.left),0,4*(clip.right-clip.left));
    }
    out.layout=draftLayout(pixels,w,h,caret,em,chatLeft,editor);
    auto box=out.layout.box;
    out.recovered=visibleCaret(pixels,w,h,caret,box,em);
    out.line=locateLine(pixels,w,h,caret,em);
    auto& left=out.line;
    if(left&&out.layout.bounded){
        if(left.top<box.top)left={};
        else left.left=std::max<int>(left.left,box.left);
    }
    auto right=rightOfCaret(pixels,w,h,caret,em,box);
    // A blank row must not inherit the previous baseline as its own.
    if(left&&left.bottom<=caret.top)left={};
    if(right&&right.bottom<=caret.top)right={};
    if(!left&&!right&&findDraftRow(pixels,w,h,caret,out.layout,em,left,right))out.recovered=true;
    // If a blinking insertion bar remains at the far end of a captured
    // run, it can be taller than the adjacent glyphs. Use the baseline
    // established on the other side for a continuous line.
    if(left&&right&&(right.bottom<=left.top||left.bottom<=right.top)){
        if(left.bottom>right.bottom)right={};else left={};
    }
    int rowTop=left?left.top:right?right.top:std::max<int>(0,caret.top);
    int rowEnd=left?left.bottom:right?right.bottom:caret.bottom;
    std::wstring local,following;
    if(left&&right&&right.left-left.right<em/2){
        // Read a continuous line once. Map a uniform Han run by its measured
        // advance. For mixed widths use the actual visual split instead.
        CaretLine both{left.left,std::max(left.top,right.top),right.right,std::min(left.bottom,right.bottom),left.background};
        if(both.height()>=em/2&&both.right<w){
            int x=both.right;
            while(x>both.left+1&&both.right-x<em/3&&both.top>0&&both.bottom<h&&
                  std::abs(intensity(pixels+4*((both.top-1)*w+x-1))-both.background)>38&&
                  std::abs(intensity(pixels+4*(both.bottom*w+x-1))-both.background)>38)--x;
            both.right=x;
        }
        auto line=readLine(engine,pixels,w,both);
        if(!line.empty()&&hanCount(line)==int(line.size())&&
           std::abs(double(both.width())/line.size()-both.height())<both.height()*.3){
            auto cut=std::clamp<int>(int(std::round(double(caret.left-both.left)*line.size()/both.width())),0,int(line.size()));
            local=line.substr(0,cut);following=line.substr(cut);
        }
    }
    if(local.empty()&&following.empty()){
        local=readLine(engine,pixels,w,left);
        following=readLine(engine,pixels,w,right);
    }
    // OCR only the verified editor. Lower visual rows are never appended
    // to the suffix. Preserve actual gaps so adjacency isn't invented.
    // Measure a space from the local CJK advance. Include the glyph's
    // normal side bearing, but do not bridge a large gap or another column.
    int advance=left?left.height():right?right.height():em;
    if(left&&!local.empty()&&hanCount(local)==int(local.size()))
        advance=std::clamp(left.width()/int(local.size()),em/2,2*em);
    if(right&&right.left-caret.left>advance+std::max(2,advance/4))following.clear();
    if(out.layout.bounded&&box.top<rowTop-2){
        auto rows=draftRows(pixels,w,{box.left,box.top,box.right,rowTop-2},em);
        std::wstring prior;
        for(const auto& row:rows){
            auto text=readLine(engine,pixels,w,row);
            if(!text.empty()){prior+=text;prior+=L'\n';}
        }
        if(!prior.empty())local=prior+local;
    }
    out.edit=std::move(local);out.after=std::move(following);
    if(!out.edit.empty()||!out.after.empty()){
        out.source=L"OCR";out.provider=Provider::OCR;
    }else out.notice=left||right?L"已定位文字行，OCR 未读到正文":
            out.layout.bounded?L"输入区未检测到文字行":L"未识别输入区边界";
}

// Only accessed by the serialized capture worker. The owner replaces this
// state on focus changes, so a late frame cannot populate another session.
struct WindowLayout {
    CaptureDevice gpu;
};
struct ChatTarget {
    std::shared_ptr<WindowLayout> layout;
    bool allowOCR=false,manualCapture=false;
    Provider preferred=Provider::Unknown;
    RECT document{};
    int emHint=0;
    bool rowOnly=false;
    HWND root{},focus{};
    HWND popup{};
    DPI_AWARENESS_CONTEXT dpiContext{};
    DWORD thread{};
    RECT caret{},bounds{};
    bool current()const{
        if(!root||root!=GetForegroundWindow()||IsIconic(root)||!IsWindowVisible(root))return false;
        GUITHREADINFO info{sizeof(info)};
        DWORD pid=0;
        if(GetWindowThreadProcessId(focus,&pid)!=thread||pid!=GetCurrentProcessId()||
           !GetGUIThreadInfo(thread,&info)||info.hwndFocus!=focus||GetAncestor(focus,GA_ROOT)!=root)return false;
        RECT now{};
        return GetWindowRect(root,&now)&&EqualRect(&bounds,&now);
    }
    static ChatTarget fromCaret(RECT r,std::wstring* notice=nullptr){
        ChatTarget t;
        t.allowOCR=ocrAllowed();
        t.thread=GetCurrentThreadId();
        GUITHREADINFO info{sizeof(info)};
        if(!GetGUIThreadInfo(t.thread,&info)||!info.hwndFocus||info.hwndFocus!=GetFocus())return {};
        t.focus=info.hwndFocus;
        if(editControl(t.focus)&&(GetWindowLongPtrW(t.focus,GWL_STYLE)&(ES_PASSWORD|ES_READONLY)))
            return {};
        t.dpiContext=GetThreadDpiAwarenessContext();
        t.root=GetAncestor(t.focus,GA_ROOT);t.caret=r;
        if(!t.root||!GetWindowRect(t.root,&t.bounds)||!t.current()){
            if(notice)*notice=L"未定位输入焦点";return {};
        }
        return t;
    }
    // Only the focused editor in this host. Never use ValuePattern's
    // entire text as a substitute for text before a selection.
    void readUIA(ChatText& out,bool geometryOnly=false)const{
        winrt::com_ptr<IUIAutomation2> u;
        if(FAILED(CoCreateInstance(__uuidof(CUIAutomation8),nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(u.put()))))return;
        u->put_ConnectionTimeout(150);u->put_TransactionTimeout(150);
        winrt::com_ptr<IUIAutomationElement> el;
        int pid=0;
        if(!current()||FAILED(u->GetFocusedElement(el.put()))||!el)return;
        if(FAILED(el->get_CurrentProcessId(&pid))||DWORD(pid)!=GetCurrentProcessId()){
            out.skipFallback=true;return;
        }
        BOOL secret=FALSE;
        if(FAILED(el->get_CurrentIsPassword(&secret))){out.skipFallback=true;return;}
        if(secret){out.blocked=true;return;}
        RECT rect{};POINT mid{caret.left,(caret.top+caret.bottom)/2};
        bool bounded=SUCCEEDED(el->get_CurrentBoundingRectangle(&rect))&&!IsRectEmpty(&rect);
        if(bounded&&caret.bottom>caret.top&&!PtInRect(&rect,mid))return;
        CONTROLTYPEID type=0;
        if(SUCCEEDED(el->get_CurrentControlType(&type))&&
            (type==UIA_EditControlTypeId||type==UIA_DocumentControlTypeId))out.editor=rect;
        winrt::com_ptr<IUIAutomationTextPattern> pat;
        winrt::com_ptr<IUIAutomationTextRangeArray> selection;
        winrt::com_ptr<IUIAutomationTextRange> range;
        if(FAILED(el->GetCurrentPatternAs(UIA_TextPatternId,IID_PPV_ARGS(pat.put())))||!pat)return;
        int count=0;
        bool gotSelection=SUCCEEDED(pat->GetSelection(selection.put()))&&selection&&
                          SUCCEEDED(selection->get_Length(&count));
        if(gotSelection&&count>1){out.skipFallback=true;return;}
        if(!gotSelection||!count||
           FAILED(selection->GetElement(0,range.put()))||!range){
            auto extended=pat.try_as<IUIAutomationTextPattern2>();
            BOOL active=FALSE;
            range=nullptr;
            if(!extended||FAILED(extended->GetCaretRange(&active,range.put()))||!active||!range)return;
        }
        int delta=0;
        if(SUCCEEDED(range->CompareEndpoints(TextPatternRangeEndpoint_Start,range.get(),
                                            TextPatternRangeEndpoint_End,&delta))&&delta){
            out.skipFallback=true;return;
        }
        if(caret.bottom<=caret.top&&bounded){
            SAFEARRAY* boxes=nullptr;
            if(SUCCEEDED(range->GetBoundingRectangles(&boxes))&&boxes&&
               SafeArrayGetDim(boxes)==1&&boxes->rgsabound[0].cElements==4&&
               SafeArrayGetElemsize(boxes)==sizeof(double)){
                double* b=nullptr;
                if(SUCCEEDED(SafeArrayAccessData(boxes,reinterpret_cast<void**>(&b)))){
                    if(b[0]>=rect.left&&b[0]<rect.right&&b[1]>=rect.top&&b[3]>0&&b[1]+b[3]<=rect.bottom)
                        out.uiaCaret={LONG(b[0]),LONG(b[1]),LONG(b[0]),LONG(b[1]+b[3])};
                    SafeArrayUnaccessData(boxes);
                }
            }
            if(boxes)SafeArrayDestroy(boxes);
        }
        if(geometryOnly)return;
        int moved=0;
        bool gotRight=false;
        winrt::com_ptr<IUIAutomationTextRange> after;
        if(SUCCEEDED(range->Clone(after.put()))&&after&&
           SUCCEEDED(after->MoveEndpointByRange(TextPatternRangeEndpoint_Start,range.get(),TextPatternRangeEndpoint_End))&&
           SUCCEEDED(after->MoveEndpointByUnit(TextPatternRangeEndpoint_End,TextUnit_Character,2048,&moved))){
            BSTR value=nullptr;
            if(SUCCEEDED(after->GetText(4096,&value))&&value){
                out.after.assign(value,SysStringLen(value));
                gotRight=true;
            }
            SysFreeString(value);
        }
        bool gotLeft=false;
        BSTR text=nullptr;
        if(SUCCEEDED(range->MoveEndpointByRange(TextPatternRangeEndpoint_End,range.get(),TextPatternRangeEndpoint_Start))&&
           SUCCEEDED(range->MoveEndpointByUnit(TextPatternRangeEndpoint_Start,TextUnit_Character,-4096,&moved))&&
           SUCCEEDED(range->GetText(8192,&text))&&text){
            gotLeft=true;out.edit.assign(text,SysStringLen(text));
        }
        SysFreeString(text);
        // Empty strings alone also occur on placeholder UIA providers.
        if(out.edit.find_first_not_of(L" \r\n\t\uFFFC\u200B\uFEFF")==std::wstring::npos)out.edit.clear();
        if(out.after.find_first_not_of(L" \r\n\t\uFFFC\u200B\uFEFF")==std::wstring::npos)out.after.clear();
        out.nativeText=!out.edit.empty()||!out.after.empty();
        // A virtualized control can report just a line break and an
        // unrelated paragraph. Allow a bounded fallback for a blank line.
        if(out.edit.empty()&&!out.after.empty()&&type!=UIA_EditControlTypeId){
            size_t first=out.after.find_first_not_of(L" 　");
            if(first!=std::wstring::npos&&wcschr(L"\r\n\v\f\u2028\u2029",out.after[first])){
                out.nativeText=false;out.after.clear();
            }
        }
        if(!out.nativeText&&gotLeft&&gotRight&&editControl(focus)&&
           (type==UIA_EditControlTypeId||type==UIA_DocumentControlTypeId)){
            winrt::com_ptr<IUIAutomationTextRange> doc;
            out.nativeText=SUCCEEDED(pat->get_DocumentRange(doc.put()))&&doc&&
                SUCCEEDED(doc->CompareEndpoints(TextPatternRangeEndpoint_Start,doc.get(),
                                                TextPatternRangeEndpoint_End,&delta))&&delta==0;
        }
        if(out.nativeText){out.source=L"UIA";out.provider=Provider::UIA;}
    }
    void readVisible(ChatText& out,const std::atomic<bool>& cancel,bool secondSource)const{
        if(!allowOCR){out.notice=L"已关闭此应用的 OCR";return;}
        RECT anchorCaret=caret.bottom>caret.top?caret:out.uiaCaret;
        if(anchorCaret.bottom<=anchorCaret.top){out.notice=L"未定位输入光标";return;}
        if(!capturePermitted(root)){out.notice=L"窗口禁止取图";return;}
        RECT client{};POINT origin{};
        if(!current()||!GetClientRect(root,&client)||!ClientToScreen(root,&origin))return;
        RECT pos=anchorCaret;OffsetRect(&pos,-origin.x,-origin.y);
        int dpi=int(GetDpiForWindow(root));
        auto px=[&](int n){return MulDiv(n,dpi?dpi:96,96);};
        if(pos.bottom>client.bottom||pos.left<0||pos.left>client.right||pos.top<0||
           pos.bottom-pos.top>px(96)||client.right<px(100)||client.bottom<px(40))return;
        int heightHint=pos.bottom-pos.top;
        int em=std::clamp(emHint?emHint:heightHint,px(10),px(60));
        RECT crop{pos.left-192*em,pos.top-(rowOnly?0:12)*em,pos.left+128*em,pos.bottom+em/2};
        if(!IntersectRect(&crop,&crop,&client))return;
        auto limit=[&](RECT rect){
            OffsetRect(&rect,-origin.x,-origin.y);
            return IntersectRect(&crop,&crop,&rect)&&pos.left>=crop.left&&
                   pos.left<=crop.right&&pos.top>=crop.top&&pos.bottom<=crop.bottom;
        };
        RECT child{};
        if(focus!=root&&(!GetWindowRect(focus,&child)||!limit(child)))return;
        if(!IsRectEmpty(&document)&&!limit(document))return;
        if(!IsRectEmpty(&out.editor)&&!limit(out.editor))return;
        int left=crop.left,top=crop.top,width=crop.right-left,height=crop.bottom-top;
        if(width<1||height<1||width>8192||height>8192||width*height>20000000)return;
        winrt::Windows::Storage::Streams::Buffer buffer(width*height*4);
        buffer.Length(buffer.Capacity());
        auto active=[&]{return !cancel&&current();};
        bool wgc=manualCapture;
        bool rendered=false;
        if(wgc){
            if(!compositorFrame(root,{origin.x+left,origin.y+top},width,height,buffer.data(),active,&layout->gpu)){
                out.notice=L"系统窗口取图失败";return;
            }
        }else{
            auto frame=clientFrame(root,crop,buffer.data(),active,secondSource);
            if(!secondSource&&(frame==ClientFrame::Blank||frame==ClientFrame::Failed))
                frame=clientFrame(root,crop,buffer.data(),active,true);
            rendered=frame==ClientFrame::Rendered;
            if(!rendered&&frame!=ClientFrame::Copied){
                if(!active())return;
                out.notice=frame==ClientFrame::Blank?L"窗口画面为空":L"窗口取图调用失败";
                out.offerCapture=true;return;
            }
        }
        if(!active()||!capturePermitted(root))return;
        RECT anchor{};
        if(!wgc&&!rendered&&popup&&IsWindowVisible(popup)&&GetWindowRect(popup,&anchor)){
            OffsetRect(&anchor,-origin.x-left,-origin.y-top);
        }
        RECT box{};
        // A full-window rcDocument is not evidence that the entire
        // client area is an editor (e.g. an IME bridge over a chat pane).
        bool scoped=!IsRectEmpty(&document)&&
            (document.right-document.left<client.right||document.bottom-document.top<client.bottom);
        if(scoped||!IsRectEmpty(&out.editor)||rowOnly)
            box={0,0,width,height};
        auto bitmap=imaging::SoftwareBitmap::CreateCopyFromBuffer(buffer,imaging::BitmapPixelFormat::Bgra8,width,height,imaging::BitmapAlphaMode::Ignore);
        OffsetRect(&pos,-left,-top);
        recognizeChat(bitmap,pos,out,em,0,box,anchor);
        if(cancel||!current())return;
        bool noText=out.edit.empty()&&out.after.empty();
        out.retryCapture=noText&&!manualCapture&&!rendered;
        out.offerCapture=noText&&!manualCapture&&!out.retryCapture&&out.notice!=L"未安装中文 OCR";
        if(out.source==L"OCR"){
            if(wgc)out.source=L"窗口 OCR";
            else if(rendered)out.source=L"重绘 OCR";
            else if(out.recovered)out.source=L"校准 OCR";
        }
        if(!out.notice.empty())out.notice=(wgc?L"WGC · ":rendered?L"重绘 · ":L"GDI · ")+out.notice;
    }
};

// No COM pointers from the input thread are passed to the worker.
struct ChatRead {
    ChatTarget target;
    ChatText text;
    bool secondSource=false,ocrPass=false,requesting=false;
    std::atomic<bool> done{false},cancel{false};
    ULONGLONG started=GetTickCount64();
    HMODULE pin{};
    inline static std::atomic<bool> busy{false};
    static void CALLBACK run(PTP_CALLBACK_INSTANCE cb,void* arg){
        std::unique_ptr<std::shared_ptr<ChatRead>> owner(static_cast<std::shared_ptr<ChatRead>*>(arg));
        auto& r=**owner;
        FreeLibraryWhenCallbackReturns(cb,r.pin);
        auto hr=RoInitialize(RO_INIT_MULTITHREADED);
        if(SUCCEEDED(hr)){
            auto previous=SetThreadDpiAwarenessContext(r.target.dpiContext);
            try{
                if(r.ocrPass){
                    if(!r.cancel&&r.target.current())
                        r.target.readVisible(r.text,r.cancel,r.secondSource);
                }else if(!r.cancel&&r.target.current()){
                    auto& t=r.target;
                    auto& out=r.text;
                    auto win32=[&]{
                        if(readEditControl(t.focus,out.edit,out.after,out.blocked)){
                            out.source=L"Win32";out.provider=Provider::Win32;out.nativeText=true;
                        }
                    };
                    if(t.preferred==Provider::Win32)win32();
                    if(!out.nativeText&&!out.blocked)
                        t.readUIA(out,t.manualCapture||t.preferred==Provider::OCR||t.preferred==Provider::Feed);
                    if(!r.cancel&&!out.blocked&&!out.skipFallback&&!out.nativeText&&t.current()&&
                       t.preferred!=Provider::OCR&&t.preferred!=Provider::Win32&&!t.manualCapture)win32();
                }
                r.text.elapsed=int(GetTickCount64()-r.started);
            }catch(...){r.text.notice=r.ocrPass?L"OCR 不可用":L"控件读取失败";}
            if(previous)SetThreadDpiAwarenessContext(previous);
            winrt::clear_factory_cache();RoUninitialize();
        }else r.text.notice=L"上文读取失败";
        busy=false;r.done=true;
    }
    static bool launch(const std::shared_ptr<ChatRead>& r){
        auto owner=std::make_unique<std::shared_ptr<ChatRead>>(r);
        if(busy.exchange(true))return false;
        r->done=false;
        if(!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS,reinterpret_cast<LPCWSTR>(&run),&r->pin)){
            busy=false;r->done=true;return false;
        }
        if(!TrySubmitThreadpoolCallback(run,owner.get(),nullptr)){
            FreeLibrary(r->pin);busy=false;r->done=true;return false;
        }
        owner.release();return true;
    }
    static std::shared_ptr<ChatRead> begin(ChatTarget target,bool secondSource=false){
        if(!target.root||!target.current())return {};
        if(!target.layout)target.layout=std::make_shared<WindowLayout>();
        auto r=std::make_shared<ChatRead>();r->target=target;r->secondSource=secondSource;
        return launch(r)?r:nullptr;
    }
    bool complete()const{
        return done&&(ocrPass||text.nativeText||text.blocked||text.skipFallback||cancel);
    }
    // Called after the UIA/Win32 worker releases its result. Only the owner
    // thread may ask for IMR_DOCUMENTFEED, well outside the TSF edit lock.
    static void advance(std::shared_ptr<ChatRead> r){
        if(!r||!r->done||r->complete()||r->requesting||r->target.thread!=GetCurrentThreadId())return;
        if(!r->target.current()||GetTickCount64()-r->started>1500){r->cancel=true;return;}
        auto& out=r->text;
        r->requesting=true;
        if(!r->target.manualCapture&&r->target.preferred!=Provider::OCR&&
           readDocumentFeed(r->target.focus,out.edit,out.after)&&(!out.edit.empty()||!out.after.empty())){
            out.provider=Provider::Feed;
            out.nativeText=true;out.source=L"Win32 IME";
            out.elapsed=int(GetTickCount64()-r->started);
            return;
        }
        if(r->cancel||!r->target.current()){r->cancel=true;return;}
        r->ocrPass=true;
        if(!r->target.allowOCR){out.notice=L"已关闭此应用的 OCR";return;}
        if(r->target.caret.bottom<=r->target.caret.top&&out.uiaCaret.bottom<=out.uiaCaret.top){
            out.notice=L"未定位输入光标";return;
        }
        if(!launch(r))out.notice=L"上文读取繁忙";
    }
};
}

