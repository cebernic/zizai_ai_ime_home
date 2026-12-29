#pragma once
#define NOMINMAX
#include <windows.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Data.Json.h>
#include <string>
#include <vector>
#include <stdexcept>
#include <appmodel.h>
#include "search_client.h"

extern HMODULE module;
namespace zizai {
using namespace winrt::Windows::Data::Json;
using winrt::to_string;
using winrt::to_hstring;
using winrt::hstring;
using Handle = winrt::handle;

inline std::wstring baseDir() {
    wchar_t path[32768];
    DWORD n=GetModuleFileNameW(module,path,32768);
    if(!n || n>=32768) throw std::runtime_error("IME path");
    std::wstring file(path,n);
    return file.substr(0,file.find_last_of(L'\\')+1);
}

// The registered TIP only trusts its sibling executable. A replay/test
// client from the checkout may also use that machine-registered runtime.
inline std::wstring runtimeDir(){
    auto local=baseDir();
    if(GetFileAttributesW((local+L"installed.flag").c_str())!=INVALID_FILE_ATTRIBUTES)return local;
    wchar_t path[32768];DWORD size=sizeof(path);
    auto rc=RegGetValueW(HKEY_LOCAL_MACHINE,
        L"SOFTWARE\\Classes\\CLSID\\{0154B93E-7696-4F77-9343-22738BCA830D}\\InprocServer32",
        nullptr,RRF_RT_REG_SZ|RRF_SUBKEY_WOW6464KEY,nullptr,path,&size);
    if(rc==ERROR_FILE_NOT_FOUND||rc==ERROR_PATH_NOT_FOUND)return local;
    winrt::check_win32(rc);
    std::wstring file(path);
    auto slash=file.find_last_of(L'\\');
    auto dir=file.substr(0,slash+1);
    if(slash==std::wstring::npos||_wcsnicmp(path+slash+1,L"ZiZAIIME",8)||
       GetFileAttributesW((dir+L"installed.flag").c_str())==INVALID_FILE_ATTRIBUTES)
        throw std::runtime_error("invalid TIP registration");
    return dir;
}

inline std::string pipeExchange(const std::string& bytes){
    DWORD session;
    winrt::check_bool(ProcessIdToSessionId(GetCurrentProcessId(),&session));
    auto path=L"\\\\.\\pipe\\ZiZAI.v1."+std::to_wstring(session)+L".installed";
    Handle pipe;
    for(int i=0;i<3;++i) {
        HANDLE h=CreateFileW(path.c_str(),GENERIC_READ|GENERIC_WRITE,0,nullptr,OPEN_EXISTING,
                             SECURITY_SQOS_PRESENT|SECURITY_IDENTIFICATION,nullptr);
        if(h!=INVALID_HANDLE_VALUE){pipe.attach(h);break;}
        if(GetLastError()!=ERROR_PIPE_BUSY || !WaitNamedPipeW(path.c_str(),150))break;
    }
    if(!pipe) throw std::runtime_error("core offline");
    ULONG pid;
    winrt::check_bool(GetNamedPipeServerProcessId(pipe.get(),&pid));
    Handle proc(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,pid));
    wchar_t file[32768]; DWORD n=32768;
    winrt::check_bool(QueryFullProcessImageNameW(proc.get(),0,file,&n));
    static const auto trustedCore=runtimeDir()+L"ZiZAICore.exe";
    if(_wcsicmp(file,trustedCore.c_str())) throw std::runtime_error("wrong core");
    DWORD written;
    winrt::check_bool(WriteFile(pipe.get(),bytes.data(),DWORD(bytes.size()),&written,nullptr));
    if(written!=bytes.size()) throw std::runtime_error("short write");
    std::string response;
    char buf[8192];
    do {
        DWORD size;
        winrt::check_bool(ReadFile(pipe.get(),buf,sizeof(buf),&size,nullptr));
        if(!size || response.size()+size>524288)throw std::runtime_error("invalid response");
        response.append(buf,size);
    }while(response.back()!='\n');
    return response;
}

inline JsonObject call(const wchar_t* op, const JsonObject& data) {
    JsonObject request;
    request.SetNamedValue(L"op",JsonValue::CreateStringValue(op));
    request.SetNamedValue(L"data",data);
    auto bytes=to_string(request.Stringify())+"\n";
    auto response=searchHost()?searchExchange(bytes):pipeExchange(bytes);
    auto reply=JsonObject::Parse(to_hstring(response));
    if(reply.HasKey(L"error"))throw std::runtime_error(to_string(reply.GetNamedString(L"error")));
    return reply;
}

inline JsonObject snapshot(const std::wstring& window,const std::wstring& edit,
                           const std::wstring& py,bool paused,const std::wstring& after={}) {
    JsonObject input;
    input.SetNamedValue(L"Window",JsonValue::CreateStringValue(window));
    input.SetNamedValue(L"After",JsonValue::CreateStringValue(after));
    input.SetNamedValue(L"Edit",JsonValue::CreateStringValue(edit));
    input.SetNamedValue(L"Pinyin",JsonValue::CreateStringValue(py));
    input.SetNamedValue(L"Paused",JsonValue::CreateBooleanValue(paused));
    return input;
}
inline std::vector<std::wstring> candidates(const JsonObject& data,bool final) {
    std::vector<std::wstring> words;
    if(final) {
        for(auto v:data.GetNamedObject(L"result").GetNamedArray(L"ranking"))
            words.emplace_back(v.GetObject().GetNamedString(L"word").c_str());
    } else if(data.GetNamedValue(L"words").ValueType()==JsonValueType::Array) {
        for(auto v:data.GetNamedArray(L"words")) words.emplace_back(v.GetString().c_str());
    }
    return words;
}
} // namespace zizai
