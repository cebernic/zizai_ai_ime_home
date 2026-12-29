#pragma once
#include <mutex>

namespace zizai {
// This transport is only for the OS search package. Unrelated containers
// retain their offline dictionary. No cross-process handles are required.
inline bool searchHost()noexcept{
    static const bool match=[](){
        wchar_t path[MAX_PATH]{},family[PACKAGE_FAMILY_NAME_MAX_LENGTH+1]{};
        UINT32 length=UINT32(std::size(family));
        if(GetPackageFamilyName(GetCurrentProcess(),&length,family)!=ERROR_SUCCESS||
           !GetModuleFileNameW(nullptr,path,MAX_PATH))return false;
        path[MAX_PATH-1]=0;
        auto name=wcsrchr(path,L'\\');
        return name&&((!_wcsicmp(name+1,L"SearchHost.exe")&&!_wcsicmp(family,L"MicrosoftWindows.Client.CBS_cw5n1h2txyewy"))||
                      (!_wcsicmp(name+1,L"SearchApp.exe")&&!_wcsicmp(family,L"Microsoft.Windows.Search_cw5n1h2txyewy")));
    }();
    return match;
}

// Match internal/transport/search_windows.go. Each request is serialized
// on a worker thread. The keyboard thread only reads the options DWORD.
struct SearchPage {
    volatile DWORD magic,options;
    volatile LONG request,reply;
    DWORD inputLen,outputLen;
    char input[16384],output[65536];
};
static_assert(sizeof(SearchPage)==81944);
struct SearchView {
    winrt::handle file;
    SearchPage* page=nullptr;
    explicit SearchView(DWORD access)noexcept:
        file(OpenFileMappingW(access,FALSE,L"ZiZAI.Search.v1")){
        if(file)page=static_cast<SearchPage*>(MapViewOfFile(file.get(),access,0,0,sizeof(SearchPage)));
    }
    ~SearchView(){if(page)UnmapViewOfFile(page);}
    bool ready()const noexcept{return page&&page->magic==0x31535A5A;}
};
inline bool readSearchOptions(DWORD& flags)noexcept{
    SearchView view(FILE_MAP_READ);
    if(!view.ready())return false;
    flags=view.page->options&0x2f; // Shift, Ctrl+Space, Caps Lock, punctuation, new-window English
    return true;
}
inline std::string searchExchange(const std::string& bytes){
    static std::mutex serial;
    std::lock_guard guard(serial);
    SearchView view(FILE_MAP_READ|FILE_MAP_WRITE);
    auto p=view.page;
    if(!view.ready()||bytes.size()>sizeof(p->input))throw std::runtime_error("search offline");
    winrt::handle request(OpenEventW(EVENT_MODIFY_STATE,FALSE,L"ZiZAI.Search.v1.request"));
    winrt::handle reply(OpenEventW(SYNCHRONIZE,FALSE,L"ZiZAI.Search.v1.reply"));
    if(!request||!reply)throw std::runtime_error("search signals");
    DWORD ticket=DWORD(p->request)+1;
    if(!ticket)ticket=1;
    struct Clear {
        SearchPage* p;
        ~Clear(){SecureZeroMemory(p->input,sizeof(p->input));SecureZeroMemory(p->output,sizeof(p->output));}
    } cleanup{p};
    memcpy(p->input,bytes.data(),bytes.size());
    p->inputLen=DWORD(bytes.size());
    InterlockedExchange(&p->request,LONG(ticket));
    winrt::check_bool(SetEvent(request.get()));
    auto deadline=GetTickCount64()+2000;
    for(;;){
        auto now=GetTickCount64();
        if(now>=deadline||WaitForSingleObject(reply.get(),DWORD(deadline-now))!=WAIT_OBJECT_0)
            throw std::runtime_error("search timeout");
        if(DWORD(InterlockedCompareExchange(&p->reply,0,0))!=ticket)continue;
        DWORD n=p->outputLen;
        if(!n||n>sizeof(p->output))throw std::runtime_error("invalid search reply");
        return {p->output,n};
    }
}
}
