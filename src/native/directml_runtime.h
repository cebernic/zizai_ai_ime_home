#pragma once
#include <windows.h>
#include <filesystem>
#include <fstream>
#include <cstring>

// Some earlier installs copied the Windows inbox DLL into runtime/directml.
// Its resources can live separately in SystemResources. Prefer the private
// build unless it is byte-for-byte the same as the inbox DLL.
inline bool useInboxDirectML(const std::filesystem::path& local) {
    namespace fs=std::filesystem;
    wchar_t dir[32768]{};
    auto length=GetSystemDirectoryW(dir,32768);
    if(!length || length>=32768)return false;
    const auto inbox=fs::path(dir)/L"DirectML.dll";
    std::error_code ec;
    const auto size=fs::file_size(inbox,ec);
    if(ec || size==0)return false;
    if(!fs::exists(local,ec))return !ec;
    if(fs::file_size(local,ec)!=size || ec)return false;
    std::ifstream a(local,std::ios::binary), b(inbox,std::ios::binary);
    char x[16384],y[16384];
    for(auto left=size;left;){
        auto n=left<sizeof(x)?left:sizeof(x);
        if(!a.read(x,n) || !b.read(y,n) || std::memcmp(x,y,n))return false;
        left-=n;
    }
    return true;
}
