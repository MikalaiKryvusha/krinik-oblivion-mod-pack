#pragma once
// Diagnostic build only. Copies the textures of one frame to a local file on request.
// The submission adds the copies as lists of its own. The file is written by the preparation thread.
#include "gpu.hpp"
#include <cstdio>
#include <string>
#include <vector>

namespace ssr {
class FrameDump {
    struct Item { std::string name; ComPtr<ID3D12Resource> read; D3D12_PLACED_SUBRESOURCE_FOOTPRINT shape; UINT64 size; };
    std::vector<Item> items;
    HANDLE request=nullptr;
    std::atomic<UINT64> fence{0};             // the last copy of a complete dump
    bool open=false;                          // submission thread
public:
    void start() {
        wchar_t name[72]; swprintf_s(name,L"Local\\KrinikOblivionSSRFix.frame.%lu",GetCurrentProcessId());
        request=CreateEventW(nullptr,FALSE,FALSE,name);
    }
    // One dump at a time. The first part holds the surfaces, the second one the finished color of the same frame.
    bool begin() {
        if (open || fence || !request || WaitForSingleObject(request,0)!=WAIT_OBJECT_0) return false;
        items.clear();
        return open=true;
    }
    bool waiting() const { return open; }
    void finish(UINT64 last) { open=false; fence=last; }
    void copy(const Lists::Work& w,const char* name,ID3D12Resource* from,UINT plane,State state) {
        ComPtr<ID3D12Device> device;
        if (!from || FAILED(from->GetDevice(IID_PPV_ARGS(&device)))) return;
        const auto d=from->GetDesc();
        Item i; i.name=name;
        device->GetCopyableFootprints(&d,plane,1,0,&i.shape,nullptr,nullptr,&i.size);
        D3D12_HEAP_PROPERTIES heap{}; heap.Type=D3D12_HEAP_TYPE_READBACK;
        D3D12_RESOURCE_DESC b{}; b.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER; b.Width=i.size; b.Height=1; b.DepthOrArraySize=b.MipLevels=1;
        b.SampleDesc.Count=1; b.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        if (FAILED(device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&b,D3D12_RESOURCE_STATE_COPY_DEST,nullptr,IID_PPV_ARGS(&i.read)))) return;
        Barriers bars; bars.add(from,plane,state,D3D12_RESOURCE_STATE_COPY_SOURCE); bars.put(w.list);
        D3D12_TEXTURE_COPY_LOCATION to{},src{};
        to.pResource=i.read.Get(); to.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT; to.PlacedFootprint=i.shape;
        src.pResource=from; src.Type=D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX; src.SubresourceIndex=plane;
        w.list->CopyTextureRegion(&to,0,0,0,&src,nullptr);
        bars.add(from,plane,D3D12_RESOURCE_STATE_COPY_SOURCE,state); bars.put(w.list);
        items.push_back(std::move(i));
    }
    // Preparation thread. Text header with one line per image, an empty line, then the rows with their pitch.
    void save(const wchar_t* path,UINT64 completed) {
        if (!fence || completed<fence) return;
        FILE* f=nullptr;
        if (!_wfopen_s(&f,path,L"wb") && f) {
            for (auto& i:items) fprintf(f,"%s %u %u %u %u %llu\n",i.name.c_str(),i.shape.Footprint.Width,i.shape.Footprint.Height,i.shape.Footprint.RowPitch,UINT(i.shape.Footprint.Format),i.size);
            fputc('\n',f);
            for (auto& i:items) {
                void* data=nullptr;
                if (FAILED(i.read->Map(0,nullptr,&data))) break;
                fwrite(data,1,size_t(i.size),f);
                D3D12_RANGE none{}; i.read->Unmap(0,&none);
            }
            fclose(f);
        }
        items.clear();
        fence=0;
    }
};
inline FrameDump frameDump;

// Leaves out one part of the work while the game runs, to find what it costs. The reflection is wrong meanwhile.
class Parts {
    const volatile UINT* mask=nullptr;
public:
    static constexpr UINT secondDraw=1,layer=2,traces=4;
    void start() {
        wchar_t name[72]; swprintf_s(name,L"Local\\KrinikOblivionSSRFix.parts.%lu",GetCurrentProcessId());
        if (auto h=CreateFileMappingW(INVALID_HANDLE_VALUE,nullptr,PAGE_READWRITE,0,4096,name)) mask=static_cast<const volatile UINT*>(MapViewOfFile(h,FILE_MAP_READ,0,0,4));
    }
    bool off(UINT part) const { return mask && (*mask&part); }
};
inline Parts parts;
}
