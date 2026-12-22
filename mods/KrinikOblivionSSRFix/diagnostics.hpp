#pragma once
// Diagnostic build only. Copies the two outputs of the next water trace, hit distance and radiance, to a local file.
// CopyTextureRegion leaves the compute state of the game's list intact.
#include "world_depth.hpp"
#include <cstdio>

namespace ssr {
struct TraceOutputs {
    ComPtr<ID3D12Resource> read[2];
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT shape[2]{};
    UINT64 size[2]{};
    HANDLE request=nullptr;
    std::atomic<UINT64> recorded{0};          // tick of the recording, zero while idle

    void open() {
        wchar_t name[72]; swprintf_s(name,L"Local\\KrinikOblivionSSRFix.trace.%lu",GetCurrentProcessId());
        request=CreateEventW(nullptr,FALSE,FALSE,name);
    }
    void copy(ID3D12GraphicsCommandList* list,ID3D12Resource* const (&from)[2]) {
        if (!from[0] || !from[1] || recorded || !request || WaitForSingleObject(request,0)!=WAIT_OBJECT_0) return;
        ComPtr<ID3D12Device> device;
        if (FAILED(from[0]->GetDevice(IID_PPV_ARGS(&device)))) return;
        for (UINT i=0;i<2;++i) {
            const auto d=from[i]->GetDesc();
            device->GetCopyableFootprints(&d,0,1,0,&shape[i],nullptr,nullptr,&size[i]);
            D3D12_HEAP_PROPERTIES heap{}; heap.Type=D3D12_HEAP_TYPE_READBACK;
            D3D12_RESOURCE_DESC b{}; b.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER; b.Width=size[i]; b.Height=1; b.DepthOrArraySize=b.MipLevels=1;
            b.SampleDesc.Count=1; b.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
            read[i].Reset();
            if (FAILED(device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&b,D3D12_RESOURCE_STATE_COPY_DEST,nullptr,IID_PPV_ARGS(&read[i])))) return;
        }
        for (UINT i=0;i<2;++i) {
            D3D12_RESOURCE_BARRIER b{}; b.Type=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
            b.Transition={from[i],0,D3D12_RESOURCE_STATE_UNORDERED_ACCESS,D3D12_RESOURCE_STATE_COPY_SOURCE};
            list->ResourceBarrier(1,&b);
            D3D12_TEXTURE_COPY_LOCATION to{},src{};
            to.pResource=read[i].Get(); to.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT; to.PlacedFootprint=shape[i];
            src.pResource=from[i]; src.Type=D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
            list->CopyTextureRegion(&to,0,0,0,&src,nullptr);
            std::swap(b.Transition.StateBefore,b.Transition.StateAfter);
            list->ResourceBarrier(1,&b);
        }
        recorded=GetTickCount64();
    }
    // Preparation thread. One second is far longer than any queued frame.
    void save(const wchar_t* path) {
        if (!recorded || GetTickCount64()-recorded<1000) return;
        FILE* f=nullptr;
        if (!_wfopen_s(&f,path,L"wb") && f) {
            for (UINT i=0;i<2;++i) {
                void* data=nullptr;
                const auto& s=shape[i].Footprint;
                const UINT head[4]={s.Width,s.Height,s.RowPitch,UINT(s.Format)};
                fwrite(head,4,4,f);
                if (SUCCEEDED(read[i]->Map(0,nullptr,&data))) { fwrite(data,s.RowPitch,s.Height,f); D3D12_RANGE none{}; read[i]->Unmap(0,&none); }
            }
            fclose(f);
        }
        recorded=0;
    }
};
inline TraceOutputs traceOutputs;
}
