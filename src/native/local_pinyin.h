#pragma once
#include <string_view>

namespace zizai {
// RCDATA is mapped read-only. No file, model, COM activation or pipe is
// required for lookup, even when the caller lives inside an AppContainer.
struct LocalPinyin {
    const char* data=nullptr;
    const DWORD* index=nullptr;
    size_t count=0;
    explicit LocalPinyin(HMODULE dll){
        auto res=FindResourceW(dll,MAKEINTRESOURCEW(201),RT_RCDATA);
        if(!res)return;
        DWORD bytes=SizeofResource(dll,res);
        data=static_cast<const char*>(LockResource(LoadResource(dll,res)));
        if(!data||bytes<8)return;
        index=reinterpret_cast<const DWORD*>(data);
        if(index[0]<8||index[0]>bytes||index[0]%4)return;
        size_t n=index[0]/4-1;
        if(index[n]==bytes)count=n;
    }
    std::string_view row(size_t i)const{
        if(i>=count||index[i+1]>index[count]||index[i]>=index[i+1])return {};
        return {data+index[i],index[i+1]-index[i]};
    }
    std::string_view find(std::string_view code,bool partial=false)const{
        size_t lo=0,hi=count;
        while(lo<hi){
            auto mid=lo+(hi-lo)/2;
            auto r=row(mid);
            if(r.substr(0,r.find('\t'))<code)lo=mid+1;
            else hi=mid;
        }
        auto r=row(lo);
        auto sep=r.find('\t');
        if(sep==r.npos||(!partial&&sep!=code.size())||r.substr(0,code.size())!=code)return {};
        return r.substr(sep+1);
    }
    static std::wstring first(std::string_view record){
        auto word=record.substr(0,record.find('\t'));
        std::wstring out(word.size(),0);
        out.resize(MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,word.data(),int(word.size()),out.data(),int(out.size())));
        return out;
    }
    // The ! and ? rows contain singles only, in dictionary frequency order.
    // Use the same costs as engine.split, including a feasible suffix.
    std::vector<std::string> segments(const std::wstring& py)const{
        if(py.empty()||py.size()>80)return {};
        std::string key;
        for(auto c:py){if(c<L'a'||c>L'z')return {};key+=char(c);}
        int cost[81]{},next[81]{};
        std::string rows[80];
        int n=int(key.size());
        for(int i=n-1;i>=0;--i){
            cost[i]=10000;
            for(int j=std::min(n,i+6);j>i;--j){
                auto part=key.substr(i,j-i);
                bool full=!find("!"+part).empty();
                if(!full&&part.size()>1&&part!="zh"&&part!="ch"&&part!="sh")continue;
                int score=cost[j]+(full?1:7);
                if(score<cost[i]){
                    cost[i]=score;next[i]=j;rows[i]=(full?"!":"?")+part;
                }
            }
        }
        std::vector<std::string> result;
        for(int i=0;i<n;i=next[i])result.push_back(rows[i]);
        return result;
    }
    Choices singles(const std::string& key,size_t offset)const{
        auto record=find(key);
        Choices out;
        for(size_t i=0;!record.empty()&&out.size()<pyPageSize;i++){
            if(i>=offset)out.push_back(first(record));
            auto pos=record.find('\t');
            if(pos==record.npos)break;
            record.remove_prefix(pos+1);
        }
        return out;
    }
    Choices lookup(const std::wstring& py)const{
        Choices list;
        if(py.empty())return list;
        std::string code;
        for(auto c:py){
            if(c<L'a'||c>L'z')return {};
            code.push_back(static_cast<char>(c));
        }
        auto record=find(code,true);
        if(record.empty()){
            // Keep common multi-word queries usable without a model.
            std::wstring phrase;
            std::string_view tail(code);
            while(!tail.empty()){
                size_t n=std::min<size_t>(tail.size(),24);
                while(n&&find(tail.substr(0,n)).empty())--n;
                if(!n)return {};
                phrase+=first(find(tail.substr(0,n)));
                tail.remove_prefix(n);
            }
            if(!phrase.empty())list.push_back(std::move(phrase));
        }
        while(!record.empty()&&list.size()<48){
            auto w=first(record);
            if(!w.empty())list.push_back(std::move(w));
            auto pos=record.find('\t');
            if(pos==record.npos)break;
            record.remove_prefix(pos+1);
        }
        return list;
    }
};

// Desktop console hosts can reach the same authenticated local worker
inline bool currentTerminal(DWORD flags){return (flags&TF_TMF_CONSOLE)!=0;}
inline bool restrictedHost(DWORD flags,bool terminal){
    DWORD app=0,size=0;
    if(!GetTokenInformation(GetCurrentProcessToken(),TokenIsAppContainer,&app,sizeof(app),&size)||app)return true;
    return !terminal&&(flags&(TF_TMF_COMLESS|TF_TMF_IMMERSIVEMODE));
}
}
