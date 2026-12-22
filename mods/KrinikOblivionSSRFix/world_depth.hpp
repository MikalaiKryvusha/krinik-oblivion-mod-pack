#pragma once
// Depth and pyramid for the water ray, built from the scene depth and the hidden layer.
#include "gpu.hpp"
#include "uncover.h"
#include "reduce.h"
#include <memory>

namespace ssr {
constexpr UINT maxMips=14,maxTargets=4;
constexpr UINT outputs=maxMips+1;             // full resolution followed by every pyramid level

// One set per depth size. The queue runs in order, so frames can share the textures.
struct Target {
    UINT width=0,height=0,pyramidWidth=0,pyramidHeight=0,mips=0;
    ComPtr<ID3D12Resource> depth,pyramid;
    ComPtr<ID3D12DescriptorHeap> views;       // two inputs of the game's table, then the writable levels
    CPU depthView{},pyramidView{};
    bool readable=false;
};

class WorldDepth {
    ComPtr<ID3D12Device> device;
    ComPtr<ID3D12RootSignature> root;
    ComPtr<ID3D12PipelineState> uncoverPass,reducePass;
    std::unique_ptr<Target> targets[maxTargets];
    std::atomic<UINT> ready{0};
    UINT viewStep=0;

    CPU at(const Target& t,UINT i) const { auto h=t.views->GetCPUDescriptorHandleForHeapStart(); h.ptr+=SIZE_T(i)*viewStep; return h; }
    bool texture(UINT width,UINT height,UINT mips,ComPtr<ID3D12Resource>& out) {
        D3D12_HEAP_PROPERTIES heap{}; heap.Type=D3D12_HEAP_TYPE_DEFAULT;
        D3D12_RESOURCE_DESC d{};
        d.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        d.Width=width; d.Height=height; d.DepthOrArraySize=1; d.MipLevels=UINT16(mips);
        d.Format=DXGI_FORMAT_R32_FLOAT; d.SampleDesc.Count=1; d.Flags=D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
        return SUCCEEDED(device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&d,D3D12_RESOURCE_STATE_UNORDERED_ACCESS,nullptr,IID_PPV_ARGS(&out)));
    }
    static void change(ID3D12GraphicsCommandList* list,Target& t,State from,State to) {
        Barriers b; b.add(t.depth.Get(),all,from,to); b.add(t.pyramid.Get(),all,from,to); b.put(list);
    }
    static void finish(ID3D12GraphicsCommandList* list,ID3D12Resource* r) {
        D3D12_RESOURCE_BARRIER b{}; b.Type=D3D12_RESOURCE_BARRIER_TYPE_UAV; b.UAV.pResource=r; list->ResourceBarrier(1,&b);
    }

public:
    Timing cost;

    // Preparation thread.
    bool start(ID3D12Device* d) {
        viewStep=d->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        D3D12_DESCRIPTOR_RANGE ranges[2]{{D3D12_DESCRIPTOR_RANGE_TYPE_SRV,2,0,0,0},{D3D12_DESCRIPTOR_RANGE_TYPE_UAV,2,0,0,0}};
        D3D12_ROOT_PARAMETER p[3]{};
        p[0].ParameterType=p[1].ParameterType=D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        p[0].DescriptorTable={1,&ranges[0]}; p[1].DescriptorTable={1,&ranges[1]};
        p[2].ParameterType=D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS; p[2].Constants={0,0,4};
        D3D12_ROOT_SIGNATURE_DESC rd{}; rd.NumParameters=3; rd.pParameters=p;
        ComPtr<ID3DBlob> blob;
        if (FAILED(D3D12SerializeRootSignature(&rd,D3D_ROOT_SIGNATURE_VERSION_1,&blob,nullptr)) ||
            FAILED(d->CreateRootSignature(0,blob->GetBufferPointer(),blob->GetBufferSize(),IID_PPV_ARGS(&root)))) return false;
        D3D12_COMPUTE_PIPELINE_STATE_DESC pd{}; pd.pRootSignature=root.Get();
        pd.CS={g_uncover,sizeof(g_uncover)};
        if (FAILED(d->CreateComputePipelineState(&pd,IID_PPV_ARGS(&uncoverPass)))) return false;
        pd.CS={g_reduce,sizeof(g_reduce)};
        if (FAILED(d->CreateComputePipelineState(&pd,IID_PPV_ARGS(&reducePass)))) return false;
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
    // Preparation thread. A resize during play uses one entry. With a full table the original inputs stay.
    bool add(const D3D12_RESOURCE_DESC& depth,const D3D12_RESOURCE_DESC& pyramid) {
        const UINT free=ready;
        if (!device || pyramid.MipLevels>maxMips || free==maxTargets || find(depth,pyramid)) return false;
        auto t=std::make_unique<Target>();
        t->width=UINT(depth.Width); t->height=depth.Height;
        t->pyramidWidth=UINT(pyramid.Width); t->pyramidHeight=pyramid.Height; t->mips=pyramid.MipLevels;
        D3D12_DESCRIPTOR_HEAP_DESC hd{}; hd.Type=D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV; hd.NumDescriptors=2+outputs;
        if (!texture(t->width,t->height,1,t->depth) || !texture(t->pyramidWidth,t->pyramidHeight,t->mips,t->pyramid) ||
            FAILED(device->CreateDescriptorHeap(&hd,IID_PPV_ARGS(&t->views)))) return false;
        D3D12_SHADER_RESOURCE_VIEW_DESC sd{}; sd.Format=DXGI_FORMAT_R32_FLOAT; sd.ViewDimension=D3D12_SRV_DIMENSION_TEXTURE2D;
        sd.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING; sd.Texture2D.MipLevels=1;
        rawShaderView(device.Get(),t->depth.Get(),&sd,t->depthView=at(*t,0));
        sd.Texture2D.MipLevels=t->mips;
        rawShaderView(device.Get(),t->pyramid.Get(),&sd,t->pyramidView=at(*t,1));
        D3D12_UNORDERED_ACCESS_VIEW_DESC ud{}; ud.Format=DXGI_FORMAT_R32_FLOAT; ud.ViewDimension=D3D12_UAV_DIMENSION_TEXTURE2D;
        device->CreateUnorderedAccessView(t->depth.Get(),nullptr,&ud,at(*t,2));
        for (UINT m=0;m<maxMips;++m) {
            // The last level still needs a valid second descriptor behind it.
            ud.Texture2D.MipSlice=std::min(m,t->mips-1);
            device->CreateUnorderedAccessView(t->pyramid.Get(),nullptr,&ud,at(*t,3+m));
        }
        targets[free]=std::move(t);
        ready.store(free+1,std::memory_order_release);
        return true;
    }

    // Submission thread, before the list that reads the result. The compute shaders of the game can read scene here.
    // hidden rests in the depth write state. Without it the result is a copy of the scene depth.
    void build(const Lists::Work& w,Target& t,ID3D12Resource* scene,ID3D12Resource* hidden) {
        auto list=w.list;
        const auto read=D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE,write=D3D12_RESOURCE_STATE_UNORDERED_ACCESS,rest=D3D12_RESOURCE_STATE_DEPTH_WRITE;
        lists.read(w,0,scene,depthRead);
        lists.read(w,1,hidden,hidden?depthRead:DXGI_FORMAT_R32_FLOAT);
        device->CopyDescriptorsSimple(outputs,lists.cpu(w,2),at(t,2),D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        Barriers b;
        if (hidden) { b.add(hidden,0,rest,read); b.put(list); }
        if (t.readable) change(list,t,read,write);
        UINT width=t.width,height=t.height;
        UINT constants[4]={hidden?1u:0u,0,width,height};
        list->SetComputeRootSignature(root.Get());
        list->SetComputeRootDescriptorTable(0,lists.gpu(w));
        list->SetComputeRootDescriptorTable(1,lists.gpu(w,2));
        list->SetComputeRoot32BitConstants(2,4,constants,0);
        list->SetPipelineState(uncoverPass.Get());
        list->Dispatch((width+7)/8,(height+7)/8,1);
        list->SetPipelineState(reducePass.Get());
        for (UINT m=0;m<t.mips;++m) {
            finish(list,m?t.pyramid.Get():t.depth.Get());
            constants[2]=width; constants[3]=height;
            list->SetComputeRoot32BitConstants(2,4,constants,0);
            list->SetComputeRootDescriptorTable(1,lists.gpu(w,2+m));      // the level above and the level to write
            // Only the part of the level that covers the picture. The game's pyramid is larger than the view.
            width=std::min((width+1)/2,std::max(t.pyramidWidth>>m,1u));
            height=std::min((height+1)/2,std::max(t.pyramidHeight>>m,1u));
            list->Dispatch((width+7)/8,(height+7)/8,1);
        }
        change(list,t,write,read);
        t.readable=true;
        if (hidden) { b.add(hidden,0,read,rest); b.put(list); }
    }
};
inline WorldDepth world;
}
