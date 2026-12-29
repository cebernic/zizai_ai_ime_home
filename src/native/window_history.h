#pragma once
#include <commctrl.h>
#include <list>
#pragma comment(lib,"comctl32.lib")

namespace zizai {
// A profile contains routing facts only. Never retain a draft, screen
// image, document, UIA range or TSF object across activations.
enum class Provider { Unknown, TSF, Scintilla, UIA, Win32, Feed, OCR };
enum class Coverage { Unknown, Local, Multiline };
struct ControlProfile {
    Provider preferred=Provider::Unknown;
    Coverage coverage=Coverage::Unknown;
    unsigned failures=0;
    int em=0;
    UINT dpi=0;
    RECT area{};
    bool initialized=false;
    // A fresh draft needs four Han characters. Only remember the threshold
    // state, never any of the characters used to establish it.
    bool fresh=false;
    void observe(bool empty,bool enough){
        if(empty)fresh=true;
        else if(enough)fresh=false;
    }
    void success(Provider p,bool multiline){
        failures=0;
        if(preferred!=p)coverage=Coverage::Unknown;
        preferred=p;
        if(multiline)coverage=Coverage::Multiline;
        else if(coverage==Coverage::Unknown)coverage=Coverage::Local;
    }
    void failed(){
        if(++failures>=3){preferred=Provider::Unknown;coverage=Coverage::Unknown;failures=0;}
    }
};
struct WindowHistory {
    static constexpr size_t capacity=64;
    static constexpr UINT interval=5*60*1000;
    static constexpr GUID compartment={0xbc4a9a4f,0x902e,0x4120,{0xb6,0x49,0x14,0xdc,0x58,0x5e,0xc3,0xba}};
    static std::wstring contextId(ITfContext* ctx,TfClientId client,bool create){
        winrt::com_ptr<ITfCompartmentMgr> mgr;
        winrt::com_ptr<ITfCompartment> slot;
        if(!ctx||FAILED(ctx->QueryInterface(IID_PPV_ARGS(mgr.put())))||
           FAILED(mgr->GetCompartment(compartment,slot.put()))||!slot)return {};
        VARIANT value{};
        auto hr=slot->GetValue(&value);
        std::wstring id;
        if(SUCCEEDED(hr)&&value.vt==VT_BSTR&&SysStringLen(value.bstrVal)==38)
            id.assign(value.bstrVal,38);
        VariantClear(&value);
        if(FAILED(hr)||!id.empty()||!create)return id;
        GUID guid{};wchar_t name[40]{};
        if(FAILED(CoCreateGuid(&guid))||!StringFromGUID2(guid,name,40))return {};
        value.vt=VT_BSTR;value.bstrVal=SysAllocString(name);
        if(!value.bstrVal)return {};
        hr=slot->SetValue(client,&value);
        VariantClear(&value);
        return SUCCEEDED(hr)?name:L"";
    }
    // A numeric HWND can be recycled before the next sweep. This marker
    // lives on the actual window, not the number. No keystrokes are read.
    static constexpr UINT refresh=WM_APP+37;
    HWND receiver=nullptr;
    static LRESULT CALLBACK lifetime(HWND hwnd,UINT msg,WPARAM w,LPARAM l,UINT_PTR id,DWORD_PTR data){
        auto owner=reinterpret_cast<HWND>(data);
        if(msg==WM_LBUTTONUP&&owner&&GetWindowThreadProcessId(owner,nullptr)==GetCurrentThreadId())
            PostMessageW(owner,refresh,id,reinterpret_cast<LPARAM>(hwnd));
        if(msg==WM_NCDESTROY)RemoveWindowSubclass(hwnd,lifetime,id);
        return DefSubclassProc(hwnd,msg,w,l);
    }
    struct Lifetime {
        HWND hwnd;
        inline static std::atomic<UINT_PTR> next{0};
        const UINT_PTR marker=++next;
        explicit Lifetime(HWND h):hwnd(h){}
        Lifetime(const Lifetime&)=delete;
        bool alive()const{
            DWORD_PTR data=0;
            return GetWindowThreadProcessId(hwnd,nullptr)==GetCurrentThreadId()&&
                GetWindowSubclass(hwnd,lifetime,marker,&data);
        }
        ~Lifetime(){
            if(alive())RemoveWindowSubclass(hwnd,lifetime,marker);
        }
    };
    using Tag=std::shared_ptr<Lifetime>;
    struct Entry {
        Tag root,focus;
        std::wstring id;
        ControlProfile profile;
        bool alive()const{
            return root->alive()&&(root==focus||focus->alive())&&
                GetAncestor(focus->hwnd,GA_ROOT)==root->hwnd;
        }
    };
    std::list<Entry> entries;
    void sweep(){
        entries.remove_if([](auto& e){return !e.alive();});
    }
    // A tabbed app can expose many TSF contexts through one HWND. Install
    // at most one lifetime marker on that window for this service.
    Tag tag(HWND hwnd){
        for(auto& e:entries){
            if(e.root->hwnd==hwnd&&e.root->alive())return e.root;
            if(e.focus->hwnd==hwnd&&e.focus->alive())return e.focus;
        }
        auto t=std::make_shared<Lifetime>(hwnd);
        return SetWindowSubclass(hwnd,lifetime,t->marker,reinterpret_cast<DWORD_PTR>(receiver))?t:nullptr;
    }
    ControlProfile* find(HWND root,HWND focus,const std::wstring& id,bool create){
        if(id.empty()||!root||!focus||GetWindowThreadProcessId(focus,nullptr)!=GetCurrentThreadId()||
           GetWindowThreadProcessId(root,nullptr)!=GetCurrentThreadId()||GetAncestor(focus,GA_ROOT)!=root)return nullptr;
        for(auto i=entries.begin();i!=entries.end();){
            if(i->root->hwnd!=root||i->focus->hwnd!=focus||i->id!=id){++i;continue;}
            if(!i->alive()){i=entries.erase(i);continue;}
            entries.splice(entries.begin(),entries,i);
            return &entries.front().profile;
        }
        if(!create)return nullptr;
        auto r=tag(root),f=focus==root?r:tag(focus);
        if(!r||!f)return nullptr;
        entries.push_front({r,f,id,{}});
        if(entries.size()>capacity)entries.pop_back();
        return &entries.front().profile;
    }
};
}
