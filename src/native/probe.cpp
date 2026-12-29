#include <windows.h>
#include <d3d12.h>
#include <initguid.h>
#include <dxcore.h>
#include <dxgi1_4.h>
#include <directml.h>
#include <wrl/client.h>
#include <algorithm>
#include <cstdio>
#include "directml_runtime.h"
#include <set>
#include <string>
#include <vector>
using Microsoft::WRL::ComPtr;

// DXCore runtime attributes, also buildable with SDK 22621.
constexpr GUID npuAttribute={0xd46140c4,0xadd7,0x451b,{0x9e,0x56,0x06,0xfe,0x8c,0x3b,0x58,0xed}};
constexpr GUID genericMLAttribute={0xb71b0d41,0x1088,0x422f,{0xa2,0x7c,0x02,0x50,0xb7,0xd3,0xa9,0x88}};

// Only the Setup diagnostic mode emits paths. Keep the regular probe's
// tab-separated inventory and one-argument PASS protocol intact.
static bool diagnostic=false;
static const char* stage="DXCore";
static void check(HRESULT h) { if (FAILED(h)) throw h; }
template<class T> static T load(const wchar_t* dll, const char* name) {
    HMODULE module=nullptr;
    if(wcscmp(dll,L"DirectML.dll")==0){
        wchar_t exe[32768]{};
        if(!GetModuleFileNameW(nullptr,exe,32768))throw HRESULT_FROM_WIN32(GetLastError());
        const auto runtime=std::filesystem::path(exe).parent_path()/L"runtime/directml"/dll;
        if(useInboxDirectML(runtime))
            module=LoadLibraryExW(dll,nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
        else if(GetFileAttributesW(runtime.c_str())!=INVALID_FILE_ATTRIBUTES)
            module=LoadLibraryExW(runtime.c_str(),nullptr,LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR|LOAD_LIBRARY_SEARCH_SYSTEM32);
        else module=LoadLibraryW(dll);
    }else module=LoadLibraryExW(dll,nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
    auto p = module ? GetProcAddress(module, name) : nullptr;
    if (!p) throw HRESULT_FROM_WIN32(GetLastError());
    if(diagnostic && wcscmp(dll,L"DirectML.dll")==0){
        wchar_t path[32768]{};
        auto n=GetModuleFileNameW(module,path,32768);
        if(n && n<32768)fprintf(stderr,"DirectML.dll    %s\n",std::filesystem::path(path).u8string().c_str());
    }
    return reinterpret_cast<T>(p);
}
using Device = ComPtr<ID3D12Device>;
using Buffer = ComPtr<ID3D12Resource>;

static Buffer buffer(Device dev, UINT64 bytes, D3D12_HEAP_TYPE type, D3D12_RESOURCE_STATES state) {
    D3D12_HEAP_PROPERTIES heap{type};
    D3D12_RESOURCE_DESC desc{};
    desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    desc.Width = bytes;
    desc.Height = desc.DepthOrArraySize = desc.MipLevels = desc.SampleDesc.Count = 1;
    desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    if(type == D3D12_HEAP_TYPE_DEFAULT) desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
    Buffer b;
    check(dev->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&desc,state,nullptr,IID_PPV_ARGS(&b)));
    return b;
}

// One real DirectML dispatch on the selected physical adapter, including numerical readback.
static void test(IDXCoreAdapter* adapter, bool graphics) {
    Device dev;
    ComPtr<IDXGIAdapter1> dxgi;
    IUnknown* selected=adapter;
    if(diagnostic && graphics){
        // Match vime_dml.cpp: select the physical GPU via DXGI and LUID.
        stage="DXGI EnumAdapterByLuid";
        LUID id{};
        check(adapter->GetProperty(DXCoreAdapterProperty::InstanceLuid,&id));
        ComPtr<IDXGIFactory4> factory;
        auto make=load<decltype(&CreateDXGIFactory1)>(L"dxgi.dll","CreateDXGIFactory1");
        check(make(IID_PPV_ARGS(&factory)));
        check(factory->EnumAdapterByLuid(id,IID_PPV_ARGS(&dxgi)));
        selected=dxgi.Get();
    }
    stage="D3D12CreateDevice";
    check(D3D12CreateDevice(selected, graphics ? D3D_FEATURE_LEVEL_11_0 : D3D_FEATURE_LEVEL_1_0_CORE, IID_PPV_ARGS(&dev)));
    ComPtr<IDMLDevice> ml;
    stage="LoadLibrary DirectML.dll";
    auto create = load<decltype(&DMLCreateDevice)>(L"DirectML.dll","DMLCreateDevice");
    stage="DMLCreateDevice";
    check(create(dev.Get(),DML_CREATE_DEVICE_FLAG_NONE,IID_PPV_ARGS(&ml)));
    stage="DirectML ReLU compile";
    const float input[] = {-4,2,-1,8};
    constexpr UINT bytes = sizeof(input);
    UINT shape[] = {1,1,1,4};
    DML_BUFFER_TENSOR_DESC t{DML_TENSOR_DATA_TYPE_FLOAT32,DML_TENSOR_FLAG_NONE,4,shape,nullptr,bytes,0};
    DML_TENSOR_DESC td{DML_TENSOR_TYPE_BUFFER,&t};
    DML_ACTIVATION_RELU_OPERATOR_DESC relu{&td,&td};
    DML_OPERATOR_DESC opDesc{DML_OPERATOR_ACTIVATION_RELU,&relu};
    ComPtr<IDMLOperator> op;
    ComPtr<IDMLCompiledOperator> compiled;
    ComPtr<IDMLOperatorInitializer> init;
    check(ml->CreateOperator(&opDesc,IID_PPV_ARGS(&op)));
    check(ml->CompileOperator(op.Get(),DML_EXECUTION_FLAG_NONE,IID_PPV_ARGS(&compiled)));
    IDMLCompiledOperator* ops[] = {compiled.Get()};
    check(ml->CreateOperatorInitializer(1,ops,IID_PPV_ARGS(&init)));
    stage="DirectML bindings";
    auto ip=init->GetBindingProperties(), cp=compiled->GetBindingProperties();
    D3D12_DESCRIPTOR_HEAP_DESC hd{D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV,
        ip.RequiredDescriptorCount+cp.RequiredDescriptorCount+2,D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE};
    ComPtr<ID3D12DescriptorHeap> heap;
    check(dev->CreateDescriptorHeap(&hd,IID_PPV_ARGS(&heap)));
    ComPtr<ID3D12CommandQueue> queue;
    D3D12_COMMAND_QUEUE_DESC qd{D3D12_COMMAND_LIST_TYPE_COMPUTE};
    check(dev->CreateCommandQueue(&qd,IID_PPV_ARGS(&queue)));
    ComPtr<ID3D12CommandAllocator> alloc;
    ComPtr<ID3D12GraphicsCommandList> list;
    check(dev->CreateCommandAllocator(qd.Type,IID_PPV_ARGS(&alloc)));
    check(dev->CreateCommandList(0,qd.Type,alloc.Get(),nullptr,IID_PPV_ARGS(&list)));
    ComPtr<IDMLCommandRecorder> rec;
    check(ml->CreateCommandRecorder(IID_PPV_ARGS(&rec)));
    ID3D12DescriptorHeap* heaps[]={heap.Get()};
    list->SetDescriptorHeaps(1,heaps);
    auto upload=buffer(dev,bytes,D3D12_HEAP_TYPE_UPLOAD,D3D12_RESOURCE_STATE_GENERIC_READ);
    auto readback=buffer(dev,bytes,D3D12_HEAP_TYPE_READBACK,D3D12_RESOURCE_STATE_COPY_DEST);
    void* mapped=nullptr;
    check(upload->Map(0,nullptr,&mapped));
    memcpy(mapped,input,bytes);
    upload->Unmap(0,nullptr);
    std::vector<Buffer> buffers;
    std::vector<DML_BUFFER_BINDING> bindings;
    bindings.reserve(5);
    auto bind=[&](UINT64 n,D3D12_RESOURCE_STATES state=D3D12_RESOURCE_STATE_UNORDERED_ACCESS) {
        if(!n) return DML_BINDING_DESC{};
        buffers.push_back(buffer(dev,n,D3D12_HEAP_TYPE_DEFAULT,state));
        bindings.push_back({buffers.back().Get(),0,n});
        return DML_BINDING_DESC{DML_BINDING_TYPE_BUFFER,&bindings.back()};
    };
    auto in=bind(bytes,D3D12_RESOURCE_STATE_COPY_DEST), out=bind(bytes);
    auto tempInit=bind(ip.TemporaryResourceSize), tempOp=bind(cp.TemporaryResourceSize), persist=bind(cp.PersistentResourceSize);
    list->CopyBufferRegion(buffers[0].Get(),0,upload.Get(),0,bytes);
    auto transition=[&](int i,D3D12_RESOURCE_STATES from,D3D12_RESOURCE_STATES to){
        D3D12_RESOURCE_BARRIER b{};
        b.Transition={buffers[i].Get(),0,from,to};
        list->ResourceBarrier(1,&b);
    };
    transition(0,D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    auto table=[&](IDMLDispatchable* obj,UINT offset,UINT count){
        auto cpu=heap->GetCPUDescriptorHandleForHeapStart();
        auto gpu=heap->GetGPUDescriptorHandleForHeapStart();
        auto step=dev->GetDescriptorHandleIncrementSize(hd.Type);
        cpu.ptr+=offset*step; gpu.ptr+=offset*step;
        DML_BINDING_TABLE_DESC d{obj,cpu,gpu,count};
        ComPtr<IDMLBindingTable> bt;
        check(ml->CreateBindingTable(&d,IID_PPV_ARGS(&bt)));
        return bt;
    };
    auto first=table(init.Get(),0,ip.RequiredDescriptorCount);
    if(ip.TemporaryResourceSize) first->BindTemporaryResource(&tempInit);
    if(cp.PersistentResourceSize) first->BindOutputs(1,&persist);
    rec->RecordDispatch(list.Get(),init.Get(),first.Get());
    D3D12_RESOURCE_BARRIER barrier{D3D12_RESOURCE_BARRIER_TYPE_UAV};
    list->ResourceBarrier(1,&barrier);
    auto second=table(compiled.Get(),ip.RequiredDescriptorCount+1,cp.RequiredDescriptorCount);
    if(cp.TemporaryResourceSize) second->BindTemporaryResource(&tempOp);
    if(cp.PersistentResourceSize) second->BindPersistentResource(&persist);
    second->BindInputs(1,&in);
    second->BindOutputs(1,&out);
    rec->RecordDispatch(list.Get(),compiled.Get(),second.Get());
    transition(1,D3D12_RESOURCE_STATE_UNORDERED_ACCESS,D3D12_RESOURCE_STATE_COPY_SOURCE);
    list->CopyBufferRegion(readback.Get(),0,buffers[1].Get(),0,bytes);
    stage="DirectML dispatch";
    check(list->Close());
    ComPtr<ID3D12Fence> fence;
    check(dev->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&fence)));
    ID3D12CommandList* work[]={list.Get()};
    queue->ExecuteCommandLists(1,work);
    check(queue->Signal(fence.Get(),1));
    check(fence->SetEventOnCompletion(1,nullptr));
    check(dev->GetDeviceRemovedReason());
    stage="DirectML readback";
    check(readback->Map(0,nullptr,&mapped));
    bool ok=true;
    for(int i=0;i<4;i++) ok &= static_cast<float*>(mapped)[i]==(std::max)(0.f,input[i]);
    readback->Unmap(0,nullptr);
    if(!ok) throw E_FAIL;
}

int main(int argc,char** argv) try {
    diagnostic=argc==3 && std::string(argv[2])=="--dml";
    if(argc>2 && !diagnostic)throw E_INVALIDARG;
    ComPtr<IDXCoreAdapterFactory> factory;
    auto create=load<HRESULT(WINAPI*)(REFIID,void**)>(L"dxcore.dll","DXCoreCreateAdapterFactory");
    check(create(IID_PPV_ARGS(&factory)));
    std::set<UINT64> seen;
    bool listed=false;
    for(auto filter:{DXCORE_ADAPTER_ATTRIBUTE_D3D12_GRAPHICS,npuAttribute,
                    genericMLAttribute,DXCORE_ADAPTER_ATTRIBUTE_D3D12_CORE_COMPUTE}) {
        ComPtr<IDXCoreAdapterList> list;
        if(FAILED(factory->CreateAdapterList(1,&filter,IID_PPV_ARGS(&list)))) continue;
        listed=true;
        for(UINT i=0;i<list->GetAdapterCount();++i) {
            ComPtr<IDXCoreAdapter> a;
            check(list->GetAdapter(i,IID_PPV_ARGS(&a)));
            using P=DXCoreAdapterProperty;
            bool hw=false,integrated=false;
            UINT64 luid=0;
            if(FAILED(a->GetProperty(P::IsHardware,&hw)) || !hw) continue;
            check(a->GetProperty(P::InstanceLuid,&luid));
            if(!seen.insert(luid).second) continue;
            bool gpu=a->IsAttributeSupported(DXCORE_ADAPTER_ATTRIBUTE_D3D12_GRAPHICS);
            bool npu=a->IsAttributeSupported(npuAttribute);
            if(!gpu&&!npu&&!a->IsAttributeSupported(genericMLAttribute)) continue;
            auto kind=npu?"NPU":!gpu?"ML":FAILED(a->GetProperty(P::IsIntegrated,&integrated))?"GPU":integrated?"iGPU":"dGPU";
            if(argc==2 || diagnostic) {
                if(std::to_string(luid)!=argv[1]) continue;
                test(a.Get(),gpu);
                puts("PASS");
                return 0;
            }
            size_t len=0;
            check(a->GetPropertySize(P::DriverDescription,&len));
            std::vector<char> name(len+1);
            check(a->GetProperty(P::DriverDescription,len,name.data()));
            DXCoreHardwareID id{};
            a->GetProperty(P::HardwareID,&id);
            UINT64 driver=0;
            a->GetProperty(P::DriverVersion,&driver);
            printf("%llu\t%s\t%04x:%04x:%08x\t%llu.%llu.%llu.%llu\t%s\n",luid,kind,id.vendorID,id.deviceID,id.subSysID,
                driver>>48,driver>>32&65535,driver>>16&65535,driver&65535,name.data());
        }
    }
    if(argc!=1 || !listed) throw E_FAIL;
    return 0;
} catch(HRESULT h) {
    if(diagnostic)fprintf(stderr,"%s    ",stage);
    fprintf(stderr,"HRESULT 0x%08lx\n",h);
    return 1;
}
