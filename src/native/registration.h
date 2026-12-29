#pragma once
// Machine-wide COM and TSF definitions. Enabling this TIP for the original
// interactive user is a separate, unprivileged step in setup-ime.ps1.
namespace zizai {
constexpr GUID profileId={0xe938a14c,0x60ac,0x4659,{0xa7,0x2a,0xd2,0x97,0xd9,0x3f,0xfa,0x44}};
constexpr LANGID lang=0x0804;
constexpr wchar_t displayName[]=L"自在极意 AI拼音输入法";

inline std::wstring classKey(){
    wchar_t id[40]{};
    StringFromGUID2(clsid,id,40);
    return std::wstring(L"SOFTWARE\\Classes\\CLSID\\")+id;
}
inline void writeValue(HKEY k,const wchar_t* name,const wchar_t* value){
    winrt::check_win32(RegSetValueExW(k,name,0,REG_SZ,
        reinterpret_cast<const BYTE*>(value),DWORD((wcslen(value)+1)*sizeof(wchar_t))));
}
inline void removeCOM(const std::wstring& key){
    auto server=key+L"\\InprocServer32";
    for(auto& part:{server,key}){
        auto status=RegDeleteKeyExW(HKEY_LOCAL_MACHINE,part.c_str(),KEY_WOW64_64KEY,0);
        if(status!=ERROR_FILE_NOT_FOUND)winrt::check_win32(status);
    }
}
struct Key {
    HKEY value=nullptr;
    ~Key(){if(value)RegCloseKey(value);}
};
inline void createCOM(const std::wstring& key,const std::wstring& file){
    Key cls;
    DWORD disposition=0;
    winrt::check_win32(RegCreateKeyExW(HKEY_LOCAL_MACHINE,key.c_str(),0,nullptr,0,
        KEY_WRITE|KEY_WOW64_64KEY,nullptr,&cls.value,&disposition));
    if(disposition!=REG_CREATED_NEW_KEY)throw winrt::hresult_error(HRESULT_FROM_WIN32(ERROR_ALREADY_EXISTS));
    try{
        writeValue(cls.value,nullptr,displayName);
        Key server;
        winrt::check_win32(RegCreateKeyExW(cls.value,L"InprocServer32",0,nullptr,0,
            KEY_WRITE|KEY_WOW64_64KEY,nullptr,&server.value,nullptr));
        writeValue(server.value,nullptr,file.c_str());
        writeValue(server.value,L"ThreadingModel",L"Apartment");
    }catch(...){removeCOM(key);throw;}
}
inline HRESULT registration(bool install) try{
    auto dir=baseDir();
    if(GetFileAttributesW((dir+L"installed.flag").c_str())==INVALID_FILE_ATTRIBUTES)
        return E_ACCESSDENIED;
    wchar_t path[32768];
    DWORD count=GetModuleFileNameW(module,path,32768);
    if(!count||count>=32768)return E_FAIL;
    auto key=classKey();
    com_ptr<ITfInputProcessorProfileMgr> profiles;
    com_ptr<ITfCategoryMgr> categories;
    winrt::check_hresult(CoCreateInstance(CLSID_TF_InputProcessorProfiles,nullptr,
        CLSCTX_INPROC_SERVER,IID_PPV_ARGS(profiles.put())));
    winrt::check_hresult(CoCreateInstance(CLSID_TF_CategoryMgr,nullptr,
        CLSCTX_INPROC_SERVER,IID_PPV_ARGS(categories.put())));
    const GUID caps[]={GUID_TFCAT_TIP_KEYBOARD,GUID_TFCAT_TIPCAP_IMMERSIVESUPPORT,
                       GUID_TFCAT_TIPCAP_COMLESS};
    auto addCategories=[&]() -> HRESULT {
        for(auto& cat:caps){
            auto hr=categories->RegisterCategory(clsid,cat,clsid);
            if(FAILED(hr)){
                for(auto& previous:caps){
                    if(previous==cat)break;
                    categories->UnregisterCategory(clsid,previous,clsid);
                }
                return hr;
            }
        }
        return S_OK;
    };
    auto removeCategories=[&](){
        for(auto& cat:caps)categories->UnregisterCategory(clsid,cat,clsid);
    };
    auto hasProfile=[&](){
        TF_INPUTPROCESSORPROFILE profile{};
        return SUCCEEDED(profiles->GetProfile(TF_PROFILETYPE_INPUTPROCESSOR,lang,clsid,profileId,nullptr,&profile));
    };
    auto addProfile=[&]() -> HRESULT {
        auto hr=profiles->RegisterProfile(clsid,lang,profileId,displayName,
            DWORD(std::size(displayName)-1),path,count,0,nullptr,0,FALSE,0);
        if(FAILED(hr))return hr;
        hr=addCategories();
        if(FAILED(hr))profiles->UnregisterProfile(clsid,lang,profileId,0);
        return hr;
    };
    wchar_t registered[32768]{};
    DWORD size=sizeof(registered);
    auto code=RegGetValueW(HKEY_LOCAL_MACHINE,(key+L"\\InprocServer32").c_str(),
        nullptr,RRF_RT_REG_SZ,0,registered,&size);
    if(code!=ERROR_FILE_NOT_FOUND){
        winrt::check_win32(code);
        if(_wcsicmp(path,registered))return E_ACCESSDENIED;
        if(install){
            if(hasProfile()){
                // Refresh capabilities without removing the user's active profile.
                winrt::check_hresult(addCategories());
                return S_OK;
            }
            // A previous partial update may have left COM registered while the
            // TSF profile was missing. Complete the profile registration.
            auto hr=addProfile();
            if(FAILED(hr))removeCOM(key);
            return hr;
        }
        if(hasProfile()){
            winrt::check_hresult(profiles->UnregisterProfile(clsid,lang,profileId,0));
        }
        removeCategories();
        removeCOM(key);
        return S_OK;
    }
    if(!install){
        if(hasProfile()){
            winrt::check_hresult(profiles->UnregisterProfile(clsid,lang,profileId,0));
            removeCategories();
            return S_OK;
        }
        return S_FALSE;
    }
    if(hasProfile()){
        // COM is missing but TSF still has an orphan profile from a partial
        // update. Clear it before creating the new registration.
        winrt::check_hresult(profiles->UnregisterProfile(clsid,lang,profileId,0));
        removeCategories();
    }
    createCOM(key,path);
    auto hr=addProfile();
    if(FAILED(hr))removeCOM(key);
    return hr;
}catch(...){return winrt::to_hresult();}
inline HRESULT setRegistration(bool install){
    HRESULT hr=CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);
    if(FAILED(hr)&&hr!=RPC_E_CHANGED_MODE)return hr;
    HRESULT result=registration(install);
    if(SUCCEEDED(hr))CoUninitialize();
    return result;
}
}
STDAPI DllRegisterServer(){return zizai::setRegistration(true);}
STDAPI DllUnregisterServer(){return zizai::setRegistration(false);}
