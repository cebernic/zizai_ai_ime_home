#pragma once
#include <msctf.h>

namespace zizai {

// Some IMM bridges publish their insertion point only after the first
// composition update. Keep one TSF composition alive until commit or cancel.
// No simulated WM_IME_* messages, document-wide reads or synthetic keys.
struct Preedit : winrt::implements<Preedit,ITfCompositionSink,ITfEditSession,winrt::non_agile> {
    static constexpr UINT terminatedMessage=WM_APP+20;
    HWND notify;
    UINT_PTR epoch;
    winrt::com_ptr<ITfComposition> composition;
    std::wstring spelling;
    bool terminated=false;
    Preedit(HWND hwnd,UINT_PTR generation):notify(hwnd),epoch(generation){}

    // Ask for the end of the *composition*, not the pre-composition selection.
    // Some stores implement extents only for a nonempty range.
    static RECT extent(ITfContext* ctx,TfEditCookie ec,ITfRange* range)noexcept{
        winrt::com_ptr<ITfContextView> view;
        if(FAILED(ctx->GetActiveView(view.put()))||!view)return {};
        winrt::com_ptr<ITfRange> end;
        RECT r{};BOOL clipped=FALSE;
        if(SUCCEEDED(range->Clone(end.put()))&&end&&
           SUCCEEDED(end->Collapse(ec,TF_ANCHOR_END))&&
           SUCCEEDED(view->GetTextExt(ec,end.get(),&r,&clipped))&&!clipped&&r.bottom>r.top)return r;
        if(SUCCEEDED(view->GetTextExt(ec,range,&r,&clipped))&&!clipped&&r.bottom>r.top){
            r.left=r.right;
            return r;
        }
        return {};
    }

    RECT position(ITfContext* ctx,TfEditCookie ec)const noexcept{
        winrt::com_ptr<ITfRange> range;
        if(!composition||FAILED(composition->GetRange(range.put()))||!range)return {};
        return extent(ctx,ec,range.get());
    }

    // Only replace a range still containing our own provisional spelling.
    // The host may have independently ended conversion or changed the range.
    bool owns(TfEditCookie ec,ITfRange* range)const noexcept{
        if(spelling.empty()){
            BOOL empty=FALSE;
            return SUCCEEDED(range->IsEmpty(ec,&empty))&&empty;
        }
        WCHAR buffer[81];ULONG count=0;
        return SUCCEEDED(range->GetText(ec,0,buffer,ULONG(std::size(buffer)),&count))&&
               count==spelling.size()&&spelling.compare(0,count,buffer,count)==0;
    }

    HRESULT replace(ITfContext* ctx,TfEditCookie ec,ITfRange* selection,
                    const std::wstring& value,bool final,RECT& box)noexcept try{
        if(terminated)return E_ABORT;
        if(!composition){
            if(final)return E_ABORT;
            BOOL empty=FALSE;
            if(FAILED(selection->IsEmpty(ec,&empty))||!empty)return S_FALSE;
            winrt::com_ptr<ITfContextComposition> manager;
            winrt::check_hresult(ctx->QueryInterface(IID_PPV_ARGS(manager.put())));
            winrt::check_hresult(manager->StartComposition(ec,selection,this,composition.put()));
            if(!composition)return S_FALSE;
        }
        auto current=composition;
        winrt::com_ptr<ITfRange> range;
        winrt::check_hresult(current->GetRange(range.put()));
        if(!range||!owns(ec,range.get()))return E_ABORT;
        auto copy=value;
        winrt::check_hresult(range->SetText(ec,0,value.data(),LONG(value.size())));
        spelling.swap(copy);
        if(terminated)return E_ABORT;
        if(SUCCEEDED(range->Collapse(ec,TF_ANCHOR_END))){
            TF_SELECTION caret{range.get(),{TF_AE_NONE,FALSE}};
            ctx->SetSelection(ec,1,&caret);
        }
        if(final){
            // Text is already replaced. A failed end notification must
            // never cause the selected word to be inserted a second time.
            notify=nullptr;
            spelling.clear();
            composition=nullptr;
            current->EndComposition(ec);
        }else box=position(ctx,ec);
        return S_OK;
    }catch(...){return winrt::to_hresult();}

    void erase(TfEditCookie ec,ITfComposition* current)noexcept{
        winrt::com_ptr<ITfRange> range;
        if(!spelling.empty()&&SUCCEEDED(current->GetRange(range.put()))&&range&&owns(ec,range.get())){
            spelling.clear();
            range->SetText(ec,0,nullptr,0);
        }
    }
    HRESULT STDMETHODCALLTYPE OnCompositionTerminated(TfEditCookie ec,ITfComposition* current)noexcept override{
        auto self=get_strong();
        terminated=true;
        composition=nullptr;
        if(current)erase(ec,current);
        if(notify)PostMessageW(notify,terminatedMessage,epoch,0);
        return S_OK;
    }
    // The edit session can outlive focus loss. It only addresses the original
    // composition and does not keep the TIP or any new document alive.
    HRESULT STDMETHODCALLTYPE DoEditSession(TfEditCookie ec)noexcept override{
        auto current=std::move(composition);
        if(!current)return S_OK;
        erase(ec,current.get());
        return terminated?S_OK:current->EndComposition(ec);
    }
    void cancel(ITfContext* ctx,TfClientId client)noexcept{
        notify=nullptr;
        if(!composition||!ctx)return;
        HRESULT status=E_FAIL;
        HRESULT hr=ctx->RequestEditSession(client,this,TF_ES_READWRITE|TF_ES_ASYNCDONTCARE,&status);
        if(FAILED(hr)||FAILED(status))composition=nullptr;
    }
};
}
