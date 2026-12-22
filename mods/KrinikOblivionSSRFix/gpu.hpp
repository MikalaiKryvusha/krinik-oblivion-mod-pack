#pragma once
// Short command lists of the module on the game's queue. One ring of lists, one fence, GPU time per kind of work.
#include <windows.h>
#include <d3d12.h>
#include <wrl/client.h>
#include <algorithm>
#include <atomic>

namespace ssr {
using Microsoft::WRL::ComPtr;
using CPU=D3D12_CPU_DESCRIPTOR_HANDLE;
using GPU=D3D12_GPU_DESCRIPTOR_HANDLE;
using State=D3D12_RESOURCE_STATES;
constexpr DXGI_FORMAT depthFormat=DXGI_FORMAT_D32_FLOAT_S8X24_UINT,depthRead=DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS;
constexpr UINT all=D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;

// The runtime's own entry points. The module calls them directly, so its work never passes the observers.
inline decltype(&D3D12CreateDevice) createDevice=nullptr;
inline void (STDMETHODCALLTYPE* rawShaderView)(ID3D12Device*,ID3D12Resource*,const D3D12_SHADER_RESOURCE_VIEW_DESC*,CPU)=nullptr;
inline void (STDMETHODCALLTYPE* rawTargetView)(ID3D12Device*,ID3D12Resource*,const D3D12_RENDER_TARGET_VIEW_DESC*,CPU)=nullptr;
inline void (STDMETHODCALLTYPE* rawDepthView)(ID3D12Device*,ID3D12Resource*,const D3D12_DEPTH_STENCIL_VIEW_DESC*,CPU)=nullptr;
inline void (STDMETHODCALLTYPE* rawExecute)(ID3D12CommandQueue*,UINT,ID3D12CommandList* const*)=nullptr;

// Every texture of the module. The log shows the sum the driver really takes.
inline std::atomic<UINT64> memory{0};
inline bool createTexture(ID3D12Device* device,const D3D12_RESOURCE_DESC& d,State state,const D3D12_CLEAR_VALUE* clear,ComPtr<ID3D12Resource>& out) {
    D3D12_HEAP_PROPERTIES heap{}; heap.Type=D3D12_HEAP_TYPE_DEFAULT;
    if (FAILED(device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&d,state,clear,IID_PPV_ARGS(&out)))) return false;
    memory+=device->GetResourceAllocationInfo(0,1,&d).SizeInBytes;
    return true;
}
struct Timing { std::atomic<UINT64> count{0},ticks{0},worst{0}; };

// Transitions of one step. Equal states need no barrier.
class Barriers {
    D3D12_RESOURCE_BARRIER items[20]{};
    UINT n=0;
public:
    void add(ID3D12Resource* r,UINT sub,State from,State to) {
        if (from==to || n==_countof(items)) return;
        items[n].Type=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        items[n++].Transition={r,sub,from,to};
    }
    void put(ID3D12GraphicsCommandList* list) { if (n) list->ResourceBarrier(n,items); n=0; }
};

class Lists {
public:
    static constexpr UINT slots=24,views=20;       // the trace depth needs two inputs and seventeen outputs
    struct Work { ID3D12GraphicsCommandList* list=nullptr; UINT slot=0; };
private:
    struct Slot {
        ComPtr<ID3D12CommandAllocator> allocator;
        ComPtr<ID3D12GraphicsCommandList> list;
        Timing* cost=nullptr;
        UINT64 fence=0;
    };
    ComPtr<ID3D12Device> device;
    ComPtr<ID3D12DescriptorHeap> heap;
    ComPtr<ID3D12Fence> fence;
    ComPtr<ID3D12QueryHeap> queries;
    ComPtr<ID3D12Resource> readback;
    Slot items[slots];
    HANDLE done=nullptr;
    UINT64 issued=0;
    UINT viewStep=0,next=0;
    double frequency=0;
    bool closed=false;

    void measure(UINT i,ID3D12CommandQueue* queue) {
        if (!items[i].cost) return;
        if (!frequency) { UINT64 f=0; if (FAILED(queue->GetTimestampFrequency(&f)) || !f) return; frequency=double(f); }
        D3D12_RANGE range{i*16,i*16+16},none{};
        UINT64* data=nullptr;
        if (FAILED(readback->Map(0,&range,reinterpret_cast<void**>(&data)))) return;
        const UINT64 begin=data[i*2],end=data[i*2+1];
        readback->Unmap(0,&none);
        if (end<begin) return;
        auto& cost=*items[i].cost;
        const auto us=UINT64(double(end-begin)*1e6/frequency);
        ++cost.count; cost.ticks+=us;
        if (us>cost.worst) cost.worst=us;
    }
public:
    std::atomic<UINT64> waits{0};             // every slot was still in flight

    bool start(ID3D12Device* d) {
        viewStep=d->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        D3D12_DESCRIPTOR_HEAP_DESC hd{}; hd.Type=D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
        hd.NumDescriptors=slots*views; hd.Flags=D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
        D3D12_QUERY_HEAP_DESC qd{}; qd.Type=D3D12_QUERY_HEAP_TYPE_TIMESTAMP; qd.Count=slots*2;
        D3D12_HEAP_PROPERTIES back{}; back.Type=D3D12_HEAP_TYPE_READBACK;
        D3D12_RESOURCE_DESC bd{}; bd.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER; bd.Width=slots*16; bd.Height=1;
        bd.DepthOrArraySize=bd.MipLevels=1; bd.SampleDesc.Count=1; bd.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        if (FAILED(d->CreateDescriptorHeap(&hd,IID_PPV_ARGS(&heap))) || FAILED(d->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&fence))) ||
            FAILED(d->CreateQueryHeap(&qd,IID_PPV_ARGS(&queries))) ||
            FAILED(d->CreateCommittedResource(&back,D3D12_HEAP_FLAG_NONE,&bd,D3D12_RESOURCE_STATE_COPY_DEST,nullptr,IID_PPV_ARGS(&readback)))) return false;
        for (auto& s:items) {
            if (FAILED(d->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,IID_PPV_ARGS(&s.allocator))) ||
                FAILED(d->CreateCommandList(0,D3D12_COMMAND_LIST_TYPE_DIRECT,s.allocator.Get(),nullptr,IID_PPV_ARGS(&s.list))) ||
                FAILED(s.list->Close())) return false;
        }
        done=CreateEventW(nullptr,FALSE,FALSE,nullptr);
        device=d;
        return done!=nullptr;
    }
    CPU cpu(const Work& w,UINT i) const { auto h=heap->GetCPUDescriptorHandleForHeapStart(); h.ptr+=SIZE_T(w.slot*views+i)*viewStep; return h; }
    GPU gpu(const Work& w,UINT i=0) const { auto h=heap->GetGPUDescriptorHandleForHeapStart(); h.ptr+=UINT64(w.slot*views+i)*viewStep; return h; }
    void read(const Work& w,UINT i,ID3D12Resource* r,DXGI_FORMAT format,UINT plane=0) {
        D3D12_SHADER_RESOURCE_VIEW_DESC d{};
        d.Format=format; d.ViewDimension=D3D12_SRV_DIMENSION_TEXTURE2D;
        d.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        d.Texture2D.MipLevels=1; d.Texture2D.PlaneSlice=plane;
        rawShaderView(device.Get(),r,&d,cpu(w,i));
    }
    void write(const Work& w,UINT i,ID3D12Resource* r,DXGI_FORMAT format) {
        D3D12_UNORDERED_ACCESS_VIEW_DESC d{};
        d.Format=format; d.ViewDimension=D3D12_UAV_DIMENSION_TEXTURE2D;
        device->CreateUnorderedAccessView(r,nullptr,&d,cpu(w,i));
    }
    // Submission thread only. must: the picture depends on this work, so a full ring waits for the oldest list.
    bool begin(ID3D12CommandQueue* queue,Work& w,bool must) {
        auto& s=items[next];
        if (s.fence>fence->GetCompletedValue()) {
            ++waits;
            if (!must) return false;
            if (SUCCEEDED(fence->SetEventOnCompletion(s.fence,done))) WaitForSingleObject(done,2000);
        }
        w={s.list.Get(),next};
        next=(next+1)%slots;
        if (s.fence) measure(w.slot,queue);
        s.cost=nullptr;
        if (FAILED(s.allocator->Reset()) || FAILED(s.list->Reset(s.allocator.Get(),nullptr))) return false;
        ID3D12DescriptorHeap* heaps[]={heap.Get()};
        w.list->SetDescriptorHeaps(1,heaps);
        w.list->EndQuery(queries.Get(),D3D12_QUERY_TYPE_TIMESTAMP,w.slot*2);
        return true;
    }
    bool end(const Work& w,Timing& cost) {
        w.list->EndQuery(queries.Get(),D3D12_QUERY_TYPE_TIMESTAMP,w.slot*2+1);
        w.list->ResolveQueryData(queries.Get(),D3D12_QUERY_TYPE_TIMESTAMP,w.slot*2,2,readback.Get(),w.slot*16);
        if (FAILED(w.list->Close())) return false;
        items[w.slot].cost=&cost;
        items[w.slot].fence=issued+1;
        closed=true;
        return true;
    }
    // After the call that carried the closed lists.
    void submitted(ID3D12CommandQueue* queue) { if (closed) { closed=false; queue->Signal(fence.Get(),++issued); } }
    UINT64 last() const { return issued; }
    UINT64 completed() const { return fence->GetCompletedValue(); }
};
inline Lists lists;
}
