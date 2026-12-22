// KrinikOblivionDevTools 1.0.0. Opt-in D3D12 command metadata, Oblivion Remastered x64.
#define WIN32_LEAN_AND_MEAN
#define CINTERFACE
#include "views.hpp"
#include <new>
#include <cwchar>

namespace kt {
static decltype(&D3D12CreateDevice) createDevice=nullptr;
static LONG started=0;

// Resolve public D3D12 methods on the selected adapter. No hard-coded game or runtime addresses.
static bool attach(ID3D12Device4* device) {
    views=new(std::nothrow) Slot[slotCount];
    if (!views) return false;
    viewStep=device->lpVtbl->GetDescriptorHandleIncrementSize(device,D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    rtvStep=device->lpVtbl->GetDescriptorHandleIncrementSize(device,D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
    dsvStep=device->lpVtbl->GetDescriptorHandleIncrementSize(device,D3D12_DESCRIPTOR_HEAP_TYPE_DSV);
    if (!viewStep || !rtvStep || !dsvStep) return false;
    List* list=nullptr;
    Queue* queue=nullptr;
    D3D12_COMMAND_QUEUE_DESC desc{};
    if (FAILED(device->lpVtbl->CreateCommandList1(device,0,D3D12_COMMAND_LIST_TYPE_DIRECT,
        D3D12_COMMAND_LIST_FLAG_NONE,IID_ID3D12GraphicsCommandList,reinterpret_cast<void**>(&list)))) return false;
    if (FAILED(device->lpVtbl->CreateCommandQueue(device,&desc,IID_ID3D12CommandQueue,reinterpret_cast<void**>(&queue)))) {
        list->lpVtbl->Release(list);
        return false;
    }
    bool ok=true;
#define OBSERVE(api,method) do { \
        auto addr=reinterpret_cast<void*>(api->lpVtbl->method); \
        ok=ok && MH_CreateHook(addr,reinterpret_cast<void*>(&on##method), \
            reinterpret_cast<void**>(&original##method))==MH_OK && MH_QueueEnableHook(addr)==MH_OK; \
    } while(false)
    OBSERVE(list,Reset);
    OBSERVE(list,Close);
    OBSERVE(list,SetPipelineState);
    OBSERVE(list,OMSetRenderTargets);
    OBSERVE(list,OMSetStencilRef);
    OBSERVE(list,IASetIndexBuffer);
    OBSERVE(list,DrawInstanced);
    OBSERVE(list,DrawIndexedInstanced);
    OBSERVE(list,Dispatch);
    OBSERVE(list,ExecuteIndirect);
    OBSERVE(list,ResourceBarrier);
    OBSERVE(list,CopyResource);
    OBSERVE(list,CopyTextureRegion);
    OBSERVE(list,SetComputeRootDescriptorTable);
    OBSERVE(list,SetGraphicsRootDescriptorTable);
    OBSERVE(list,SetGraphicsRootSignature);
    OBSERVE(list,SetComputeRootSignature);
    OBSERVE(queue,ExecuteCommandLists);
    OBSERVE(device,CreateRenderTargetView);
    OBSERVE(device,CreateDepthStencilView);
    OBSERVE(device,CreateShaderResourceView);
    OBSERVE(device,CreateUnorderedAccessView);
    OBSERVE(device,CreateConstantBufferView);
    OBSERVE(device,CreateRootSignature);
    OBSERVE(device,CreateDescriptorHeap);
    OBSERVE(device,CopyDescriptors);
    OBSERVE(device,CopyDescriptorsSimple);
    OBSERVE(device,CreatePipelineState);
    OBSERVE(device,CreateGraphicsPipelineState);
    OBSERVE(device,CreateComputePipelineState);
#undef OBSERVE
    list->lpVtbl->Release(list);
    queue->lpVtbl->Release(queue);
    return ok && MH_ApplyQueued()==MH_OK;
}
static HRESULT WINAPI observeDevice(IUnknown* adapter,D3D_FEATURE_LEVEL level,REFIID id,void** out) {
    auto hr=createDevice(adapter,level,id,out);
    if (SUCCEEDED(hr) && out && *out && !InterlockedCompareExchange(&started,1,0)) {
        auto obj=static_cast<IUnknown*>(*out);
        ID3D12Device4* dev=nullptr;
        bool ok=false;
        if (SUCCEEDED(obj->lpVtbl->QueryInterface(obj,IID_ID3D12Device4,reinterpret_cast<void**>(&dev)))) {
            ok=attach(dev);
            dev->lpVtbl->Release(dev);
        }
        InterlockedExchange(&shared->header.status,ok ? 2 : -2);
    }
    return hr;
}
static bool start() {
    if (!create()) return false;
    auto module=LoadLibraryExW(L"d3d12.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
    auto entry=module ? reinterpret_cast<void*>(GetProcAddress(module,"D3D12CreateDevice")) : nullptr;
    if (!entry || MH_Initialize()!=MH_OK ||
        MH_CreateHook(entry,reinterpret_cast<void*>(&observeDevice),reinterpret_cast<void**>(&createDevice))!=MH_OK ||
        MH_EnableHook(entry)!=MH_OK) {
        shared->header.status=-1;
        return false;
    }
    InterlockedCompareExchange(&shared->header.status,1,0);
    return true;
}
}

#ifdef DEVTOOLS_FIXTURE
extern "C" __declspec(dllexport) bool startFixture() { return kt::start(); }
#else
namespace {
using U=kt::U;
struct VersionData {
    U format,version;
    char name[256],author[256];
    U addresses,structures,games[16],minimum,nonBreaking,breaking;
    unsigned char reserved[512];
};
struct Runtime { U extender,game,editor,isEditor; };
static_assert(sizeof(VersionData)==0x45c);
constexpr U retail=0x12000690,obse022=0x12000660;
bool requested() {
    wchar_t exe[32768];
    DWORD n=GetModuleFileNameW(nullptr,exe,_countof(exe));
    if (!n || n>=_countof(exe)) return false;
    auto name=wcsrchr(exe,L'\\');
    if (!name || _wcsicmp(name+1,L"OblivionRemastered-Win64-Shipping.exe")) return false;
    if (wcscpy_s(name+1,_countof(exe)-(name+1-exe),L"OBSE\\Plugins\\KrinikOblivionDevTools.once")) return false;
    HANDLE f=CreateFileW(exe,GENERIC_READ,0,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
    if (f==INVALID_HANDLE_VALUE) return false;
    char buf[32]{}; DWORD read{};
    FILETIME then{},now{};
    GetSystemTimeAsFileTime(&now);
    bool valid=GetFileTime(f,nullptr,nullptr,&then) && ReadFile(f,buf,sizeof(buf),&read,nullptr)
        && read==sizeof("KOMP_CAPTURE_V1")-1 && !memcmp(buf,"KOMP_CAPTURE_V1",read);
    CloseHandle(f);
    ULARGE_INTEGER a{},b{};
    a.LowPart=now.dwLowDateTime; a.HighPart=now.dwHighDateTime;
    b.LowPart=then.dwLowDateTime; b.HighPart=then.dwHighDateTime;
    return valid && a.QuadPart>=b.QuadPart && a.QuadPart-b.QuadPart<=3000000000ULL && DeleteFileW(exe);
}
}

extern "C" __declspec(dllexport) const VersionData OBSEPlugin_Version{
    1,1,"KrinikOblivionDevTools","Krinik",2,0,{retail,obse022},0,0,0,{}
};
extern "C" __declspec(dllexport) bool OBSEPlugin_Load(const Runtime* runtime) {
    if (!runtime || runtime->isEditor || (runtime->game!=retail && runtime->game!=obse022)) return false;
    if (!requested()) return true;
    auto image=reinterpret_cast<const unsigned char*>(GetModuleHandleW(nullptr));
    auto dos=reinterpret_cast<const IMAGE_DOS_HEADER*>(image);
    auto nt=reinterpret_cast<const IMAGE_NT_HEADERS64*>(image+dos->e_lfanew);
    if (nt->FileHeader.TimeDateStamp!=0xf19077a4 || nt->OptionalHeader.SizeOfImage!=0x9e1e000) return false;
    return kt::start();
}
#endif
