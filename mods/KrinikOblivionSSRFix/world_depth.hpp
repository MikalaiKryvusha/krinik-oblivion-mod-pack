#pragma once
// GPU half. Builds the world-only depth and pyramid in its own short command list on the game's queue.
#include <windows.h>
#include <d3d12.h>
#include <wrl/client.h>
#include <algorithm>
#include <atomic>
#include <memory>
#include <vector>
#include "remove_marked.h"
#include "reduce.h"
#include "fill_columns.h"
#include "fill_rows.h"
#ifdef SSR_DIAGNOSTIC
#include "dump.h"
#include <cstdio>
#endif

namespace ssr {
using Microsoft::WRL::ComPtr;
using CPU=D3D12_CPU_DESCRIPTOR_HANDLE;
using GPU=D3D12_GPU_DESCRIPTOR_HANDLE;
constexpr UINT maxMips=14,frameCount=8,maxTargets=4;
constexpr UINT inputs=3;                      // scene depth, marked depth, marked stencil
constexpr UINT outputs=maxMips+1;             // full resolution followed by every pyramid level

inline decltype(&D3D12CreateDevice) createDevice=nullptr;
inline void (STDMETHODCALLTYPE* rawShaderView)(ID3D12Device*,ID3D12Resource*,const D3D12_SHADER_RESOURCE_VIEW_DESC*,CPU)=nullptr;
inline void (STDMETHODCALLTYPE* rawExecute)(ID3D12CommandQueue*,UINT,ID3D12CommandList* const*)=nullptr;

// One set per depth size. The queue runs in order, so frames can share the textures.
struct Target {
    UINT width=0,height=0,pyramidWidth=0,pyramidHeight=0,mips=0,index=0;
    ComPtr<ID3D12Resource> depth,pyramid;
    ComPtr<ID3D12Resource> mask;              // own copy of the marked models, always readable between two copies
    CPU depthView{},pyramidView{};
    bool readable=false;
};
struct Timing { std::atomic<UINT64> count{0},ticks{0},worst{0}; };

class WorldDepth {
    struct Frame {
        ComPtr<ID3D12CommandAllocator> allocator;
        ComPtr<ID3D12GraphicsCommandList> list;
        UINT64 fence=0;
    };
    ComPtr<ID3D12Device> device;
    ComPtr<ID3D12RootSignature> root;
    ComPtr<ID3D12PipelineState> removePass,reducePass,columnPass,rowPass;
    ComPtr<ID3D12DescriptorHeap> views,staging;
    ComPtr<ID3D12Fence> fence;
    ComPtr<ID3D12QueryHeap> queries;
    ComPtr<ID3D12Resource> readback;
    Frame frames[frameCount];
    std::unique_ptr<Target> targets[maxTargets];
    std::atomic<UINT> ready{0};
    UINT64 issued=0;
    UINT viewStep=0,next=0;
    double frequency=0;
#ifdef SSR_DIAGNOSTIC
    ComPtr<ID3D12PipelineState> dumpPass;
    ComPtr<ID3D12Resource> dumpBuffer,dumpRead;
    HANDLE dumpRequest=nullptr;
    std::atomic<UINT64> dumpFence{0};
    UINT dumpWidth=0,dumpHeight=0;
#endif

    CPU cpu(ID3D12DescriptorHeap* heap,UINT i) const { auto h=heap->GetCPUDescriptorHandleForHeapStart(); h.ptr+=SIZE_T(i)*viewStep; return h; }
    GPU gpu(UINT i) const { auto h=views->GetGPUDescriptorHandleForHeapStart(); h.ptr+=UINT64(i)*viewStep; return h; }
    static UINT frameSlot(UINT i) { return i*inputs; }
    static UINT targetSlot(UINT i) { return frameCount*inputs+i*outputs; }

    bool texture(UINT width,UINT height,UINT mips,ComPtr<ID3D12Resource>& out) {
        D3D12_HEAP_PROPERTIES heap{}; heap.Type=D3D12_HEAP_TYPE_DEFAULT;
        D3D12_RESOURCE_DESC d{};
        d.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        d.Width=width; d.Height=height; d.DepthOrArraySize=1; d.MipLevels=UINT16(mips);
        d.Format=DXGI_FORMAT_R32_FLOAT; d.SampleDesc.Count=1; d.Flags=D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
        return SUCCEEDED(device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&d,D3D12_RESOURCE_STATE_UNORDERED_ACCESS,nullptr,IID_PPV_ARGS(&out)));
    }
    void shaderView(ID3D12Resource* r,DXGI_FORMAT format,UINT mips,UINT plane,CPU at) {
        D3D12_SHADER_RESOURCE_VIEW_DESC d{};
        d.Format=format; d.ViewDimension=D3D12_SRV_DIMENSION_TEXTURE2D;
        d.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        d.Texture2D.MipLevels=mips; d.Texture2D.PlaneSlice=plane;
        rawShaderView(device.Get(),r,&d,at);
    }

public:
    std::atomic<UINT64> busy{0};              // skipped because every frame slot was still in flight
    Timing cost;                              // GPU microseconds

    // Runs on the preparation thread. The first version prepared inside the renderer and held it for 522 ms.
    bool start(ID3D12Device* d) {
        viewStep=d->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        D3D12_DESCRIPTOR_RANGE ranges[2]{{D3D12_DESCRIPTOR_RANGE_TYPE_SRV,inputs,0,0,0},{D3D12_DESCRIPTOR_RANGE_TYPE_UAV,2,0,0,0}};
        D3D12_ROOT_PARAMETER p[4]{};
        p[0].ParameterType=p[1].ParameterType=D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        p[0].DescriptorTable={1,&ranges[0]}; p[1].DescriptorTable={1,&ranges[1]};
        p[2].ParameterType=D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS; p[2].Constants={0,0,4};
        p[3].ParameterType=D3D12_ROOT_PARAMETER_TYPE_UAV; p[3].Descriptor={2,0};
        D3D12_ROOT_SIGNATURE_DESC rd{}; rd.NumParameters=3; rd.pParameters=p;
#ifdef SSR_DIAGNOSTIC
        rd.NumParameters=4;
#endif
        ComPtr<ID3DBlob> blob;
        if (FAILED(D3D12SerializeRootSignature(&rd,D3D_ROOT_SIGNATURE_VERSION_1,&blob,nullptr)) ||
            FAILED(d->CreateRootSignature(0,blob->GetBufferPointer(),blob->GetBufferSize(),IID_PPV_ARGS(&root)))) return false;
        D3D12_COMPUTE_PIPELINE_STATE_DESC pd{}; pd.pRootSignature=root.Get();
        pd.CS={g_remove_marked,sizeof(g_remove_marked)};
        if (FAILED(d->CreateComputePipelineState(&pd,IID_PPV_ARGS(&removePass)))) return false;
        pd.CS={g_reduce,sizeof(g_reduce)};
        if (FAILED(d->CreateComputePipelineState(&pd,IID_PPV_ARGS(&reducePass)))) return false;
        pd.CS={g_fill_columns,sizeof(g_fill_columns)};
        if (FAILED(d->CreateComputePipelineState(&pd,IID_PPV_ARGS(&columnPass)))) return false;
        pd.CS={g_fill_rows,sizeof(g_fill_rows)};
        if (FAILED(d->CreateComputePipelineState(&pd,IID_PPV_ARGS(&rowPass)))) return false;
        D3D12_DESCRIPTOR_HEAP_DESC hd{}; hd.Type=D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
        hd.NumDescriptors=frameCount*inputs+maxTargets*outputs; hd.Flags=D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
        if (FAILED(d->CreateDescriptorHeap(&hd,IID_PPV_ARGS(&views)))) return false;
        hd.NumDescriptors=maxTargets*2; hd.Flags=D3D12_DESCRIPTOR_HEAP_FLAG_NONE;
        if (FAILED(d->CreateDescriptorHeap(&hd,IID_PPV_ARGS(&staging)))) return false;
        if (FAILED(d->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&fence)))) return false;
        for (auto& f:frames) {
            if (FAILED(d->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,IID_PPV_ARGS(&f.allocator))) ||
                FAILED(d->CreateCommandList(0,D3D12_COMMAND_LIST_TYPE_DIRECT,f.allocator.Get(),nullptr,IID_PPV_ARGS(&f.list))) ||
                FAILED(f.list->Close())) return false;
        }
        D3D12_QUERY_HEAP_DESC qd{}; qd.Type=D3D12_QUERY_HEAP_TYPE_TIMESTAMP; qd.Count=frameCount*2;
        D3D12_HEAP_PROPERTIES heap{}; heap.Type=D3D12_HEAP_TYPE_READBACK;
        D3D12_RESOURCE_DESC bd{}; bd.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER; bd.Width=frameCount*16; bd.Height=1;
        bd.DepthOrArraySize=bd.MipLevels=1; bd.SampleDesc.Count=1; bd.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        if (FAILED(d->CreateQueryHeap(&qd,IID_PPV_ARGS(&queries))) ||
            FAILED(d->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&bd,D3D12_RESOURCE_STATE_COPY_DEST,nullptr,IID_PPV_ARGS(&readback)))) return false;
#ifdef SSR_DIAGNOSTIC
        pd.CS={g_dump,sizeof(g_dump)};
        if (FAILED(d->CreateComputePipelineState(&pd,IID_PPV_ARGS(&dumpPass)))) return false;
        wchar_t name[64]; swprintf_s(name,L"Local\\KrinikOblivionSSRFix.%lu",GetCurrentProcessId());
        dumpRequest=CreateEventW(nullptr,FALSE,FALSE,name);
#endif
        device=d;
        return true;
    }

    // Entries are published once and never move or change size, so readers need no lock.
    Target* find(const D3D12_RESOURCE_DESC& depth,const D3D12_RESOURCE_DESC& pyramid) const {
        for (UINT i=0,n=ready.load(std::memory_order_acquire);i<n;++i) {
            auto t=targets[i].get();
            if (t->width==depth.Width && t->height==depth.Height && t->pyramidWidth==pyramid.Width &&
                t->pyramidHeight==pyramid.Height && t->mips==pyramid.MipLevels) return t;
        }
        return nullptr;
    }
    // The mask belongs to the first entry of its size. The pyramid does not matter for it.
    ID3D12Resource* mask(UINT64 width,UINT height) const {
        for (UINT i=0,n=ready.load(std::memory_order_acquire);i<n;++i)
            if (targets[i]->width==width && targets[i]->height==height) return targets[i]->mask.Get();
        return nullptr;
    }
    // Preparation thread only. A resize during play uses one entry. With a full table the original inputs stay.
    Target* create(const D3D12_RESOURCE_DESC& depth,const D3D12_RESOURCE_DESC& pyramid) {
        const UINT free=ready;
        if (!device || pyramid.MipLevels>maxMips || free==maxTargets) return nullptr;
        auto t=std::make_unique<Target>();
        t->width=UINT(depth.Width); t->height=depth.Height; t->index=free;
        t->pyramidWidth=UINT(pyramid.Width); t->pyramidHeight=pyramid.Height; t->mips=pyramid.MipLevels;
        if (!texture(t->width,t->height,1,t->depth) || !texture(t->pyramidWidth,t->pyramidHeight,t->mips,t->pyramid)) return nullptr;
        {
            D3D12_HEAP_PROPERTIES heap{}; heap.Type=D3D12_HEAP_TYPE_DEFAULT;
            auto d=depth; d.Alignment=0; d.Flags=D3D12_RESOURCE_FLAG_NONE;
            if (FAILED(device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&d,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE,nullptr,IID_PPV_ARGS(&t->mask)))) return nullptr;
        }
        t->depthView=cpu(staging.Get(),free*2); t->pyramidView=cpu(staging.Get(),free*2+1);
        shaderView(t->depth.Get(),DXGI_FORMAT_R32_FLOAT,1,0,t->depthView);
        shaderView(t->pyramid.Get(),DXGI_FORMAT_R32_FLOAT,t->mips,0,t->pyramidView);
        D3D12_UNORDERED_ACCESS_VIEW_DESC ud{}; ud.Format=DXGI_FORMAT_R32_FLOAT; ud.ViewDimension=D3D12_UAV_DIMENSION_TEXTURE2D;
        device->CreateUnorderedAccessView(t->depth.Get(),nullptr,&ud,cpu(views.Get(),targetSlot(free)));
        for (UINT m=0;m<maxMips;++m) {
            // The last level still needs a valid second descriptor behind it.
            ud.Texture2D.MipSlice=std::min(m,t->mips-1);
            device->CreateUnorderedAccessView(t->pyramid.Get(),nullptr,&ud,cpu(views.Get(),targetSlot(free)+1+m));
        }
        targets[free]=std::move(t);
        ready.store(free+1,std::memory_order_release);
        return targets[free].get();
    }

    // Runs on the submission thread, before the list that reads the result. Never waits for the GPU.
    void build(ID3D12CommandQueue* queue,Target& t,ID3D12Resource* scene,ID3D12Resource* marked,UINT marker) {
        const auto done=fence->GetCompletedValue();
        UINT i=next;
        if (frames[i].fence>done) { ++busy; return; }
        next=(next+1)%frameCount;
        auto& f=frames[i];
        if (f.fence) measure(i,queue);
        if (FAILED(f.allocator->Reset()) || FAILED(f.list->Reset(f.allocator.Get(),nullptr))) { ++busy; return; }
        auto list=f.list.Get();
        const UINT slot=frameSlot(i);
        shaderView(scene,DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS,1,0,cpu(views.Get(),slot));
        shaderView(marked,DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS,1,0,cpu(views.Get(),slot+1));
        shaderView(marked,DXGI_FORMAT_X32_TYPELESS_G8X24_UINT,1,1,cpu(views.Get(),slot+2));
        ID3D12DescriptorHeap* heaps[]={views.Get()};
        list->EndQuery(queries.Get(),D3D12_QUERY_TYPE_TIMESTAMP,i*2);
        list->SetDescriptorHeaps(1,heaps);
        list->SetComputeRootSignature(root.Get());
        list->SetComputeRootDescriptorTable(0,gpu(slot));
        if (t.readable) change(list,t,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        UINT width=t.width,height=t.height;
        UINT constants[4]={marker,marked?1u:0u,width,height};
        list->SetPipelineState(removePass.Get());
        list->SetComputeRootDescriptorTable(1,gpu(targetSlot(t.index)));
        list->SetComputeRoot32BitConstants(2,4,constants,0);
        list->Dispatch((width+7)/8,(height+7)/8,1);
        if (marked) {
            D3D12_RESOURCE_BARRIER wait{}; wait.Type=D3D12_RESOURCE_BARRIER_TYPE_UAV; wait.UAV.pResource=t.depth.Get();
            list->ResourceBarrier(1,&wait);
            list->SetPipelineState(columnPass.Get());
            list->Dispatch((width+63)/64,1,1);
            list->ResourceBarrier(1,&wait);
            list->SetPipelineState(rowPass.Get());
            list->Dispatch(1,(height+63)/64,1);
        }
        list->SetPipelineState(reducePass.Get());
        for (UINT m=0;m<t.mips;++m) {
            D3D12_RESOURCE_BARRIER wait{}; wait.Type=D3D12_RESOURCE_BARRIER_TYPE_UAV; wait.UAV.pResource=m?t.pyramid.Get():t.depth.Get();
            list->ResourceBarrier(1,&wait);
            constants[2]=width; constants[3]=height;
            list->SetComputeRoot32BitConstants(2,4,constants,0);
            list->SetComputeRootDescriptorTable(1,gpu(targetSlot(t.index)+m));
            // Only the part of the level that covers the picture. The game's pyramid is larger than the view.
            width=std::min((width+1)/2,std::max(t.pyramidWidth>>m,1u));
            height=std::min((height+1)/2,std::max(t.pyramidHeight>>m,1u));
            list->Dispatch((width+7)/8,(height+7)/8,1);
        }
#ifdef SSR_DIAGNOSTIC
        const bool dumping=recordDump(list,t,constants);
#endif
        change(list,t,D3D12_RESOURCE_STATE_UNORDERED_ACCESS,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        t.readable=true;
        list->EndQuery(queries.Get(),D3D12_QUERY_TYPE_TIMESTAMP,i*2+1);
        list->ResolveQueryData(queries.Get(),D3D12_QUERY_TYPE_TIMESTAMP,i*2,2,readback.Get(),i*16);
        if (FAILED(list->Close())) { ++busy; return; }
        ID3D12CommandList* lists[]={list};
        rawExecute(queue,1,lists);
        f.fence=++issued;
        queue->Signal(fence.Get(),f.fence);
#ifdef SSR_DIAGNOSTIC
        if (dumping) dumpFence=f.fence;
#endif
    }
#ifdef SSR_DIAGNOSTIC
    // One request writes scene depth, marked depth, marked stencil and the result as four floats per pixel.
    bool recordDump(ID3D12GraphicsCommandList* list,Target& t,UINT (&constants)[4]) {
        if (dumpFence || WaitForSingleObject(dumpRequest,0)!=WAIT_OBJECT_0) return false;
        const UINT64 size=UINT64(t.width)*t.height*16;
        auto make=[&](D3D12_HEAP_TYPE type,D3D12_RESOURCE_FLAGS flags,D3D12_RESOURCE_STATES state,ComPtr<ID3D12Resource>& out) {
            D3D12_HEAP_PROPERTIES heap{}; heap.Type=type;
            D3D12_RESOURCE_DESC d{}; d.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER; d.Width=size; d.Height=1; d.DepthOrArraySize=d.MipLevels=1;
            d.SampleDesc.Count=1; d.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR; d.Flags=flags; out.Reset();
            return SUCCEEDED(device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&d,state,nullptr,IID_PPV_ARGS(&out)));
        };
        if (!make(D3D12_HEAP_TYPE_DEFAULT,D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,D3D12_RESOURCE_STATE_COMMON,dumpBuffer) ||
            !make(D3D12_HEAP_TYPE_READBACK,D3D12_RESOURCE_FLAG_NONE,D3D12_RESOURCE_STATE_COPY_DEST,dumpRead)) return false;
        dumpWidth=constants[2]=t.width; dumpHeight=constants[3]=t.height;
        list->SetPipelineState(dumpPass.Get());
        list->SetComputeRoot32BitConstants(2,4,constants,0);
        list->SetComputeRootDescriptorTable(1,gpu(targetSlot(t.index)));
        list->SetComputeRootUnorderedAccessView(3,dumpBuffer->GetGPUVirtualAddress());
        list->Dispatch((t.width+7)/8,(t.height+7)/8,1);
        D3D12_RESOURCE_BARRIER b{}; b.Type=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        b.Transition={dumpBuffer.Get(),D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,D3D12_RESOURCE_STATE_UNORDERED_ACCESS,D3D12_RESOURCE_STATE_COPY_SOURCE};
        list->ResourceBarrier(1,&b);
        list->CopyResource(dumpRead.Get(),dumpBuffer.Get());
        return true;
    }
    // Called from the preparation thread.
    void saveDump(const wchar_t* path) {
        if (!dumpFence || fence->GetCompletedValue()<dumpFence) return;
        void* data=nullptr; FILE* f=nullptr;
        if (SUCCEEDED(dumpRead->Map(0,nullptr,&data))) {
            if (!_wfopen_s(&f,path,L"wb") && f) { const UINT head[2]={dumpWidth,dumpHeight}; fwrite(head,4,2,f); fwrite(data,16,size_t(dumpWidth)*dumpHeight,f); fclose(f); }
            D3D12_RANGE none{}; dumpRead->Unmap(0,&none);
        }
        dumpFence=0;
    }
#endif

private:
    void change(ID3D12GraphicsCommandList* list,Target& t,D3D12_RESOURCE_STATES from,D3D12_RESOURCE_STATES to) {
        D3D12_RESOURCE_BARRIER b[2]{};
        for (UINT i=0;i<2;++i) {
            b[i].Type=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
            b[i].Transition={i?t.pyramid.Get():t.depth.Get(),D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,from,to};
        }
        list->ResourceBarrier(2,b);
    }
    void measure(UINT i,ID3D12CommandQueue* queue) {
        if (!frequency) { UINT64 f=0; if (FAILED(queue->GetTimestampFrequency(&f)) || !f) return; frequency=double(f); }
        D3D12_RANGE range{i*16,i*16+16},none{};
        UINT64* data=nullptr;
        if (FAILED(readback->Map(0,&range,reinterpret_cast<void**>(&data)))) return;
        const UINT64 begin=data[i*2],end=data[i*2+1];
        readback->Unmap(0,&none);
        if (end<begin) return;
        const auto us=UINT64(double(end-begin)*1e6/frequency);
        ++cost.count; cost.ticks+=us;
        if (us>cost.worst) cost.worst=us;
    }
};
}
