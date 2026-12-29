// VML_PY v2 DirectML backend. One device per isolated, serial inference worker.
#define NOMINMAX
#define DML_TARGET_VERSION_USE_LATEST
#include <windows.h>
#include <d3d12.h>
#include <dxgi1_4.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <DirectMLX.h>

namespace {
using Microsoft::WRL::ComPtr;
using Resource=ComPtr<ID3D12Resource>;
using Expr=dml::Expression;
using Dims=dml::TensorDimensions;
constexpr auto F32=DML_TENSOR_DATA_TYPE_FLOAT32, F16=DML_TENSOR_DATA_TYPE_FLOAT16;
constexpr auto UAV=D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
constexpr UINT Vocab=12288, K=8, Rows=4*K;
enum Mode {Full, Prefix, Branch};

void check(HRESULT hr) { if(FAILED(hr))throw hr; }
void require(bool ok) { if(!ok)throw E_INVALIDARG; }

struct Device {
    ComPtr<ID3D12Device> gpu;
    ComPtr<IDMLDevice> ml;
    ComPtr<IDMLCommandRecorder> recorder;
    ComPtr<ID3D12CommandQueue> queue;
    ComPtr<ID3D12CommandAllocator> allocator;
    ComPtr<ID3D12GraphicsCommandList> list;
    ComPtr<ID3D12Fence> fence;
    UINT64 serial=0;
    explicit Device(UINT64 luid) {
        ComPtr<IDXGIFactory4> factory;
        check(CreateDXGIFactory1(IID_PPV_ARGS(&factory)));
        ComPtr<IDXGIAdapter1> adapter;
        LUID id{};
        memcpy(&id,&luid,sizeof(id));
        check(factory->EnumAdapterByLuid(id,IID_PPV_ARGS(&adapter)));
        DXGI_ADAPTER_DESC1 desc{};
        check(adapter->GetDesc1(&desc));
        require(!(desc.Flags&DXGI_ADAPTER_FLAG_SOFTWARE));
#ifndef ZIZAI_DML_TEST
        if(desc.VendorId!=0x1002)throw E_ACCESSDENIED;
#endif
        check(D3D12CreateDevice(adapter.Get(),D3D_FEATURE_LEVEL_11_0,IID_PPV_ARGS(&gpu)));
        check(DMLCreateDevice(gpu.Get(),DML_CREATE_DEVICE_FLAG_NONE,IID_PPV_ARGS(&ml)));
        check(ml->CreateCommandRecorder(IID_PPV_ARGS(&recorder)));
        D3D12_COMMAND_QUEUE_DESC q{D3D12_COMMAND_LIST_TYPE_COMPUTE};
        check(gpu->CreateCommandQueue(&q,IID_PPV_ARGS(&queue)));
        check(gpu->CreateCommandAllocator(q.Type,IID_PPV_ARGS(&allocator)));
        check(gpu->CreateCommandList(0,q.Type,allocator.Get(),nullptr,IID_PPV_ARGS(&list)));
        check(list->Close());
        check(gpu->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&fence)));
    }
    Resource buffer(UINT64 n,D3D12_HEAP_TYPE type=D3D12_HEAP_TYPE_DEFAULT) {
        Resource result;
        if(!n)return result;
        D3D12_HEAP_PROPERTIES heap{type};
        D3D12_RESOURCE_DESC d{};
        d.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;
        d.Width=n; d.Height=d.DepthOrArraySize=d.MipLevels=d.SampleDesc.Count=1;
        d.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        if(type==D3D12_HEAP_TYPE_DEFAULT)d.Flags=D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
        auto state=type==D3D12_HEAP_TYPE_UPLOAD?D3D12_RESOURCE_STATE_GENERIC_READ:
                   type==D3D12_HEAP_TYPE_READBACK?D3D12_RESOURCE_STATE_COPY_DEST:UAV;
        check(gpu->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&d,state,nullptr,IID_PPV_ARGS(&result)));
        return result;
    }
    void begin(){
        check(allocator->Reset());
        check(list->Reset(allocator.Get(),nullptr));
    }
    void barrier(){
        D3D12_RESOURCE_BARRIER b{D3D12_RESOURCE_BARRIER_TYPE_UAV};
        list->ResourceBarrier(1,&b);
    }
    void transition(Resource& r,D3D12_RESOURCE_STATES from,D3D12_RESOURCE_STATES to){
        D3D12_RESOURCE_BARRIER b{};
        b.Transition={r.Get(),0,from,to};
        list->ResourceBarrier(1,&b);
    }
    void upload(Resource& dest,Resource& src,UINT64 n){
        transition(dest,UAV,D3D12_RESOURCE_STATE_COPY_DEST);
        list->CopyBufferRegion(dest.Get(),0,src.Get(),0,n);
        transition(dest,D3D12_RESOURCE_STATE_COPY_DEST,UAV);
    }
    void finish(){
        check(list->Close());
        ID3D12CommandList* work[]={list.Get()};
        queue->ExecuteCommandLists(1,work);
        check(queue->Signal(fence.Get(),++serial));
        check(fence->SetEventOnCompletion(serial,nullptr));
        check(gpu->GetDeviceRemovedReason());
    }
};

struct Model;
struct Plan {
    Mode mode;
    UINT window, rows, t, span, tokens;
    ComPtr<IDMLCompiledOperator> op;
    ComPtr<ID3D12DescriptorHeap> heap;
    ComPtr<IDMLBindingTable> table;
    Resource temp,persistent;
    std::vector<DML_BUFFER_BINDING> inputs,outputs;
    UINT offsets,positions,mask,bytes;
    Plan(Model& m,Mode kind,UINT w);
    void bind(Device& d);
    void run(Model& m,const int* ids,const int* pos,float* scores,UINT past);
};

struct Model:Device {
    Resource weights,cache,params,uploadHeap,result,readback;
    UINT offset[210]{},sizes[210]{};
    UINT Hidden,Heads,KV,FF,Layers,Stride,MaxTokens,KVBytes,Last;
    bool half;
    UINT validPrefix=0;
    std::map<std::pair<UINT,Mode>,std::unique_ptr<Plan>> plans;
    Model(UINT64 luid,const void* const* tensors,const int* counts,bool fp16,UINT hidden,UINT count)
        :Device(luid),half(fp16){
        require(hidden==384||hidden==1024||hidden==1792);
        bool rope=hidden==1792;
        Hidden=hidden;Heads=Hidden/64;KV=rope?448:Hidden;
        FF=rope?4608:hidden==1024?2560:960;
        Layers=rope?23:hidden==1024?15:9;
        Stride=rope?9:7;MaxTokens=rope?512:128;
        KVBytes=MaxTokens*KV*4;Last=2+Layers*Stride;
        require(count==Last+1);
        UINT total=0;
        UINT layer[]={Hidden,(Hidden+2*KV)*Hidden,Hidden*Hidden,Hidden,
                      FF*Hidden,FF*Hidden,Hidden*FF,64,64};
        for(UINT i=0;i<count;i++){
            UINT expected=i==0?Vocab*Hidden:i==1?MaxTokens*(rope?64:Hidden):layer[(i-2)%Stride];
            require(tensors[i]&&counts[i]==expected);
            offset[i]=total;
            sizes[i]=expected*(half?2:4);
            total+=sizes[i];
        }
        weights=buffer(total);
        auto staging=buffer(total,D3D12_HEAP_TYPE_UPLOAD);
        BYTE* ptr=nullptr;
        check(staging->Map(0,nullptr,reinterpret_cast<void**>(&ptr)));
        for(UINT i=0;i<count;i++)memcpy(ptr+offset[i],tensors[i],sizes[i]);
        staging->Unmap(0,nullptr);
        begin();upload(weights,staging,total);finish();
        cache=buffer(2*Layers*KVBytes);
        UINT paramBytes=MaxTokens*MaxTokens*4+MaxTokens*32+Rows*4;
        params=buffer(paramBytes);
        uploadHeap=buffer(paramBytes,D3D12_HEAP_TYPE_UPLOAD);
        result=buffer(Rows*Vocab*4);
        readback=buffer(Rows*Vocab*4,D3D12_HEAP_TYPE_READBACK);
    }
    void forward(UINT w,Mode mode,const int* ids,const int* pos,float* scores,UINT past){
        require(w<=MaxTokens&&(w==32||w==64||w==128||w==256||w==512)&&ids&&
            (mode==Prefix||mode==Full||mode==Branch));
        require(mode==Branch?(validPrefix==w&&past>0&&past<w):!past);
        if(mode==Prefix)validPrefix=0;
        else require(pos&&scores);
        auto& plan=plans[{w,mode}];
        if(!plan)plan=std::make_unique<Plan>(*this,mode,w);
        plan->run(*this,ids,pos,scores,past);
        if(mode==Prefix)validPrefix=w;
    }
};

Expr reshape(Expr x,Dims sizes){return dml::Reinterpret(x,sizes,dml::NullOpt);}
Expr view(Expr x,Dims sizes,Dims strides){return dml::Reinterpret(x,sizes,strides);}

Plan::Plan(Model& m,Mode kind,UINT w):mode(kind),window(w),rows(kind==Prefix?1:4),
        t(kind==Branch?K:w),span(kind==Branch?w+K:w),tokens(rows*t){
    const UINT Hidden=m.Hidden,H=m.Heads,KV=m.KV,G=KV/64,KVBytes=m.KVBytes;
    dml::Graph graph(m.ml.Get());
    std::vector<Expr> exports;
    auto input=[&](Resource& r,UINT start,UINT n,DML_TENSOR_DATA_TYPE type,Dims shape){
        UINT i=UINT(inputs.size());
        inputs.push_back({r.Get(),start,n});
        return dml::InputTensor(graph,i,{type,shape});
    };
    auto weight=[&](UINT i,UINT width){
        auto type=m.half?F16:F32;
        return input(m.weights,m.offset[i],m.sizes[i],type,{1,1,m.sizes[i]/(m.half?2:4)/width,width});
    };
    auto promote=[&](Expr x){return m.half?dml::Cast(x,F32):x;};
    auto project=[&](Expr x,Expr matrix){
        if(m.half)x=dml::Cast(x,F16);
        return promote(dml::Gemm(x,matrix,dml::NullOpt,DML_MATRIX_TRANSFORM_NONE,DML_MATRIX_TRANSFORM_TRANSPOSE));
    };
    auto norm=[&](Expr x,UINT i,UINT n,UINT dim){
        auto avg=dml::Reduce(x*x,DML_REDUCE_FUNCTION_AVERAGE,std::array<UINT,1>{3});
        auto rms=dml::Sqrt(avg,DML_SCALE_BIAS{1.f,1e-5f});
        auto scale=promote(weight(i,dim));
        return (x/view(rms,{1,1,n,dim},{0,0,1,0}))*view(scale,{1,1,n,dim},{0,0,0,1});
    };
    auto heads=[&](Expr x,UINT n){
        return dml::Identity(view(x,{rows,n,t,64},{t*n*64,64,n*64,1}));
    };
    auto joinCache=[&](Expr x,UINT i){
        auto prev=input(m.cache,i*KVBytes,w*KV*4,F32,{1,G,w,64});
        auto shared=view(prev,{rows,G,w,64},{0,w*64,64,1});
        return dml::Join(std::array<Expr,2>{shared,x},2);
    };
    auto expand=[&](Expr x){
        if(G==H)return x;
        // Repeat each KV head over its group without expanding the stored cache.
        auto repeated=view(x,{rows*G,H/G,span,64},{span*64,0,64,1});
        return reshape(dml::Identity(repeated),{rows,H,span,64});
    };
    offsets=tokens*4;
    positions=offsets+tokens*4;
    mask=positions+Rows*4;
    bytes=mask+t*span*4;
    auto indices=[&](UINT offset,UINT n){
        return input(m.params,offset,n*4,DML_TENSOR_DATA_TYPE_UINT32,{1,1,1,n});
    };
    auto tok=weight(0,Hidden);
    auto x=promote(dml::Gather(tok,indices(0,tokens),2,1));
    auto pe=promote(dml::Gather(weight(1,G==H?Hidden:64),indices(offsets,tokens),2,1));
    if(G==H)x=x+pe;
    auto rotate=[&](Expr x,UINT index,UINT n){
        auto scaled=norm(reshape(x,{1,1,tokens*n,64}),index,tokens*n,64);
        auto pair=dml::Split(reshape(scaled,{tokens,1,n,64}),3,std::array<UINT,2>{32,32});
        auto cs=dml::Split(pe,3,std::array<UINT,2>{32,32});
        auto c=view(cs[0],{tokens,1,n,32},{32,0,0,1});
        auto s=view(cs[1],{tokens,1,n,32},{32,0,0,1});
        auto rot=dml::Join(std::array<Expr,2>{pair[0]*c-pair[1]*s,pair[0]*s+pair[1]*c},3);
        return reshape(rot,{1,1,tokens,n*64});
    };
    auto bias=input(m.params,mask,t*span*4,F32,{1,1,t,span});
    auto causal=view(bias,{rows,H,t,span},{0,0,span,1});
    for(UINT i=2;i<m.Last;i+=m.Stride){
        auto qkv=project(norm(x,i,tokens,Hidden),weight(i+1,Hidden));
        auto parts=dml::Split(qkv,3,std::array<UINT,3>{Hidden,KV,KV});
        auto k=heads(H==G?parts[1]:rotate(parts[1],i+8,G),G);
        auto v=heads(parts[2],G);
        UINT slot=(i-2)/m.Stride*2;
        if(mode==Prefix){
            exports.push_back(dml::Identity(k));exports.push_back(dml::Identity(v));
            for(UINT j:{slot,slot+1})outputs.push_back({m.cache.Get(),j*KVBytes,w*KV*4});
            if(i+m.Stride==m.Last)break;
        }else if(mode==Branch){
            k=joinCache(k,slot);v=joinCache(v,slot+1);
        }
        auto q=heads(H==G?parts[0]:rotate(parts[0],i+7,H),H);
        auto dot=dml::Gemm(q,expand(k),dml::NullOpt,DML_MATRIX_TRANSFORM_NONE,DML_MATRIX_TRANSFORM_TRANSPOSE,.125f);
        auto prob=dml::ActivationSoftmax(reshape(dot+causal,{1,1,tokens*H,span}));
        auto att=dml::Gemm(reshape(prob,{rows,H,t,span}),expand(v));
        auto flat=dml::Identity(view(att,{rows,t,H,64},{t*Hidden,64,t*64,1}));
        x=x+project(reshape(flat,{1,1,tokens,Hidden}),weight(i+2,Hidden));
        auto h=norm(x,i+3,tokens,Hidden);
        auto gate=project(h,weight(i+4,Hidden));
        auto up=project(h,weight(i+5,Hidden));
        x=x+project((gate*dml::ActivationSigmoid(gate))*up,weight(i+6,m.FF));
    }
    if(mode!=Prefix){
        auto last=dml::Gather(x,indices(positions,Rows),2,1);
        exports.push_back(dml::ActivationLogSoftmax(project(norm(last,m.Last,Rows,Hidden),tok)));
        outputs.push_back({m.result.Get(),0,Rows*Vocab*4});
    }
    op=graph.Compile(DML_EXECUTION_FLAG_NONE,exports);
    bind(m);
}

void Plan::bind(Device& d){
    ComPtr<IDMLOperatorInitializer> init;
    IDMLCompiledOperator* ops[]={op.Get()};
    check(d.ml->CreateOperatorInitializer(1,ops,IID_PPV_ARGS(&init)));
    auto a=init->GetBindingProperties(),b=op->GetBindingProperties();
    D3D12_DESCRIPTOR_HEAP_DESC desc{D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV,
        std::max(a.RequiredDescriptorCount,b.RequiredDescriptorCount),D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE};
    check(d.gpu->CreateDescriptorHeap(&desc,IID_PPV_ARGS(&heap)));
    DML_BINDING_TABLE_DESC info{init.Get(),heap->GetCPUDescriptorHandleForHeapStart(),
        heap->GetGPUDescriptorHandleForHeapStart(),desc.NumDescriptors};
    check(d.ml->CreateBindingTable(&info,IID_PPV_ARGS(&table)));
    temp=d.buffer(std::max(a.TemporaryResourceSize,b.TemporaryResourceSize));
    persistent=d.buffer(b.PersistentResourceSize);
    DML_BUFFER_BINDING tmp{temp.Get(),0,std::max(a.TemporaryResourceSize,b.TemporaryResourceSize)};
    DML_BUFFER_BINDING perm{persistent.Get(),0,b.PersistentResourceSize};
    DML_BINDING_DESC scratch{DML_BINDING_TYPE_BUFFER,&tmp},keep{DML_BINDING_TYPE_BUFFER,&perm};
    if(a.TemporaryResourceSize)table->BindTemporaryResource(&scratch);
    if(persistent)table->BindOutputs(1,&keep);
    d.begin();
    d.list->SetDescriptorHeaps(1,heap.GetAddressOf());
    d.recorder->RecordDispatch(d.list.Get(),init.Get(),table.Get());
    d.barrier();d.finish();
    info.Dispatchable=op.Get();
    check(table->Reset(&info));
    if(b.TemporaryResourceSize)table->BindTemporaryResource(&scratch);
    if(persistent)table->BindPersistentResource(&keep);
    std::vector<DML_BINDING_DESC> ins,outs;
    for(auto& x:inputs)ins.push_back({DML_BINDING_TYPE_BUFFER,&x});
    for(auto& x:outputs)outs.push_back({DML_BINDING_TYPE_BUFFER,&x});
    table->BindInputs(UINT(ins.size()),ins.data());
    table->BindOutputs(UINT(outs.size()),outs.data());
}

void Plan::run(Model& m,const int* ids,const int* pos,float* scores,UINT past){
    for(UINT i=0;i<tokens;i++)require(UINT(ids[i])<Vocab);
    if(mode!=Prefix)for(UINT i=0;i<Rows;i++)require(UINT(pos[i])<tokens);
    BYTE* ptr=nullptr;
    D3D12_RANGE empty{};
    check(m.uploadHeap->Map(0,&empty,reinterpret_cast<void**>(&ptr)));
    memcpy(ptr,ids,tokens*4);
    auto pe=reinterpret_cast<UINT*>(ptr+offsets);
    for(UINT i=0;i<tokens;i++)pe[i]=std::min(window-1,past+i%t);
    if(mode!=Prefix)memcpy(ptr+positions,pos,Rows*4);
    auto bias=reinterpret_cast<float*>(ptr+mask);
    for(UINT i=0;i<t;i++)for(UINT j=0;j<span;j++){
        bool allow=mode==Branch?(j<past||(j>=window&&j<=window+i)):j<=i;
        bias[i*span+j]=allow?0.f:-10000.f;
    }
    m.uploadHeap->Unmap(0,nullptr);
    m.begin();
    m.upload(m.params,m.uploadHeap,bytes);
    m.list->SetDescriptorHeaps(1,heap.GetAddressOf());
    m.recorder->RecordDispatch(m.list.Get(),op.Get(),table.Get());
    m.barrier();
    if(mode!=Prefix){
        m.transition(m.result,UAV,D3D12_RESOURCE_STATE_COPY_SOURCE);
        m.list->CopyResource(m.readback.Get(),m.result.Get());
        m.transition(m.result,D3D12_RESOURCE_STATE_COPY_SOURCE,UAV);
    }
    m.finish();
    if(mode!=Prefix){
        check(m.readback->Map(0,nullptr,reinterpret_cast<void**>(&ptr)));
        memcpy(scores,ptr,Rows*Vocab*4);
        m.readback->Unmap(0,&empty);
    }
}

thread_local char failure[512]{};
template<class Fn> int protect(Fn fn) noexcept try{
    failure[0]=0;
    fn();return 0;
}catch(HRESULT hr){
    sprintf_s(failure,"DirectML HRESULT 0x%08lx",hr);return -1;
}catch(const std::exception& ex){
    strncpy_s(failure,ex.what(),_TRUNCATE);return -1;
}catch(...){
    strcpy_s(failure,"DirectML unknown error");return -1;
}
} // namespace

#define API extern "C" __declspec(dllexport)
API const char* dmlError(){return failure;}
API int dmlCreateVime(UINT64 luid,const void* const* weights,const int* counts,int fp16,UINT hidden,UINT count,void** handle){
    return protect([&]{
        require(handle&&weights&&counts);
        *handle=nullptr;
        *handle=new Model(luid,weights,counts,fp16!=0,hidden,count);
    });
}
API int dmlForward(void* handle,int window,int mode,const int* ids,const int* pos,float* scores,int past){
    return protect([&]{
        require(handle&&mode>=0&&mode<=2);
        static_cast<Model*>(handle)->forward(window,Mode(mode),ids,pos,scores,past);
    });
}
API void dmlDestroy(void* handle){delete static_cast<Model*>(handle);}
