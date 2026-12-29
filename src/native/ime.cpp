#include "core_client.h"
#include <msctf.h>
#include <ctffunc.h>
#include <roapi.h>
#include <inputscope.h>
#include <atomic>
#include <chrono>
#include <mutex>
#include <memory>
#include <algorithm>
#include "candidate_view.h"
#include "input_keys.h"
#include "local_pinyin.h"
#include "ime_anchor.h"
#include "preedit.h"
#include "build_stamp.h"

namespace winrt {
template<> inline bool is_guid_of<ITfTextInputProcessorEx>(guid const& id) noexcept {
    return is_guid_of<ITfTextInputProcessorEx,ITfTextInputProcessor>(id);
}
}
#include "window_history.h"
#include "chat_context.h"

HMODULE module;
BOOL WINAPI DllMain(HINSTANCE instance,DWORD reason,LPVOID) {
    if(reason==DLL_PROCESS_ATTACH)module=instance;
    return TRUE;
}
extern "C" __declspec(dllexport) const char* __stdcall ZiZAIBuildStamp() noexcept {
    return ZIZAI_BUILD_STAMP;
}

namespace zizai {
using winrt::com_ptr;
using winrt::implements;
using winrt::make_self;
// {0154B93E-7696-4F77-9343-22738BCA830D}
constexpr CLSID clsid={0x0154b93e,0x7696,0x4f77,{0x93,0x43,0x22,0x73,0x8b,0xca,0x83,0x0d}};
constexpr GUID scopeProp={0x1713dd5a,0x68e7,0x4a5b,{0x9a,0x9a,0xf6,0x59,0x2a,0x59,0x5c,0x77}};

bool sameContext(ITfContext* a,ITfContext* b) noexcept {
    if(!a||!b)return false;
    if(a==b)return true;
    com_ptr<IUnknown> x,y;
    return SUCCEEDED(a->QueryInterface(IID_PPV_ARGS(x.put()))) &&
           SUCCEEDED(b->QueryInterface(IID_PPV_ARGS(y.put()))) && x.get()==y.get();
}
WPARAM normalizeKey(WPARAM key){
    return key>=VK_NUMPAD1 && key<=VK_NUMPAD9 ? '1'+key-VK_NUMPAD1 : key;
}

// Edit locks and TSF objects stay on the calling STA. No IPC inside a lock.
struct Edit:implements<Edit,ITfEditSession,ITfCompositionSink,winrt::non_agile> {
    HRESULT STDMETHODCALLTYPE OnCompositionTerminated(TfEditCookie,ITfComposition*) noexcept override{
        cancelled=true;
        return S_OK;
    }
    ITfContext* context;
    com_ptr<Preedit> draft;
    bool preview=false;
    std::wstring insert,before,after;
    bool selected=false,readable=false,skipLearning=false,scintilla=false;
    RECT rect{};
    bool sensitive=false,cancelled=false,caretOnly=false,started=false;
    double learnEpoch=0;
    bool reusePhrase=false;
    std::wstring spelling,selection;
    HRESULT result=TF_S_ASYNC;
    explicit Edit(ITfContext* ctx,const std::wstring& text):context(ctx),insert(text){}
    HRESULT STDMETHODCALLTYPE DoEditSession(TfEditCookie ec) noexcept override {
        if(cancelled)return E_ABORT;
        // One TSF request represents one edit, even if a host calls back
        // recursively while SetText is notifying its text store.
        if(started)return result==TF_S_ASYNC?E_UNEXPECTED:result;
        started=true;
        return result=apply(ec);
    }
    HRESULT apply(TfEditCookie ec) noexcept try {
        TF_SELECTION sel{}; ULONG fetched=0;
        if(FAILED(context->GetSelection(ec,TF_DEFAULT_SELECTION,1,&sel,&fetched))||!fetched)return E_FAIL;
        com_ptr<ITfRange> range;range.attach(sel.range);
        com_ptr<ITfReadOnlyProperty> property;
        if(SUCCEEDED(context->GetAppProperty(scopeProp,property.put())) && property) {
            VARIANT v{};
            if(SUCCEEDED(property->GetValue(ec,range.get(),&v))&&v.vt==VT_UNKNOWN&&v.punkVal){
                com_ptr<ITfInputScope> scopes;
                if(SUCCEEDED(v.punkVal->QueryInterface(IID_PPV_ARGS(scopes.put())))) {
                    InputScope* list=nullptr;UINT count=0;
                    if(SUCCEEDED(scopes->GetInputScopes(&list,&count))) {
                        for(UINT i=0;i<count;i++) {
                            auto s=list[i];
                            if(s!=IS_CHAT&&s!=IS_CHAT_WITHOUT_EMOJI&&s!=IS_DEFAULT&&s!=IS_TEXT)skipLearning=true;
                            if(s==IS_PASSWORD||s==IS_PRIVATE||s==IS_NUMERIC_PASSWORD||s==IS_NUMERIC_PIN||
                               s==IS_ALPHANUMERIC_PIN||s==IS_ALPHANUMERIC_PIN_SET)sensitive=true;
                        }
                        CoTaskMemFree(list);
                    }
                }
            }
            VariantClear(&v);
        }
        if(sensitive)return E_ACCESSDENIED;
        if(draft){
            if(!insert.empty())return draft->replace(context,ec,range.get(),insert,!preview,rect);
            rect=draft->position(context,ec);
            return S_OK;
        }
        if(!insert.empty()){
            if(cancelled)return E_ABORT;
            // Transitory stores (notably Windows Terminal) deliver completed
            // compositions to the application at OnEndComposition. This path
            // handles direct insertions with no existing preedit.
            TF_STATUS status{};
            com_ptr<ITfComposition> composition;
            if(SUCCEEDED(context->GetStatus(&status))&&(status.dwStaticFlags&TF_SS_TRANSITORY)){
                com_ptr<ITfContextComposition> service;
                if(SUCCEEDED(context->QueryInterface(IID_PPV_ARGS(service.put())))){
                    HRESULT started=service->StartComposition(ec,range.get(),this,composition.put());
                    if(SUCCEEDED(started)&&!composition)return E_ACCESSDENIED;
                    if(FAILED(started)&&started!=E_NOTIMPL)return started;
                }
            }
            if(cancelled)return E_ABORT;
            HRESULT hr=range->SetText(ec,0,insert.data(),LONG(insert.size()));
            if(hr==E_NOTIMPL || hr==E_NOINTERFACE){
                com_ptr<ITfInsertAtSelection> writer;
                hr=context->QueryInterface(IID_PPV_ARGS(writer.put()));
                if(SUCCEEDED(hr)){
                    range=nullptr;
                    hr=writer->InsertTextAtSelection(ec,0,insert.data(),LONG(insert.size()),range.put());
                }
            }
            if(composition&&!cancelled)composition->EndComposition(ec);
            if(FAILED(hr))return hr;
            // Text is already committed. Never repeat it on a caret failure.
            if(range && SUCCEEDED(range->Collapse(ec,TF_ANCHOR_END))){
                TF_SELECTION caret{range.get(),{TF_AE_NONE,FALSE}};
                context->SetSelection(ec,1,&caret);
            }
            return S_OK;
        }
        if(caretOnly){
            com_ptr<ITfContextView> view;BOOL clipped=FALSE;
            range->Collapse(ec,sel.style.ase==TF_AE_START?TF_ANCHOR_START:TF_ANCHOR_END);
            if(SUCCEEDED(context->GetActiveView(view.put()))&&view&&
               (FAILED(view->GetTextExt(ec,range.get(),&rect,&clipped))||clipped))rect={};
            return S_OK;
        }
        BOOL empty=TRUE;
        bool selectionKnown=SUCCEEDED(range->IsEmpty(ec,&empty));
        selected=selectionKnown&&!empty;
        bool rightKnown=false;
        com_ptr<ITfRange> suffix;
        if(SUCCEEDED(range->Clone(suffix.put()))&&suffix&&SUCCEEDED(suffix->Collapse(ec,TF_ANCHOR_END))){
            LONG moved=0;ULONG count=0;WCHAR right[2048];
            if(SUCCEEDED(suffix->ShiftEnd(ec,2048,&moved,nullptr))){
                if(!moved)rightKnown=true;
                else if(SUCCEEDED(suffix->GetText(ec,0,right,2048,&count))&&count){
                    after.assign(right,count);rightKnown=true;
                }
            }
            if(after.find_first_not_of(L" \r\n\t\uFFFC\u200B\uFEFF")==std::wstring::npos)after.clear();
        }
        winrt::check_hresult(range->Collapse(ec,TF_ANCHOR_START));
        com_ptr<ITfContextView> view; BOOL clipped=FALSE;
        if(SUCCEEDED(context->GetActiveView(view.put()))&&view&&
           FAILED(view->GetTextExt(ec,range.get(),&rect,&clipped)))rect={};
        LONG shift=0;std::vector<WCHAR> text(16384);ULONG n=0;
        if(SUCCEEDED(range->ShiftStart(ec,-LONG(text.size()),&shift,nullptr)) &&
           SUCCEEDED(range->GetText(ec,0,text.data(),ULONG(text.size()),&n))){
            before.assign(text.data(),n);
            readable=selectionKnown&&rightKnown&&(!shift||n);
        }
        normalizeCaret(rect,before);
        return S_OK;
    } catch(...){return winrt::to_hresult();}
};

struct State {
    std::atomic<bool> cancelled{false};
    std::mutex lock;
    bool ready=false,done=false,changed=false;
    Choices words,base,userCodes;
    int userCount=0;
    double learning=0;
    bool expecting=false,pageOK=false,failed=false,needsContext=false;
    void publish(const JsonObject& data,bool final,bool page=false){
        Choices w;
        bool infer=false;
        Choices ranked;
        if(final&&(!page||data.GetNamedObject(L"result").GetNamedValue(L"ranking").ValueType()==JsonValueType::Array))
            ranked=candidates(data,true);
        if(!final||page){
            auto raw=data.GetNamedValue(L"base");
            if(raw.ValueType()==JsonValueType::Array)
                for(auto v:raw.GetArray()){
                    w.emplace_back(v.GetString().c_str());
                    if(w.size()==pyPageSize)break;
                }
            if(!page)infer=data.GetNamedBoolean(L"infer")||data.GetNamedNumber(L"retryMs")>0;
        }
        std::lock_guard guard(lock);
        if(!final){
            needsContext=data.GetNamedString(L"task")==L"基础候选";
            userCount=int(data.GetNamedNumber(L"userCount",0));
            userCodes.clear();
            if(userCount>0&&data.HasKey(L"userCodes")){
                for(auto v:data.GetNamedArray(L"userCodes"))userCodes.emplace_back(v.GetString().c_str());
            }
            learning=data.GetNamedNumber(L"learning",0);
        }
        if(final)words=std::move(ranked);
        if(!final||page)base=std::move(w);
        pageOK=page;
        expecting=infer;changed=true;
    }
};
struct Job {
    HMODULE pin{};
    std::shared_ptr<State> state;
    std::wstring before,py,window,after;
    bool startup;
    size_t page;
    Choices first;
    std::wstring source,detail,scope;
    double learnEpoch=0;
    bool reusePhrase=false,existing=false;
    void run(){
        if(learnEpoch){
            JsonObject input;
            input.SetNamedValue(L"Pinyin",JsonValue::CreateStringValue(py));
            input.SetNamedValue(L"Selection",JsonValue::CreateStringValue(before));
            input.SetNamedValue(L"Reuse",JsonValue::CreateBooleanValue(reusePhrase));
            input.SetNamedValue(L"Learning",JsonValue::CreateNumberValue(learnEpoch));
            call(L"remember",input);
            return;
        }
        if(startup){
            call(L"load",JsonObject{});
            std::lock_guard guard(state->lock);
            state->ready=true;
            return;
        }
        auto s=snapshot(window,before,py,false,after);
        if(searchHost()){
            auto a=before.size()>1024?before.size()-1024:0;
            if(a&&IS_LOW_SURROGATE(before[a]))++a;
            auto b=std::min<size_t>(1024,after.size());
            if(b&&IS_HIGH_SURROGATE(after[b-1]))--b;
            s=snapshot({},before.substr(a),py,false,after.substr(0,b));
        }
        if(existing)s.SetNamedValue(L"Existing",JsonValue::CreateBooleanValue(true));
        if(!searchHost()){
            if(!page&&!py.empty())s.SetNamedValue(L"Personal",JsonValue::CreateBooleanValue(true));
            s.SetNamedValue(L"Source",JsonValue::CreateStringValue(source));
            s.SetNamedValue(L"Detail",JsonValue::CreateStringValue(detail));
            s.SetNamedValue(L"Scope",JsonValue::CreateStringValue(scope));
        }
        if(page){
            JsonArray list;
            for(auto& w:first)list.Append(JsonValue::CreateStringValue(w));
            s.SetNamedValue(L"First",list);
            s.SetNamedValue(L"Page",JsonValue::CreateNumberValue(double(page)));
            state->publish(call(L"page",s).GetNamedObject(L"data"),true,true);
            return;
        }
        auto p=call(L"preview",s).GetNamedObject(L"data");
        if(state->cancelled)return;
        state->publish(p,false);
        auto wait=DWORD(p.GetNamedNumber(L"retryMs"));
        if(wait){
            Sleep(wait);
            if(state->cancelled)return;
            s.SetNamedValue(L"Paused",JsonValue::CreateBooleanValue(true));
            p=call(L"preview",s).GetNamedObject(L"data");
            state->publish(p,false);
        }
        if(!state->cancelled && p.GetNamedBoolean(L"infer")){
            // The model processes one request at a time. Queue on this
            // background thread so obsolete keystrokes can leave the queue
            // before entering the core. PY preview and commit never wait here.
            static std::timed_mutex generation;
            std::unique_lock guard(generation,std::defer_lock);
            while(!guard.try_lock_for(std::chrono::milliseconds(25)))
                if(state->cancelled)return;
            if(!state->cancelled)state->publish(call(L"resolve",s).GetNamedObject(L"data"),true);
        }
    }
    static void CALLBACK work(PTP_CALLBACK_INSTANCE cb,void* raw){
        std::unique_ptr<Job> job(static_cast<Job*>(raw));
        FreeLibraryWhenCallbackReturns(cb,job->pin);
        auto hr=RoInitialize(RO_INIT_MULTITHREADED);
        if(SUCCEEDED(hr)){
            try {if(!job->state->cancelled)job->run();} catch(...) {
                std::lock_guard guard(job->state->lock);job->state->failed=true;
            }
            winrt::clear_factory_cache();
            RoUninitialize();
        }
        std::lock_guard guard(job->state->lock);
        if(FAILED(hr))job->state->failed=true;
        job->state->done=true;
    }
    static std::shared_ptr<State> submit(std::wstring before,std::wstring py,bool startup=false,size_t page=0,Choices first={},std::wstring window={},std::wstring after={},std::wstring source={},std::wstring detail={},std::wstring scope={},double learnEpoch=0,bool reusePhrase=false,bool existing=false){
        auto state=std::make_shared<State>();
        auto job=std::make_unique<Job>(Job{nullptr,state,std::move(before),std::move(py),std::move(window),std::move(after),startup,page,std::move(first),std::move(source),std::move(detail),std::move(scope)});
        job->learnEpoch=learnEpoch;
        job->reusePhrase=reusePhrase;
        job->existing=existing;
        winrt::check_bool(GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS,
                          reinterpret_cast<LPCWSTR>(&work),&job->pin));
        if(!TrySubmitThreadpoolCallback(work,job.get(),nullptr)){
            FreeLibrary(job->pin);throw std::runtime_error("thread pool");
        }
        job.release();
        return state;
    }
};

struct Tip:implements<Tip,ITfTextInputProcessorEx,ITfKeyEventSink,ITfThreadMgrEventSink,ITfTextLayoutSink,ITfCompartmentEventSink,ITfFnConfigure,winrt::non_agile> {
    HRESULT STDMETHODCALLTYPE GetDisplayName(BSTR* value) noexcept override {
        if(!value)return E_POINTER;
        *value=SysAllocString(L"自在极意 AI 拼音设置");
        return *value?S_OK:E_OUTOFMEMORY;
    }
    HRESULT STDMETHODCALLTYPE Show(HWND,LANGID,REFGUID) noexcept override try {
        auto app=baseDir()+L"ZiZAISettings.exe";
        STARTUPINFOW startup{sizeof(startup)};
        PROCESS_INFORMATION process{};
        if(!CreateProcessW(app.c_str(),nullptr,nullptr,nullptr,FALSE,0,nullptr,baseDir().c_str(),&startup,&process))
            return HRESULT_FROM_WIN32(GetLastError());
        CloseHandle(process.hThread);
        CloseHandle(process.hProcess);
        return S_OK;
    }catch(...){return winrt::to_hresult();}

    com_ptr<ITfThreadMgr> manager;
    com_ptr<ITfContext> context;
    TfClientId client=TF_CLIENTID_NULL;
    DWORD cookie=TF_INVALID_COOKIE;
    com_ptr<ITfCompartment> keyboardOpen;
    DWORD openCookie=TF_INVALID_COOKIE;
    bool publishingOpen=false;
    static constexpr UINT syncKeyboardOpen=WM_APP+18;
    HWND popup=nullptr;
    std::shared_ptr<State> startup,job;
    com_ptr<Edit> pending;
    std::wstring nextPy;
    ULONGLONG deadline=0;
    HRESULT writeError=S_OK;
    std::wstring py,before,after;
    std::wstring source,notice;
    WindowHistory histories;
    UINT_PTR historyTimer=0;
    std::wstring activeId;
    bool profileHit=false;
    std::shared_ptr<ChatRead> reading;
    ChatTarget target;
    std::shared_ptr<WindowLayout> layout;
    int readMS=0;
    ULONGLONG generation=0;

    void resetLayout() noexcept {
        layout.reset();activeId.clear();profileHit=false;
        readMS=0;generation++;
    }
    ControlProfile* profile(bool create=false){
        auto focus=GetFocus(),root=GetAncestor(focus,GA_ROOT);
        if(!root||root!=GetForegroundWindow()||activeId.empty())return nullptr;
        histories.receiver=popup;
        auto p=histories.find(root,focus,activeId,create);
        if(p&&create&&popup&&!historyTimer)
            historyTimer=SetTimer(popup,5,WindowHistory::interval,tick);
        return p;
    }
    static bool multiline(const std::wstring& left){
        return left.find_first_of(L"\r\n\v\f\u2028\u2029")!=std::wstring::npos;
    }
    ChatTarget textTarget(Edit* snap){
        if(offline||snap->selected||snap->sensitive||!context||!focused(context.get()))return {};
        activeId=WindowHistory::contextId(context.get(),client,true);
        auto p=profile(true);
        profileHit=p&&p->initialized;
        if(p)p->initialized=true;
        // The TSF selection and sensitive scopes are checked on every edit.
        // A previously successful independent reader can skip failed probes.
        bool populated=!before.empty();
        bool lines=multiline(before);
        if(p&&p->dpi!=GetDpiForWindow(GetFocus())){
            p->dpi=GetDpiForWindow(GetFocus());p->em=0;p->area={};
        }
        if(snap->scintilla||lines||(populated&&hanCount(before)>=4)){
            if(p)p->success(snap->scintilla?Provider::Scintilla:Provider::TSF,lines);
            return {};
        }
        auto t=ChatTarget::fromCaret(snap->rect,&notice);
        if(!t.root)return {};
        if(!layout)layout=std::make_shared<WindowLayout>();
        t.layout=layout;t.popup=popup;t.rowOnly=terminal;
        // Never capture protected/isolated surfaces. Search can use its
        // focused text provider without broadening its IPC permissions.
        if(restricted)t.allowOCR=false;
        if(p){t.preferred=p->preferred;t.emHint=p->em;}
        if(populated&&t.preferred==Provider::TSF&&p->coverage==Coverage::Multiline)return {};
        RECT bounds{},pos{};
        if(controlBounds(t.focus,bounds)&&queryCharacter(t.focus,bounds,pos,0,&t.document)){
            if(!usableAnchor(t.caret,bounds))t.caret=pos;
        }
        if(auto live=profile()){
            if(!EqualRect(&live->area,&t.document)){live->em=0;t.emHint=0;}
            live->area=t.document;
        }
        return t;
    }
    std::shared_ptr<State> inferSnapshot(){
        auto detail=L"光标 ("+std::to_wstring(lastCaret.left)+L", "+std::to_wstring(lastCaret.bottom)+
            L") · 补读 "+std::to_wstring(readMS)+L" ms · "+(profileHit?L"名片命中 ":L"首次探测 ")+notice;
        auto scope=std::to_wstring(GetCurrentProcessId())+L"/"+std::to_wstring(GetCurrentThreadId())+
            L"/"+std::to_wstring(generation)+activeId;
        return Job::submit(before,py,false,0,{},{},after,source.empty()?L"未取到文字":source,detail,scope,0,false,existingText());
    }
    ULONGLONG retryReadAt=0,readUntil=0;
    unsigned readAttempts=0;
    bool retryCapture=false,offerCapture=false;
    RECT lastCaret{};
    bool failed=false,needsContext=false;
    Choices words,base,userCodes;
    CandidateView view;
    ULONGLONG lastSettingsClick=0;
    struct Page {Choices ai,standard;};
    std::vector<Page> pages;
    size_t pageIndex=0;
    int userCount=0;
    double learning=0;
    std::vector<std::string> segments;
    Choices picked;
    std::vector<size_t> pickedPages;
    size_t charPage=0;
    // A fast "+ 11" must not select from page one while the AI page is pending.
    struct PageKey {WPARAM key;ULONGLONG at;};
    std::vector<PageKey> pageKeys;
    bool paging=false,lastPage=false,wantNext=false,pageError=false;
    WNDPROC original=nullptr;
    bool preferPY=false,english=false,shiftTap=false,expecting=false;
    InputOptions options;
    WPARAM switchHeld=0;
    static constexpr DWORD doublePressMs=200;
    int waiting=-1;
    WPARAM heldDigit=0,dispatchingMark=0;
    ULONGLONG digitUntil=0;
    std::wstring suffix;
    bool usePY()const{return words.empty()||(!base.empty()&&preferPY);}
    const Choices& active()const{return usePY()?base:words;}
    // A first-page AI result can include ranked words for later pages.
    size_t activeCount()const{return std::min(active().size(),size_t(usePY()?pyPageSize:aiPageSize));}
    void resetRows(){
        failed=needsContext=false;
        pageKeys.clear();segments.clear();picked.clear();pickedPages.clear();charPage=0;
        userCount=0;userCodes.clear();learning=0;
        pages.clear();pageIndex=0;paging=lastPage=wantNext=pageError=false;
        words.clear();base.clear();preferPY=false;expecting=false;deferred=waiting=-1;suffix.clear();
    }
    POINT location{};
    bool enabled=false,hasKeys=true;
    LocalPinyin local{module};
    bool terminal=false;
    bool restricted=false,search=false,offline=false,localDraft=false;
    unsigned retries=0;
    static constexpr UINT_PTR connectionTimer=7;
    void connect(){
        startup=Job::submit(L"",L"",true);
        SetTimer(popup,connectionTimer,15,tick);
    }
    int deferred=-1;
    void dropFocusRead(){
        if(popup)KillTimer(popup,2);
    }
    void scheduleFocusRead(bool afterEdit=false){
        dropFocusRead();
        if(!offline&&popup&&hasKeys&&!english&&!options.uppercase()&&!pending&&py.empty()&&paused.empty())
            SetTimer(popup,2,afterEdit?55:110,tick);
    }
    void readFocus(){
        KillTimer(popup,2);
        if(offline||!manager||!enabled||!hasKeys||english||options.uppercase()||
           pending||!py.empty()||!paused.empty()||!GetFocus()||GetAncestor(GetFocus(),GA_ROOT)!=GetForegroundWindow())return;
        com_ptr<ITfDocumentMgr> doc;com_ptr<ITfContext> ctx;
        if(FAILED(manager->GetFocus(doc.put()))||!doc||FAILED(doc->GetTop(ctx.put()))||!ctx||!focused(ctx.get()))return;
        // The focus event may precede installation of the mouse marker.
        // Refresh the actual target here as well as on subsequent clicks.
        readCaret(ctx.get());
        if(!pending&&py.empty()&&focused(ctx.get())&&(target.root||hasContext()))submit();
    }
    // In immersive apps, topmost alone does not put a desktop popup
    // above the owning surface. Use the TSF view's window as the owner.
    HWND candidateOwner(ITfContext* ctx)const noexcept{
        com_ptr<ITfContextView> v;
        HWND owner=nullptr;
        if(ctx&&SUCCEEDED(ctx->GetActiveView(v.put()))&&v)v->GetWnd(&owner);
        HWND root=GetAncestor(owner,GA_ROOT);
        DWORD pid=0;
        if(!root||root==popup||!GetWindowThreadProcessId(root,&pid)||pid!=GetCurrentProcessId())
            root=inputWindow();
        return root;
    }
    bool tryPreedit=false;
    com_ptr<Preedit> preedit;

    // Reuse the same position protocol for non-terminal IMM bridges. Keep
    // native TSF editors, selected text and already reliable carets unchanged.
    void preparePosition(ITfContext* ctx,Edit* snap){
        if(restricted||snap->sensitive||snap->selected||snap->scintilla)return;
        RECT client{};
        HWND focus=GetFocus();
        bool bounded=controlBounds(focus,client);
        bool hasPoint=bounded?usableAnchor(snap->rect,client):snap->rect.bottom>snap->rect.top;
        if(hasPoint)return;
        anchorControl=focus;
        followControl=true;
        anchorRetry=GetTickCount64()+450;
        TF_STATUS status{};
        tryPreedit=SUCCEEDED(ctx->GetStatus(&status))&&(status.dwStaticFlags&TF_SS_TRANSITORY)&&
                   !(status.dwDynamicFlags&(TF_SD_READONLY|TF_SD_LOADING));
        if(!terminal&&bounded){
            RECT r{};
            if(legacyAnchor(focus,r))snap->rect=r;
        }
    }
    void stopPreedit()noexcept{
        tryPreedit=false;
        auto old=std::move(preedit);
        auto doc=context;
        if(old)old->cancel(doc.get(),client);
    }
    bool syncPreedit(){
        if(!tryPreedit||py.empty()||pending||!context)return true;
        if(preedit&&preedit->terminated){clear();return false;}
        if(preedit&&preedit->spelling==py)return true;
        auto doc=context;
        if(!focused(doc.get())){clear();return false;}
        if(!preedit)preedit=make_self<Preedit>(popup,modeEpoch);
        auto draft=preedit;
        auto change=make_self<Edit>(doc.get(),py);
        change->draft=draft;change->preview=true;
        HRESULT result=E_FAIL;
        HRESULT hr=doc->RequestEditSession(client,change.get(),TF_ES_SYNC|TF_ES_READWRITE,&result);
        if(draft!=preedit)return false;
        if(change->sensitive||draft->terminated){clear();return false;}
        if(FAILED(hr)||result!=S_OK){
            // A host may reject composition or synchronous edit locks. Preserve
            // the normal detached candidate flow without replaying the key.
            stopPreedit();
            return true;
        }
        RECT r=change->rect,client{};
        bool usable=controlBounds(anchorControl,client)?usableAnchor(r,client):r.bottom>r.top;
        followControl=!usable;
        if(usable||legacyAnchor(anchorControl,r,DWORD(py.size()))){
            // The candidate follows the end of the composition, but the
            // context split is the insertion point before its first letter.
            if(target.focus==anchorControl&&target.caret.bottom<=target.caret.top){
                RECT start{};
                if(queryCharacter(anchorControl,client,start,0,&target.document))target.caret=start;
            }
            lastCaret=r;
            location={r.left,r.bottom};
        }
        anchorRetry=GetTickCount64()+450;
        // IMM may not deliver composition updates until this key returns.
        // Recheck once per spelling change, independent of AI/PY repaints.
        if(popup){
            PostMessageW(popup,refreshAnchor,modeEpoch,0);
            SetTimer(popup,positionTimer,35,tick);
        }
        return true;
    }
    static constexpr UINT_PTR positionTimer=8;
    static constexpr UINT refreshAnchor=WM_APP+21;
    HWND anchorControl=nullptr;
    bool followControl=false;
    ULONGLONG anchorRetry=0;
    void placeLimited(ITfContext* ctx,RECT rect){
        auto owner=candidateOwner(ctx);
        if(restricted&&owner&&(!popup||GetWindow(popup,GW_OWNER)!=owner)){
            // A window created unowned can already be cloaked by the shell.
            // Recreate it with the TSF owner instead of changing z-order.
            if(popup)DestroyWindow(popup);
            createPopup(owner);
        }
        std::wstring empty;
        normalizeCaret(rect,empty);
        if(terminal){
            anchorControl=GetFocus();
            RECT client{};
            followControl=controlBounds(anchorControl,client)&&!usableAnchor(rect,client);
            if(followControl){
                rect={};
                legacyAnchor(anchorControl,rect);
            }
            // Terminal owners often move their real caret asynchronously after commit.
            anchorRetry=GetTickCount64()+450;
        }
        lastCaret=rect;
        location={rect.left,rect.bottom};
        RECT bounds{};
        if(owner&&GetWindowRect(owner,&bounds)&&!IsRectEmpty(&bounds)){
            if(rect.bottom<=rect.top||location.x<bounds.left||location.x>=bounds.right||
               location.y<bounds.top||location.y>bounds.bottom){
                auto dpi=GetDpiForWindow(owner);
                if(terminal){
                    RECT client{};
                    if(controlBounds(anchorControl,client))bounds=client;
                    location={bounds.left+MulDiv(12,dpi?dpi:96,96),bounds.bottom-MulDiv(12,dpi?dpi:96,96)};
                }else location={bounds.left+MulDiv(32,dpi?dpi:96,96),bounds.top+MulDiv(64,dpi?dpi:96,96)};
            }
        }else if(!location.x&&!location.y)GetCursorPos(&location);
    }
    com_ptr<ITfSource> layoutSource;
    DWORD layoutCookie=TF_INVALID_COOKIE;
    void watchCaret()noexcept{
        if(!context||!popup||!anchorControl)return;
        if(!layoutSource){
            auto src=context.try_as<ITfSource>();
            if(src&&SUCCEEDED(src->AdviseSink(__uuidof(ITfTextLayoutSink),
                       static_cast<ITfTextLayoutSink*>(this),&layoutCookie)))layoutSource=std::move(src);
        }
        if(!preedit)SetTimer(popup,positionTimer,90,tick);
    }
    HRESULT STDMETHODCALLTYPE OnLayoutChange(ITfContext* ctx,TfLayoutCode code,ITfContextView*)noexcept override{
        // TSF may own a document lock here. Re-read geometry on the next
        // message turn, and coalesce bursts of resize/scroll notifications.
        if(code==TF_LC_CHANGE&&anchorControl&&popup&&sameContext(ctx,context.get())&&IsWindowVisible(popup)){
            anchorRetry=GetTickCount64()+450;
            SetTimer(popup,positionTimer,45,tick);
        }
        return S_OK;
    }
    void followCaret()noexcept try{
        auto ctx=context;
        if(!hasKeys||!popup||!IsWindowVisible(popup)||!ctx||
           !anchorControl||anchorControl!=GetFocus()||!focused(ctx.get())){
            if(popup)KillTimer(popup,positionTimer);
            return;
        }
        auto epoch=modeEpoch;
        RECT next{};
        if(GetTickCount64()>=anchorRetry){
            KillTimer(popup,positionTimer);
            return;
        }
        RECT clientBounds{};
        bool explicitPosition=preedit&&controlBounds(anchorControl,clientBounds)&&queryCharacter(anchorControl,clientBounds,next,DWORD(py.size()));
        if(!explicitPosition&&(preedit||!followControl||!legacyAnchor(anchorControl,next))){
            next=edit(ctx.get(),L"",true)->rect;
            RECT client{};
            if(!controlBounds(anchorControl,client))return;
            if(!usableAnchor(next,client)){
                if((followControl&&!preedit)||!legacyAnchor(anchorControl,next,preedit?DWORD(py.size()):0))return;
                followControl=true;
            }else followControl=false;
        }
        if(epoch!=modeEpoch||!popup||anchorControl!=GetFocus()||!IsWindowVisible(popup))return;
        if(explicitPosition)KillTimer(popup,positionTimer);
        if(next.left==location.x&&next.bottom==location.y)return;
        lastCaret=next;location={next.left,next.bottom};
        view.move(popup,location);
    }catch(...){if(popup)KillTimer(popup,positionTimer);}
    void hideCandidates()noexcept{
        if(layoutSource){
            auto src=std::move(layoutSource);
            auto cookie=layoutCookie;layoutCookie=TF_INVALID_COOKIE;
            src->UnadviseSink(cookie);
        }
        if(popup)KillTimer(popup,positionTimer);
        if(!popup||!IsWindowVisible(popup))return;
        ShowWindow(popup,SW_HIDE);
        if(restricted)NotifyWinEvent(EVENT_OBJECT_IME_HIDE,popup,OBJID_WINDOW,CHILDID_SELF);
    }
    void clear(){
        ++modeEpoch;localDraft=false;paused.clear();pausedContext=nullptr;
        dropFocusRead();
        if(reading)reading->cancel=true;
        reading.reset();target={};source.clear();notice.clear();
        retryReadAt=readUntil=0;lastCaret={};
        readAttempts=0;retryCapture=offerCapture=false;
        if(pending)pending->cancelled=true;
        pending=nullptr;writeError=S_OK;nextPy.clear();
        stopPreedit();anchorControl=nullptr;followControl=false;
        if(job)job->cancelled=true;
        job.reset();py.clear();before.clear();after.clear();resetRows();context=nullptr;
        hideCandidates();
        if(popup)KillTimer(popup,1);
    }
    // The HWND property dies with its window, including when Windows recycles
    // the numeric handle. Store only a mode, never a pointer or draft text.
    static constexpr auto modeProperty=L"ZiZAI.Mode.{0154B93E-7696-4F77-9343-22738BCA830D}";
    HWND modeRoot=nullptr;
    std::wstring paused;
    com_ptr<ITfContext> pausedContext;
    bool capsDown=false;
    static constexpr UINT refreshPrediction=WM_APP+19;
    UINT_PTR modeEpoch=0;

    HWND inputWindow()const noexcept{
        HWND h=GetFocus();
        if(!h)h=GetActiveWindow();
        h=GetAncestor(h,GA_ROOT);
        DWORD pid=0;
        if(!h||h==popup||!GetWindowThreadProcessId(h,&pid)||pid!=GetCurrentProcessId())return nullptr;
        return h;
    }
    void saveMode()const noexcept{
        if(modeRoot&&modeRoot==inputWindow())
            SetPropW(modeRoot,modeProperty,reinterpret_cast<HANDLE>(UINT_PTR(english?2:1)));
    }
    void selectWindow(HWND h) noexcept{
        if(!h)return;
        auto saved=reinterpret_cast<UINT_PTR>(GetPropW(h,modeProperty));
        if(modeRoot==h&&saved==UINT_PTR(english?2:1))return;
        if(modeRoot==h&&!saved&&modeUnmarked)return;
        if(modeRoot){clear();resetLayout();shiftTap=false;switchHeld=0;}
        modeRoot=h;
        options.refresh();
        english=saved==2||(saved!=1&&options.enabled(InputOptions::newWindowEnglish));
        modeUnmarked=!SetPropW(h,modeProperty,reinterpret_cast<HANDLE>(UINT_PTR(english?2:1)));
        if(enabled)publishOpen();
    }
    bool modeUnmarked=false;
    void syncWindow()noexcept{
        auto h=inputWindow();
        selectWindow(h);
    }
    void pauseDraft(ITfContext* ctx){
        std::wstring code;
        if(!pending&&sameContext(ctx,context.get()))code=py;
        else if(sameContext(ctx,pausedContext.get()))code=paused;
        clear();
        if(code.empty())return;
        paused.swap(code);pausedContext.copy_from(ctx);
        if(popup){
            view.layout(popup,location,paused,{},{},true,L"",-1,L"英文 · 暂停");
            if(restricted)NotifyWinEvent(EVENT_OBJECT_IME_SHOW,popup,OBJID_WINDOW,CHILDID_SELF);
        }
    }
    void resumeDraft(ITfContext* ctx){
        if(paused.empty())return;
        if(!sameContext(ctx,pausedContext.get())||!focused(ctx)){clear();return;}
        auto code=std::move(paused);
        readCaret(ctx);
        py.swap(code);
        submit();
    }
    void syncCaps(ITfContext* ctx) noexcept try{
        bool now=options.uppercase();
        if(capsDown==now)return;
        capsDown=now;
        if(now)pauseDraft(ctx);
        else if(!english)resumeDraft(ctx);
    }catch(...){clear();}
    void changeMode(ITfContext* ctx,bool toEnglish,bool preserve){
        english=toEnglish;
        saveMode();
        if(!preserve)clear();
        else if(english)pauseDraft(ctx);
        else if(!options.uppercase())resumeDraft(ctx);
        publishOpen();
        if(!english&&!options.uppercase()&&py.empty()&&popup&&!pending)
            PostMessageW(popup,refreshPrediction,modeEpoch,0);
    }
    void predictOnOpen()noexcept try{
        if((restricted&&!search)||offline||!enabled||!hasKeys||english||options.uppercase()||!manager||!py.empty()||pending||!paused.empty())return;
        com_ptr<ITfDocumentMgr> doc;com_ptr<ITfContext> ctx;
        if(FAILED(manager->GetFocus(doc.put()))||!doc||FAILED(doc->GetTop(ctx.put()))||!ctx)return;
        readCaret(ctx.get());
        if(focused(ctx.get())&&(hasContext()||target.root))submit();
        else scheduleFocusRead();
    }catch(...){clear();}
    // Windows may consume Ctrl+Space before ITfKeyEventSink and update
    // the thread's keyboard compartment instead. Mirror absolute state,
    // including changes made with Shift. Caps Lock never writes the compartment.
    int readOpen() const noexcept {
        VARIANT value{};
        int open=-1;
        if(keyboardOpen&&keyboardOpen->GetValue(&value)==S_OK&&value.vt==VT_I4)
            open=value.lVal!=0;
        VariantClear(&value);
        return open;
    }
    void publishOpen() noexcept {
        if(!keyboardOpen||!hasKeys||publishingOpen||readOpen()==!english)return;
        VARIANT value{};
        value.vt=VT_I4;value.lVal=english?0:1;
        publishingOpen=true;
        keyboardOpen->SetValue(client,&value);
        publishingOpen=false;
    }
    HRESULT STDMETHODCALLTYPE OnChange(REFGUID guid) noexcept override try{
        if(guid!=GUID_COMPARTMENT_KEYBOARD_OPENCLOSE||publishingOpen||!manager||!hasKeys||!enabled)return S_OK;
        options.refresh();
        int open=readOpen();
        if(open<0||open==!english)return S_OK;
        if(!options.toggleKey(VK_SPACE)||inputWindow()!=modeRoot){
            // A focus change can restore the host's cached open value too.
            // Keep it aligned without treating that as a Ctrl+Space press.
            // SetValue from inside OnChange returns E_UNEXPECTED.
            if(popup)PostMessageW(popup,syncKeyboardOpen,0,0);
            return S_OK;
        }
        com_ptr<ITfDocumentMgr> doc;com_ptr<ITfContext> ctx;
        if(SUCCEEDED(manager->GetFocus(doc.put()))&&doc)doc->GetTop(ctx.put());
        changeMode(ctx.get(),!open,false);
        return S_OK;
    }catch(...){return S_OK;}
    HRESULT STDMETHODCALLTYPE Activate(ITfThreadMgr* mgr,TfClientId id) noexcept override {
        return ActivateEx(mgr,id,0);
    }
    HRESULT STDMETHODCALLTYPE ActivateEx(ITfThreadMgr* mgr,TfClientId id,DWORD activation) noexcept override try {
        if(!mgr)return E_INVALIDARG;
        manager.copy_from(mgr);client=id;
        auto ex=manager.try_as<ITfThreadMgrEx>();DWORD flags=0;
        if(ex)ex->GetActiveFlags(&flags);
        flags|=activation;
        if(flags&TF_TMF_SECUREMODE){manager=nullptr;return E_ACCESSDENIED;}
        terminal=currentTerminal(flags);
        search=searchHost();
        restricted=search||restrictedHost(flags,terminal);
        offline=true;
        options.bind();
        hasKeys=true;
        capsDown=options.uppercase();
        english=options.enabled(InputOptions::newWindowEnglish);
        syncWindow();
        createPopup();
        winrt::check_hresult(manager.as<ITfSource>()->AdviseSink(__uuidof(ITfThreadMgrEventSink),
                      static_cast<ITfThreadMgrEventSink*>(this),&cookie));
        winrt::check_hresult(manager.as<ITfKeystrokeMgr>()->AdviseKeyEventSink(client,this,TRUE));
        if(auto comps=manager.try_as<ITfCompartmentMgr>();comps&&
           SUCCEEDED(comps->GetCompartment(GUID_COMPARTMENT_KEYBOARD_OPENCLOSE,keyboardOpen.put()))&&keyboardOpen){
            auto src=keyboardOpen.try_as<ITfSource>();
            if(!src||FAILED(src->AdviseSink(__uuidof(ITfCompartmentEventSink),
                    static_cast<ITfCompartmentEventSink*>(this),&openCookie)))keyboardOpen=nullptr;
            publishOpen();
        }
        retries=0;
        enabled=local.count!=0;
        if(!restricted||search){
            try{connect();}catch(...){if(!enabled)throw;}
        }
        return S_OK;
    } catch(...){auto hr=winrt::to_hresult();Deactivate();return hr;}
    HRESULT STDMETHODCALLTYPE Deactivate() noexcept override {
        if(keyboardOpen&&openCookie!=TF_INVALID_COOKIE){
            if(auto src=keyboardOpen.try_as<ITfSource>())src->UnadviseSink(openCookie);
        }
        keyboardOpen=nullptr;openCookie=TF_INVALID_COOKIE;
        if(startup)startup->cancelled=true;
        if(historyTimer&&popup)KillTimer(popup,historyTimer);
        historyTimer=0;histories.entries.clear();
        startup.reset();resetLayout();clear();modeRoot=nullptr;modeUnmarked=false;enabled=false;english=false;shiftTap=false;switchHeld=0;
        if(manager){
            if(auto k=manager.try_as<ITfKeystrokeMgr>())k->UnadviseKeyEventSink(client);
            if(cookie!=TF_INVALID_COOKIE)if(auto s=manager.try_as<ITfSource>())s->UnadviseSink(cookie);
        }
        if(popup){
            KillTimer(popup,1);
            if(original)SetWindowLongPtrW(popup,GWLP_WNDPROC,reinterpret_cast<LONG_PTR>(original));
            SetWindowLongPtrW(popup,GWLP_USERDATA,0);
            DestroyWindow(popup);popup=nullptr;original=nullptr;
        }
        cookie=TF_INVALID_COOKIE;manager=nullptr;
        return S_OK;
    }
    void createPopup(HWND owner=nullptr){
        if(!owner&&restricted)owner=inputWindow();
        popup=CreateWindowExW(WS_EX_TOOLWINDOW|WS_EX_NOACTIVATE|WS_EX_TOPMOST,
            L"STATIC",L"",WS_POPUP|WS_BORDER|SS_NOTIFY,0,0,1,1,owner,nullptr,module,nullptr);
        winrt::check_bool(popup!=nullptr);
        SetWindowLongPtrW(popup,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(this));
        original=reinterpret_cast<WNDPROC>(SetWindowLongPtrW(popup,GWLP_WNDPROC,reinterpret_cast<LONG_PTR>(windowProc)));
        winrt::check_bool(original!=nullptr);
        // Search can replace its owner during startup. Destroying the old
        // popup also destroyed its connection/retry timer.
        if(search&&enabled&&offline)SetTimer(popup,connectionTimer,15,tick);
    }
    static LRESULT CALLBACK windowProc(HWND h,UINT msg,WPARAM wp,LPARAM lp){
        auto p=reinterpret_cast<Tip*>(GetWindowLongPtrW(h,GWLP_USERDATA));
        if(!p||!p->original)return DefWindowProcW(h,msg,wp,lp);
        if(msg==WM_NCDESTROY){
            auto original=p->original;
            p->original=nullptr;p->popup=nullptr;
            return CallWindowProcW(original,h,msg,wp,lp);
        }
        if(msg==WindowHistory::refresh){
            HWND focus=reinterpret_cast<HWND>(lp);DWORD_PTR owner=0;
            if(focus==GetFocus()&&p->hasKeys&&!p->pending&&
               GetWindowSubclass(focus,WindowHistory::lifetime,wp,&owner)&&owner==reinterpret_cast<DWORD_PTR>(h)){
                p->clear();p->scheduleFocusRead(true);
            }
            return 0;
        }
        if(msg==refreshAnchor){
            if(wp==p->modeEpoch&&p->preedit)p->followCaret();
            return 0;
        }
        if(msg==Preedit::terminatedMessage){
            if(p->modeEpoch==wp&&p->preedit&&p->preedit->terminated)p->clear();
            return 0;
        }
        if(msg==syncKeyboardOpen){if(p->enabled&&p->hasKeys){p->syncWindow();p->publishOpen();}return 0;}
        if(msg==refreshPrediction){if(wp==p->modeEpoch)p->predictOnOpen();return 0;}
        if(msg==WM_MOUSEACTIVATE)return MA_NOACTIVATE;
        if(msg==WM_ERASEBKGND)return 1;
        if(msg==WM_PAINT){p->view.paint(h);return 0;}
        if(msg==WM_SETCURSOR&&LOWORD(lp)==HTCLIENT){
            POINT pt{};
            if(GetCursorPos(&pt)&&ScreenToClient(h,&pt)){
                SetCursor(LoadCursorW(nullptr,p->view.settingsAt(pt)?IDC_HAND:IDC_ARROW));
                return TRUE;
            }
        }
        if(msg==WM_LBUTTONDOWN){
            POINT pt{short(LOWORD(lp)),short(HIWORD(lp))};
            auto guard=p->get_strong();
            try{
                if(p->view.settingsAt(pt)){
                    auto now=GetTickCount64();
                    if(p->lastSettingsClick&&now-p->lastSettingsClick<GetDoubleClickTime())return 0;
                    p->lastSettingsClick=now;
                    // A pending selection must not commit as Settings takes focus.
                    p->waiting=p->deferred=-1;
                    if(FAILED(p->Show(h,0,GUID_NULL))){
                        p->lastSettingsClick=0;
                        MessageBeep(MB_ICONWARNING);
                    }
                    return 0;
                }
                for(auto& c:p->view.cells){
                    if(c.index<0||!PtInRect(&c.r,pt))continue;
                    auto& list=c.plain?p->base:p->words;
                    if(size_t(c.index)<list.size())p->choose(list[c.index],c.plain);
                    break;
                }
            }catch(...){p->clear();}
            return 0;
        }
        return CallWindowProcW(p->original,h,msg,wp,lp);
    }
    bool canCaptureOnce()const{
        return !restricted&&offerCapture&&needsContext&&!py.empty()&&words.empty()&&!expecting&&!failed&&
               !reading&&!retryReadAt&&!pending&&waiting<0&&deferred<0&&!paging&&!wantNext&&
               pages.empty()&&!pageError&&SUCCEEDED(writeError);
    }
    void show(){
        std::wstring status;
        if(FAILED(writeError)){
            wchar_t error[64];
            swprintf_s(error,L"上屏失败 0x%08X  Esc 取消  ",unsigned(writeError));
            status=error;
        }else if(pageError)status=L"翻页失败，可重试";
        else if(py.empty()&&words.empty()&&base.empty()){
            hideCandidates();return;
        }else if(words.empty()){
            if(localDraft)status=L"本地拼音";
            else if(failed)status=L"AI 请求失败";
            else if(expecting)status=L"推理中…";
            else if(reading||retryReadAt)status=L"读取上文…";
            else if(needsContext)status=!notice.empty()?notice:before.empty()&&after.empty()?L"未读到上文":L"两侧不足 4 个汉字";
            else if(base.empty())status=L"暂无 AI 候选";
        }else if((target.root||source==L"Scintilla")&&!py.empty()){
            status=source;
            if(!after.empty())status+=L" "+std::to_wstring(hanCount(before))+L"┃"+std::to_wstring(hanCount(after));
        }
        if(canCaptureOnce())status+=L" · F8 单次系统取图";
        std::wstring nav;
        if(!py.empty())nav=L"−  "+std::to_wstring(pageIndex+1)+(lastPage&&pageIndex+1==pages.size()?L"  末页":(paging||wantNext?L"  …":L"  +"));
        bool visible=IsWindowVisible(popup)!=FALSE;
        auto label=py;
        if(!picked.empty()){
            label.clear();
            for(auto& w:picked)label+=w;
            label+=L" · ";
            for(size_t i=picked.size();i<segments.size();i++){
                if(i>picked.size())label+=L"’";
                label+=winrt::to_hstring(segments[i].substr(1)).c_str();
            }
            nav=L"−  "+std::to_wstring(charPage+1)+L"  +";
        }
        view.layout(popup,location,label,words,base,usePY(),status,waiting,nav,pageIndex?0:userCount);
        watchCaret();
        if(restricted)NotifyWinEvent(visible?EVENT_OBJECT_IME_CHANGE:EVENT_OBJECT_IME_SHOW,popup,OBJID_WINDOW,CHILDID_SELF);
    }
    Choices firstSingles()const{
        if(segments.empty()||pages.empty())return {};
        auto offset=(pages.size()-1)*pyPageSize;
        if(segments.size()==1&&local.singles(segments.front(),0)==pages.front().standard)offset+=pyPageSize;
        return local.singles(segments.front(),offset);
    }
    bool turnCharacter(size_t page){
        if(picked.size()>=segments.size())return false;
        auto list=local.singles(segments[picked.size()],page*pyPageSize);
        if(list.empty())return false;
        charPage=page;base=std::move(list);
        return true;
    }
    void undoCharacter(){
        picked.pop_back();
        size_t page=pickedPages.back();pickedPages.pop_back();
        if(picked.empty())restorePage(page+1);
        else {turnCharacter(page);show();}
    }
    void choose(std::wstring word,bool plain,const std::wstring& tail=L""){
        if(plain&&!pageIndex){
            // A fuzzy match must update the stored spelling, not create an alias.
            for(size_t i=0;i<userCodes.size()&&i<base.size()&&i<size_t(userCount);++i){
                if(base[i]==word){commit(word+tail,word,userCodes[i]);return;}
            }
        }
        if(!plain||!pageIndex||segments.empty()){commit(word+tail);return;}
        if(picked.size()+1==segments.size()){
            std::wstring result;
            for(auto& w:picked)result+=w;
            result+=word;
            commit(result+tail,segments.size()>=2&&segments.size()<=6?result:L"");
            return;
        }
        picked.push_back(word);
        pickedPages.push_back(picked.size()==1?pageIndex-1:charPage);
        if(!turnCharacter(0)){undoCharacter();return;}
        nextPy.clear();
        show();
    }
    void restorePage(size_t index){
        pageIndex=index;words=pages[index].ai;base=pages[index].standard;
        preferPY=false;pageError=false;show();
        auto keys=std::move(pageKeys);
        pageKeys.clear();
        auto epoch=modeEpoch;
        for(auto [key,at]:keys){
            if(pending||epoch!=modeEpoch||py.empty())break;
            if(waiting>=0){
                finishDigit(key==WPARAM('1'+waiting)&&at<=digitUntil);
            }else if(key==VK_TAB){preferPY=!preferPY;show();}
            else if(key==VK_SPACE){if(!active().empty())choose(active().front(),usePY());}
            else {number(int(key-'1'));if(waiting>=0)digitUntil=at+doublePressMs;}
        }
    }
    void flip(bool forward){
        if(pending||deferred>=0)return;
        waiting=-1;
        if(!picked.empty()){
            if(forward)turnCharacter(charPage+1);
            else if(charPage)turnCharacter(charPage-1);
            else {undoCharacter();return;}
            show();return;
        }
        if(!forward){
            pageKeys.clear();wantNext=false;
            if(paging){
                job->cancelled=true;job.reset();paging=false;
                KillTimer(popup,1);show();return;
            }
            if(pageIndex)restorePage(pageIndex-1);else show();
            return;
        }
        if(paging)return;
        if(expecting){wantNext=true;show();return;}
        if(pageIndex+1<pages.size()){restorePage(pageIndex+1);return;}
        if(lastPage)return;
        if(pages.empty())pages.push_back({words,base});
        if(segments.empty())segments=local.segments(py);
        // Reuse the original model order even on partial or PY-only pages.
        const auto start=pages.size()*aiPageSize;
        const auto& ranked=pages.front().ai;
        if(!segments.empty()){
            Choices ready(ranked.begin()+std::min(start,ranked.size()),ranked.begin()+std::min(start+aiPageSize,ranked.size()));
            auto singles=firstSingles();
            if(ready.empty()&&singles.empty()){lastPage=true;show();return;}
            pages.push_back({std::move(ready),std::move(singles)});
            restorePage(pages.size()-1);return;
        }
        if(localDraft||offline){
            auto list=firstSingles();
            if(list.empty()){lastPage=true;show();return;}
            pages.push_back({{},std::move(list)});
            restorePage(pages.size()-1);return;
        }
        job=Job::submit(before,py,false,pages.size(),pages.front().ai,{},after,source,{}, {},0,false,existingText());
        paging=true;pageError=false;
        SetTimer(popup,1,10,tick);show();
    }
    static void CALLBACK tick(HWND hwnd,UINT,UINT_PTR id,DWORD){
        auto p=reinterpret_cast<Tip*>(GetWindowLongPtrW(hwnd,GWLP_USERDATA));
        if(!p)return;
        p->AddRef();
        if(id==positionTimer)p->followCaret();
        else if(id==connectionTimer){
            try{p->pollConnection();}catch(...){KillTimer(hwnd,id);}
        }else if(id==5){
            p->histories.sweep();
            if(p->histories.entries.empty()){KillTimer(hwnd,id);p->historyTimer=0;}
        }else if(id==2){
            try{p->readFocus();}catch(...){p->dropFocusRead();}
        }else try{p->update();}catch(...){p->clear();}
        p->Release();
    }
    void pollConnection(){
        if(!startup){connect();return;}
        auto s=startup;
        {
            std::lock_guard guard(s->lock);
            if(!s->done)return;
            offline=!s->ready;
        }
        startup.reset();
        KillTimer(popup,connectionTimer);
        enabled=!offline||local.count!=0;
        if(!offline){syncWindow();publishOpen();scheduleFocusRead();}
        else SetTimer(popup,connectionTimer,retries++<5?500:10000,tick);
    }
    void update(){
        if(pending){finishCommit();return;}
        if(retryReadAt&&GetTickCount64()>=retryReadAt){
            startRead();
            if(!reading&&!retryReadAt)show();
        }
        if(reading)ChatRead::advance(reading);
        if(reading && (reading->complete()||GetTickCount64()-reading->started>1500)){
            auto r=std::move(reading);
            if(!r->complete()||r->cancel){r->cancel=true;notice=L"上文读取超时";readAttempts=2;}
            else if(r->text.blocked){clear();return;}
            else if(!paging&&pages.empty()&&!wantNext&&waiting<0&&deferred<0&&
                    r->target.current()&&focused(context.get())){
                bool fresh=mergeChat(r->text);
                if(!hasContext()&&r->text.retryCapture&&readAttempts<2&&GetTickCount64()+80<readUntil)
                    retryReadAt=GetTickCount64()+80;
                if(fresh){
                    if(job)job->cancelled=true;
                    job=inferSnapshot();
                    expecting=true;failed=needsContext=false;
                    show();return;
                }
            }
            show();
        }
        auto j=job;
        if(paging&&j){
            Page next;
            {
                std::lock_guard guard(j->lock);
                if(!j->done)return;
                pageError=!j->pageOK;
                next={std::move(j->words),std::move(j->base)};
            }
            paging=false;job.reset();KillTimer(popup,1);
            if(!segments.empty()){
                next.standard=firstSingles();
                if(!next.standard.empty())pageError=false;
            }
            if(!pageError&&next.ai.empty()&&next.standard.empty())lastPage=true;
            if(pageError||lastPage){pageKeys.clear();show();return;}
            pages.push_back(std::move(next));
            restorePage(pages.size()-1);return;
        }
        bool changed=false,done=!j;
        if(j){
            std::lock_guard guard(j->lock);
            if(j->changed||(j->done&&(expecting||failed!=j->failed))){
                words=j->words;base=j->base;userCount=j->userCount;userCodes=j->userCodes;learning=j->learning;expecting=j->expecting&&!j->done;
                failed=j->failed;needsContext=j->needsContext;
                j->changed=false;changed=true;
            }
            done=j->done;
        }
        if(done&&failed&&!py.empty()&&base.empty()&&!localDraft)fillLocal();
        if(waiting>=0&&GetTickCount64()>=digitUntil){finishDigit(false);return;}
        if(done&&waiting<0&&!reading&&!retryReadAt)KillTimer(popup,1);
        if(done&&wantNext){wantNext=false;flip(true);return;}
        if(changed)show();
        if(deferred>=0 && (size_t(deferred)<activeCount()||done)){
            int n=deferred;deferred=-1;
            std::wstring end;end.swap(suffix);
            if(n<int(activeCount()))choose(active()[n],usePY(),end);
            else if(n==0&&!py.empty())commit(py+end);
        }
    }
    bool existingText(){
        auto p=profile();
        return p&&!p->fresh&&!before.empty();
    }
    void observeText(){
        if(auto p=profile())p->observe(before.empty()&&after.empty(),hanCount(before)>=4||multiline(before));
    }
    bool hasContext(){return hanCount(before)+hanCount(after)>=4||multiline(before)||existingText();}
    void startRead(){
        retryReadAt=0;
        if(!target.root||reading||readAttempts>=2||paging||wantNext||!pages.empty()||waiting>=0||deferred>=0)return;
        auto now=GetTickCount64();
        if(!readUntil)readUntil=now+1500;
        if(now>=readUntil){notice=L"上文读取超时";return;}
        if(!target.current())return;
        reading=ChatRead::begin(target,retryCapture);
        if(reading)++readAttempts;
        else retryReadAt=now+30;
    }
    static void currentRow(std::wstring& left,std::wstring& right){
        auto a=left.find_last_of(L"\r\n\v\f\u2028\u2029");
        if(a!=std::wstring::npos)left.erase(0,a+1);
        auto b=right.find_first_of(L"\r\n\v\f\u2028\u2029");
        if(b!=std::wstring::npos)right.resize(b);
    }
    bool mergeChat(const ChatText& data){
        readMS=data.elapsed;
        notice=data.notice;
        retryCapture=data.retryCapture;
        offerCapture=data.offerCapture;
        if(offerCapture||data.nativeText||!data.retryCapture)readAttempts=2;
        auto p=profile();
        if(data.nativeText||!data.edit.empty()||!data.after.empty()){
            if(p){
                p->success(data.provider,multiline(data.edit));
                if(data.line)p->em=data.line.height();
            }
        }else if(p&&!retryCapture)p->failed();
        bool changed=false;
        // The exact TSF text adjacent to the insertion point always wins.
        // Supplement a short left side only when the suffix matches.
        if(data.edit.size()>before.size()&&
           data.edit.compare(data.edit.size()-before.size(),before.size(),before)==0){
            before=data.edit;changed=true;
        }
        if(after.empty()&&!data.after.empty()){
            after=data.after;changed=true;
        }
        if(terminal)currentRow(before,after);
        if(data.nativeText||changed||(!retryCapture&&!offerCapture)||data.layout.bounded)observeText();
        if(changed)source=source.empty()?data.source:source+L"+"+data.source;
        return changed;
    }
    void fillLocal(){
        localDraft=true;
        auto list=local.lookup(py);
        if(list.size()>pyPageSize)list.resize(pyPageSize);
        base=std::move(list);
        lastPage=false;expecting=false;
    }
    void submit(){
        if(!syncPreedit())return;
        writeError=S_OK;
        if(job)job->cancelled=true;
        resetRows();
        if(localDraft||offline){
            job.reset();
            fillLocal();show();return;
        }
        expecting=true;
        job=inferSnapshot();
        if(!retryReadAt)startRead();
        SetTimer(popup,1,10,tick);
        show();
    }
    bool focused(ITfContext* ctx){
        com_ptr<ITfDocumentMgr> doc;com_ptr<ITfContext> top;
        return manager&&SUCCEEDED(manager->GetFocus(doc.put()))&&doc&&SUCCEEDED(doc->GetTop(top.put()))&&sameContext(top.get(),ctx);
    }
    com_ptr<Edit> edit(ITfContext* ctx,const std::wstring& text,bool positionOnly=false){
        HWND active=GetFocus();
        if(text.empty()&&editControl(active)&&(GetWindowLongPtrW(active,GWL_STYLE)&ES_PASSWORD))
            winrt::throw_hresult(E_ACCESSDENIED);
        auto session=make_self<Edit>(ctx,text);
        session->caretOnly=positionOnly||offline;
        if(text.empty()&&preedit&&sameContext(ctx,context.get()))session->draft=preedit;
        HRESULT hr=E_FAIL;
        winrt::check_hresult(ctx->RequestEditSession(client,session.get(),TF_ES_SYNC|(text.empty()?TF_ES_READ:TF_ES_READWRITE),&hr));
        winrt::check_hresult(hr);
        // An IME bridge may expose a writable insertion point but no document.
        // A real empty editor is authoritative too: never restore old chat text.
        if(!session->draft&&!session->caretOnly&&text.empty()&&!session->selected&&!session->sensitive){
            HWND focus=GetFocus();
            if(scintillaControl(focus)&&GetAncestor(focus,GA_ROOT)==GetForegroundWindow()&&
               focused(ctx)&&focus==GetFocus()&&
               readScintilla(focus,session->before,session->after,&session->selected)){
                session->scintilla=true;
                session->skipLearning=true;
                session->readable=true;
            }
        }
        return session;
    }
    virtual com_ptr<Edit> readAfterCommit(ITfContext* ctx){return edit(ctx,L"");}
    void finishCommit(){
        auto request=pending;
        if(!request)return;
        if(request->result==TF_S_ASYNC){
            if(GetTickCount64()<deadline)return;
            request->cancelled=true;
            request->result=HRESULT_FROM_WIN32(ERROR_TIMEOUT);
        }
        pending=nullptr;
        KillTimer(popup,1);
        if(FAILED(request->result)){
            if(request->sensitive){clear();return;}
            writeError=request->result;show();return;
        }
        if(request->learnEpoch&&!request->sensitive&&!request->skipLearning&&
           !request->cancelled&&!request->selection.empty()){
            // Only confirmed manual PY sequences and marked user phrases. Never send
            // document context, suffix punctuation, AI choices or previews.
            try{Job::submit(request->selection,request->spelling,false,0,{},{},{},{},{},{},request->learnEpoch,request->reusePhrase);}
            catch(...){/* a failed observation must never replay the commit */}
        }
        auto ctx=context;
        auto queued=std::move(nextPy);
        auto marks=std::move(suffix);
        clear();
        if(!ctx||english||options.uppercase()||!focused(ctx.get()))return;
        if(offline){
            if(!queued.empty()){readCaret(ctx.get());py=std::move(queued);submit();}
            return;
        }
        // A host can grant the write lock but decline an immediate synchronous
        // read. The write has succeeded. Never replay this key into the host.
        com_ptr<Edit> snap;
        try{snap=readAfterCommit(ctx.get());}
        catch(const winrt::hresult_error&){
            if((!marks.empty()||!queued.empty())&&focused(ctx.get())){
                context=ctx;py=std::move(queued);
                if(py.empty()){commit(marks);return;}
                suffix=std::move(marks);
                if(!suffix.empty())deferred=0;
                submit();
            }
            return;
        }
        if(!focused(ctx.get()))return;
        py=std::move(queued);
        acceptSnapshot(ctx.get(),snap.get());
        if(!marks.empty()&&py.empty()){commit(marks);return;}
        if(py.empty()&&target.root){scheduleFocusRead(true);return;}
        submit();
        if(!marks.empty()){deferred=0;suffix=std::move(marks);}
    }
    void commit(std::wstring word,const std::wstring& manual=L"",const std::wstring& storedCode=L""){
        auto ctx=context;
        if(pending||word.empty())return;
        if(!ctx||!focused(ctx.get())){clear();return;}
        if(job)job->cancelled=true;
        job.reset();paging=wantNext=false;deferred=waiting=-1;
        auto request=make_self<Edit>(ctx.get(),word);
        request->draft=preedit;
        if(learning&&!restricted&&!localDraft&&!manual.empty()){
            request->reusePhrase=!storedCode.empty();
            request->spelling=request->reusePhrase?storedCode:py;
            request->selection=manual;request->learnEpoch=learning;
        }
        pending=request;
        deadline=GetTickCount64()+1500;
        HRESULT status=E_FAIL;
        HRESULT hr=ctx->RequestEditSession(client,request.get(),TF_ES_READWRITE|TF_ES_ASYNCDONTCARE,&status);
        if(pending.get()!=request.get())return;
        if(request->result==TF_S_ASYNC){
            request->result=FAILED(hr)?hr:status;
            if(request->result==TF_S_ASYNC)SetTimer(popup,1,10,tick);
        }
        finishCommit();
    }
    // Keep the first press in the composition until its meaning is known.
    // No tentative document edits, backspaces or blocking waits.
    void finishDigit(bool twice,const std::wstring& tail=L""){
        int n=waiting;waiting=-1;
        if(n<0)return;
        bool previous=preferPY;
        if(twice)preferPY=true;
        if(n<int(activeCount())&&(!twice||usePY())){
            bool plain=usePY();
            auto w=active()[n];
            if(twice&&pageIndex)preferPY=previous;
            choose(w,plain,tail);
        }else if(job&&expecting){
            deferred=n;suffix=tail;
        }else{
            KillTimer(popup,1);show();
        }
    }
    // Input can outrun the async preview. Use the available PY list now,
    // without waiting for a model request to finish or changing input mode.
    void ensureImmediatePY(){
        if(!words.empty()||!base.empty()||py.empty()||pageIndex||!expecting)return;
        if(job){
            std::lock_guard guard(job->lock);
            base=job->base;
            userCount=job->userCount;userCodes=job->userCodes;learning=job->learning;
        }
        if(base.empty()){
            base=local.lookup(py);
            if(base.size()>pyPageSize)base.resize(pyPageSize);
        }
    }
    void number(int n){
        ensureImmediatePY();
        if(!usePY()&&!py.empty()&&n<pyPageSize&&n<int(base.size())){
            waiting=n;digitUntil=GetTickCount64()+doublePressMs;
            if(!SetTimer(popup,1,10,tick)){finishDigit(false);return;}
            show();
        }else if(n<int(activeCount()))choose(active()[n],usePY());
        else if(expecting){deferred=n;update();}
    }
    void trackModifier(ITfContext* ctx,WPARAM key,LPARAM flags){
        if(enabled){
            if(!popup&&restricted){try{createPopup();}catch(...){enabled=false;return;}}
            syncWindow();syncCaps(ctx);
        }
        // Only query preferences on relevant keys. Never block normal typing
        // on IPC, the model worker, a file read or a settings-page refresh.
        if(shiftKey(key)||key==VK_CAPITAL||key==VK_SPACE||key==VK_CONTROL||
           key>=VK_OEM_1||(GetKeyState(VK_CAPITAL)&1)||(GetKeyState(VK_SHIFT)<0&&key>='0'&&key<='9'))
            options.refresh();
        if(!(flags&(1L<<30)))heldDigit=0;
        if(shiftKey(key)){
            if(!(flags&(1L<<30)))shiftTap=enabled&&options.enabled(InputOptions::shift)&&!shortcut();
        }else shiftTap=false;

    }
    bool eats(ITfContext* ctx,WPARAM vk){
        if(!enabled||!ctx)return false;
        if(options.toggleKey(vk))return true;
        if(english||options.uppercase()||shortcut())return false;
        bool shift=GetKeyState(VK_SHIFT)<0;
        if(!shift&&(vk==VK_ADD||vk==VK_SUBTRACT))return !py.empty()&&sameContext(ctx,context.get());
        if(inputMark(vk,shift,before))return true;
        if(shift)return false;
        if(vk>='A'&&vk<='Z')return true;
        if(!sameContext(ctx,context.get()))return false;
        if(vk==VK_F8)return canCaptureOnce();
        if(vk==VK_TAB)return !py.empty()&&(expecting||(!words.empty()&&!base.empty()));
        if(vk==VK_ESCAPE)return !py.empty()||!active().empty()||FAILED(writeError);
        if(!py.empty()&&(vk==VK_BACK||vk==VK_RETURN))return true;
        if(vk==VK_SPACE)return !py.empty()||!active().empty();
        return vk>='1'&&vk<'1'+pyPageSize&&(!py.empty()||vk-'1'<activeCount());
    }
    HRESULT STDMETHODCALLTYPE OnTestKeyDown(ITfContext* ctx,WPARAM key,LPARAM flags,BOOL* eaten) noexcept override{
        trackModifier(ctx,key,flags);
        key=normalizeKey(key);
        *eaten=((heldDigit==key||switchHeld==key)&&key&&(flags&(1L<<30)))||eats(ctx,key);
        if(key==VK_CAPITAL)return S_OK;
        if(((key==VK_CONTROL||key==VK_LCONTROL||key==VK_RCONTROL)&&options.enabled(InputOptions::ctrlSpace))||
           (shiftKey(key)&&shiftTap)){
            if(waiting>=0){waiting=-1;try{show();}catch(...){clear();}}
            return S_OK;
        }
        if(!paused.empty()){
            if(!sameContext(ctx,pausedContext.get())||key==VK_ESCAPE)clear();
            return S_OK;
        }
        if(waiting>=0&&((!*eaten&&!shiftKey(key))||!sameContext(ctx,context.get())))clear();
        if(!*eaten&&(english||options.uppercase()))return S_OK;
        bool moved=key==VK_LEFT||key==VK_RIGHT||key==VK_UP||key==VK_DOWN||
                   key==VK_HOME||key==VK_END||key==VK_DELETE||key==VK_BACK||
                   key==VK_PRIOR||key==VK_NEXT||key==VK_RETURN;
        if(!*eaten&&!pending&&(moved||(shortcut()&&(key=='V'||key=='X'||key=='Z'||key=='Y')))){
            // The host performs the edit. Read its actual caret and text after
            // it processes this key, coalescing auto-repeat and undo bursts.
            clear();scheduleFocusRead(true);return S_OK;
        }
        if(!*eaten&&!shiftKey(key))dropFocusRead();
        if(!*eaten&&!shiftKey(key)&&!pending&&context&&(py.empty()||shortcut()))clear();
        return S_OK;
    }
    void acceptSnapshot(ITfContext* ctx,Edit* snap){
        preparePosition(ctx,snap);
        context.copy_from(ctx);
        before=snap->before;after=snap->after;
        if(terminal)currentRow(before,after);
        lastCaret=snap->rect;
        if(terminal||restricted||offline)placeLimited(ctx,snap->rect);
        else {
            location={lastCaret.left,lastCaret.bottom};
            if(IsRectEmpty(&lastCaret)&&!location.x&&!location.y)GetCursorPos(&location);
        }
        if(offline){localDraft=true;return;}
        if(!before.empty()||!after.empty())source=snap->scintilla?L"Scintilla":L"TSF";
        if(snap->selected||snap->sensitive){activeId.clear();before.clear();after.clear();return;}
        target=textTarget(snap);
        if(!target.root||!before.empty())observeText();
        if(target.root&&target.caret.bottom>target.caret.top&&lastCaret.bottom<=lastCaret.top){
            lastCaret=target.caret;
            location={lastCaret.left,lastCaret.bottom};
        }
    }
    void readCaret(ITfContext* ctx){
        clear();
        auto snap=edit(ctx,L"");
        acceptSnapshot(ctx,snap.get());
    }
    const wchar_t* inputMark(WPARAM key,bool shift,const std::wstring& text)const{
        return punctuation(key,shift,text,options.enabled(InputOptions::chinese));
    }
    HRESULT STDMETHODCALLTYPE OnKeyDown(ITfContext* ctx,WPARAM key,LPARAM flags,BOOL* eaten) noexcept override try{
        trackModifier(ctx,key,flags);
        key=normalizeKey(key);
        if(key&&(heldDigit==key||switchHeld==key)&&(flags&(1L<<30))){*eaten=TRUE;return S_OK;}
        *eaten=eats(ctx,key);if(!*eaten)return S_OK;
        if(options.toggleKey(key)){
            if(!(flags&(1L<<30))){switchHeld=key;changeMode(ctx,!english,false);}
            return S_OK;
        }
        if(key==VK_ESCAPE){clear();return S_OK;}
        if(key==VK_F8){
            if(!(flags&(1L<<30))&&target.current()){
                auto once=target;
                once.manualCapture=true;
                once.preferred=Provider::OCR;
                reading=ChatRead::begin(once);
                if(reading){
                    offerCapture=false;
                    SetTimer(popup,1,10,tick);
                    show();
                }
            }
            return S_OK;
        }
        bool shift=GetKeyState(VK_SHIFT)<0;
        // Suppress only recursive delivery inside the same punctuation handler,
        // never a second physical key press or an intentional key repeat.
        const bool markKey=inputMark(key,shift,before)!=nullptr;
        if(markKey&&dispatchingMark==key)return S_OK;
        struct RestoreMark {WPARAM& slot;WPARAM old;~RestoreMark(){slot=old;}} restore{dispatchingMark,dispatchingMark};
        if(markKey)dispatchingMark=key;
        bool digit=!shift&&key>='1'&&key<'1'+pyPageSize;
        if(digit&&(flags&(1L<<30)))return S_OK;
        if(digit)heldDigit=key;
        if(!shift&&!py.empty()&&sameContext(ctx,context.get())&&
           (key==VK_OEM_MINUS||key==VK_OEM_PLUS||key==VK_ADD||key==VK_SUBTRACT)){
            flip(key==VK_OEM_PLUS||key==VK_ADD);return S_OK;
        }
        if((digit||key==VK_SPACE||key==VK_TAB)&&(paging||wantNext)){
            if(pageKeys.size()<8)pageKeys.push_back({key,GetTickCount64()});
            return S_OK;
        }
        if(waiting>=0){
            // While the single press is still pending, let an identical key
            // win over a delayed WM_TIMER. Never append that key as a suffix.
            if(digit&&int(key-'1')==waiting){
                finishDigit(true);return S_OK;
            }
            if(key==VK_BACK){waiting=-1;show();return S_OK;}
            if(auto mark=inputMark(key,shift,before)){finishDigit(false,mark);return S_OK;}
            if(key>='A'&&key<='Z')nextPy+=wchar_t(key-'A'+'a');
            finishDigit(false,digit?std::wstring(1,wchar_t(key)):L"");
            return S_OK;
        }
        if(key==VK_TAB){preferPY=!preferPY;show();return S_OK;}
        if(pending&&pending->result!=TF_S_ASYNC)finishCommit();
        if(inputMark(key,shift,before)){
            if(pending){
                suffix+=inputMark(key,shift,before+pending->insert+suffix);
                return S_OK;
            }
            if(!sameContext(ctx,context.get())||py.empty())readCaret(ctx);
            auto mark=inputMark(key,shift,before);
            if(py.empty())commit(mark);
            else if(!active().empty())choose(active().front(),usePY(),mark);
            else {suffix+=mark;deferred=0;update();}
            return S_OK;
        }
        if(pending){
            if(key>='A'&&key<='Z'&&nextPy.size()<80)nextPy+=wchar_t(key-'A'+'a');
            if(key==VK_BACK&&!nextPy.empty())nextPy.pop_back();
            finishCommit();
            return S_OK;
        }
        if(key==VK_BACK&&!picked.empty()){undoCharacter();return S_OK;}
        if(key==VK_RETURN){commit(py);return S_OK;}
        if(digit){number(int(key-'1'));return S_OK;}
        if(key==VK_SPACE){
            ensureImmediatePY();
            if(!active().empty())choose(active().front(),usePY());
            else {deferred=0;update();}
            return S_OK;
        }
        if(deferred>=0&&key>='A'&&key<='Z'){
            if(nextPy.size()<80)nextPy+=wchar_t(key-'A'+'a');
            return S_OK;
        }
        if(!sameContext(ctx,context.get())||py.empty())readCaret(ctx);
        if(key==VK_BACK){py.pop_back();if(py.empty()){clear();return S_OK;}}
        else if(py.size()<80)py+=wchar_t(key-'A'+'a');
        submit();return S_OK;
    } catch(...){
        clear();
        // Preserve ownership after a commit, even if later candidate UI work fails.
        *eaten=key==VK_SPACE||key==VK_RETURN||(key>='1'&&key<'1'+pyPageSize)||
               inputMark(key,GetKeyState(VK_SHIFT)<0,before)!=nullptr;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE OnTestKeyUp(ITfContext* ctx,WPARAM key,LPARAM,BOOL* e) noexcept override{
        if(heldDigit==normalizeKey(key))heldDigit=0;
        if(key==VK_CAPITAL&&enabled)syncCaps(ctx);
        *e=(switchHeld&&switchHeld==key)||(shiftKey(key)&&shiftTap&&!shortcut());return S_OK;
    }
    HRESULT STDMETHODCALLTYPE OnKeyUp(ITfContext* ctx,WPARAM key,LPARAM,BOOL* e) noexcept override try{
        if(switchHeld&&switchHeld==key){switchHeld=0;*e=TRUE;return S_OK;}
        if(heldDigit==normalizeKey(key))heldDigit=0;
        *e=shiftKey(key)&&shiftTap&&!shortcut();
        if(shiftKey(key))shiftTap=false;
        if(*e)changeMode(ctx,!english,true);
        return S_OK;
    }catch(...){clear();return S_OK;}
    HRESULT STDMETHODCALLTYPE OnPreservedKey(ITfContext*,REFGUID,BOOL* e) noexcept override{*e=FALSE;return S_OK;}
    void focusChanged(bool active)noexcept{
        resetLayout();shiftTap=false;switchHeld=heldDigit=0;clear();
        if(!active)return;
        options.refresh();capsDown=options.uppercase();
        syncWindow();
        if(enabled&&hasKeys)publishOpen();
        if(popup)PostMessageW(popup,syncKeyboardOpen,0,0);
        scheduleFocusRead();
    }
    HRESULT STDMETHODCALLTYPE OnSetFocus(BOOL f) noexcept override{hasKeys=f!=FALSE;focusChanged(hasKeys);return S_OK;}
    HRESULT STDMETHODCALLTYPE OnSetFocus(ITfDocumentMgr* doc,ITfDocumentMgr*) noexcept override{focusChanged(doc!=nullptr);return S_OK;}
    HRESULT STDMETHODCALLTYPE OnInitDocumentMgr(ITfDocumentMgr*) noexcept override{return S_OK;}
    HRESULT STDMETHODCALLTYPE OnUninitDocumentMgr(ITfDocumentMgr*) noexcept override{return S_OK;}
    HRESULT STDMETHODCALLTYPE OnPushContext(ITfContext*) noexcept override{resetLayout();clear();scheduleFocusRead();return S_OK;}
    HRESULT STDMETHODCALLTYPE OnPopContext(ITfContext*) noexcept override{resetLayout();clear();scheduleFocusRead();return S_OK;}
};

struct Factory:implements<Factory,IClassFactory>{
    HRESULT STDMETHODCALLTYPE CreateInstance(IUnknown* outer,REFIID iid,void** out) noexcept override try {
        if(outer)return CLASS_E_NOAGGREGATION;
        return make_self<Tip>()->QueryInterface(iid,out);
    }catch(...){return winrt::to_hresult();}
    HRESULT STDMETHODCALLTYPE LockServer(BOOL lock) noexcept override{
        if(lock)++winrt::get_module_lock();else --winrt::get_module_lock();
        return S_OK;
    }
};
} // namespace zizai

#include "registration.h"

#define API extern "C" __declspec(dllexport) HRESULT __stdcall
STDAPI DllGetClassObject(REFCLSID id,REFIID iid,void** out) try {
    if(id!=zizai::clsid)return CLASS_E_CLASSNOTAVAILABLE;
    return winrt::make_self<zizai::Factory>()->QueryInterface(iid,out);
}catch(...){return winrt::to_hresult();}
STDAPI DllCanUnloadNow() {return winrt::get_module_lock()?S_FALSE:S_OK;}

// Registration-free probe of the same JSON reader and named pipe as the TIP.
API ZiZAIReplay(const wchar_t* op,const char* json,char* output,UINT capacity) noexcept {
    using namespace zizai;
    auto hr=RoInitialize(RO_INIT_MULTITHREADED);
    if(FAILED(hr)&&hr!=RPC_E_CHANGED_MODE)return hr;
    HRESULT result=S_OK;
    try{
        auto data=JsonObject::Parse(to_hstring(json));
        auto response=call(op,data);
        if(wcscmp(op,L"preview")==0||wcscmp(op,L"resolve")==0)
            candidates(response.GetNamedObject(L"data"),wcscmp(op,L"resolve")==0);
        auto bytes=to_string(response.Stringify());
        if(bytes.size()>=capacity)result=E_INVALIDARG;
        else memcpy(output,bytes.c_str(),bytes.size()+1);
    }catch(...){result=E_FAIL;}
    if(SUCCEEDED(hr)){winrt::clear_factory_cache();RoUninitialize();}
    return result;
}
