#pragma once
namespace zizai {
struct InputOptions {
    // Stored as one per-user DWORD by cmd/zizai/preferences_windows.go.
    static constexpr DWORD shift=1,ctrlSpace=2,capsLock=4,chinese=8,newWindowEnglish=32,
        defaults=shift|ctrlSpace|capsLock|chinese;
    DWORD flags=defaults;
    const wchar_t* name=nullptr;
    void bind(){
        name=L"InputOptions";
        refresh();
    }
    void refresh() noexcept {
        if(!name)return;
        DWORD value=0,size=sizeof(value);
        if(searchHost()){
            // Retain the last known shortcuts while the core restarts.
            if(readSearchOptions(value))flags=(value&(shift|ctrlSpace))?value:value|shift;
            return;
        }
        auto result=RegGetValueW(HKEY_CURRENT_USER,L"Software\\ZiZAI",name,RRF_RT_REG_DWORD,
                                 nullptr,&value,&size);
        if(result==ERROR_FILE_NOT_FOUND){
            size=sizeof(value);
            result=RegGetValueW(HKEY_CURRENT_USER,L"Software\\ZiZAI",L"DevInputOptions",RRF_RT_REG_DWORD,
                                nullptr,&value,&size);
        }
        if(result==ERROR_SUCCESS){
            DWORD version=0;
            size=sizeof(version);
            if(RegGetValueW(HKEY_CURRENT_USER,L"Software\\ZiZAI",L"InputOptionsVersion",RRF_RT_REG_DWORD,
                           nullptr,&version,&size)!=ERROR_SUCCESS||version<2)value|=capsLock;
            flags=(value&(shift|ctrlSpace))?value:value|shift;
        }
        else if(result==ERROR_FILE_NOT_FOUND)flags=defaults;
    }
    bool enabled(DWORD option)const{return (flags&option)!=0;}
    bool uppercase()const{return enabled(capsLock)&&(GetKeyState(VK_CAPITAL)&1)!=0;}
    bool toggleKey(WPARAM key)const{
        if(key!=VK_SPACE)return false;
        if(GetKeyState(VK_SHIFT)<0||GetKeyState(VK_MENU)<0||
           GetKeyState(VK_LWIN)<0||GetKeyState(VK_RWIN)<0)return false;
        bool ctrl=GetKeyState(VK_CONTROL)<0;
        return ctrl&&enabled(ctrlSpace);
    }
};

inline bool shiftKey(WPARAM key){
    return key==VK_SHIFT||key==VK_LSHIFT||key==VK_RSHIFT;
}
inline bool shortcut(){
    return GetKeyState(VK_CONTROL)<0||GetKeyState(VK_MENU)<0||
           GetKeyState(VK_LWIN)<0||GetKeyState(VK_RWIN)<0;
}
inline bool openQuote(const std::wstring& before,wchar_t left,wchar_t right){
    auto l=before.rfind(left),r=before.rfind(right);
    return l==std::wstring::npos||(r!=std::wstring::npos&&r>l);
}
// Standard US/Chinese keyboard positions. Pair quotes from the actual caret
// context rather than a process-wide toggle that leaks between documents.
inline const wchar_t* punctuation(WPARAM key,bool shift,const std::wstring& before,bool chinese=true){
    if(!chinese){
        if(shift&&key>='0'&&key<='9'){
            static constexpr const wchar_t* marks[]={L")",L"!",L"@",L"#",L"$",L"%",L"^",L"&",L"*",L"("};
            return marks[key-'0'];
        }
        switch(key){
        case VK_OEM_COMMA:return shift?L"<":L",";
        case VK_OEM_PERIOD:return shift?L">":L".";
        case VK_OEM_1:return shift?L":":L";";
        case VK_OEM_2:return shift?L"?":L"/";
        case VK_OEM_3:return shift?L"~":L"`";
        case VK_OEM_4:return shift?L"{":L"[";
        case VK_OEM_5:case VK_OEM_102:return shift?L"|":L"\\";
        case VK_OEM_6:return shift?L"}":L"]";
        case VK_OEM_7:return shift?L"\"":L"'";
        case VK_OEM_MINUS:return shift?L"_":L"-";
        case VK_OEM_PLUS:return shift?L"+":L"=";
        default:return nullptr;
        }
    }
    if(shift && key>='0'&&key<='9'){
        static constexpr const wchar_t* marks[]={L"）",L"！",L"＠",L"＃",L"￥",L"％",L"……",L"＆",L"＊",L"（"};
        return marks[key-'0'];
    }
    switch(key){
    case VK_OEM_COMMA:return shift?L"《":L"，";
    case VK_OEM_PERIOD:return shift?L"》":L"。";
    case VK_OEM_1:return shift?L"：":L"；";
    case VK_OEM_2:return shift?L"？":L"、";
    case VK_OEM_3:return shift?L"～":L"·";
    case VK_OEM_4:return shift?L"｛":L"【";
    case VK_OEM_5:case VK_OEM_102:return shift?L"｜":L"、";
    case VK_OEM_6:return shift?L"｝":L"】";
    case VK_OEM_7:
        if(shift)return openQuote(before,L'“',L'”')?L"“":L"”";
        return openQuote(before,L'‘',L'’')?L"‘":L"’";
    case VK_OEM_MINUS:return shift?L"——":L"－";
    case VK_OEM_PLUS:return shift?L"＋":L"＝";
    default:return nullptr;
    }
}
}
