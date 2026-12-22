#pragma once
#include "commands.hpp"
#include <atomic>

namespace kt {
struct Slot { std::atomic<Q> key{0}, resource{0}; };
constexpr size_t slotCount=1u<<19;
inline Slot* views=nullptr;
inline UINT viewStep=0,rtvStep=0,dsvStep=0;
// A shader-visible heap cannot be a CopyDescriptors source. Record its writes
// only during capture. Keep the CPU staging chain current even while idle.
struct VisibleHeap { Q base,end; };
inline VisibleHeap visible[128]{};
inline std::atomic<UINT> heapCount{0};
inline SRWLOCK heapLock=SRWLOCK_INIT;
inline bool gpuOnly(Q address) {
    auto count=heapCount.load(std::memory_order_acquire);
    for (UINT i=0;i<count;++i)
        if (visible[i].base<=address && address<visible[i].end) return true;
    return false;
}

// Keep non-owning resource identities. Creation is not a per-draw lookup. Probes are bounded.
inline Slot* locate(Q key,bool insert) {
    if (!key) return nullptr;
    size_t start=((key>>4)*11400714819323198485ull)>>(64-19);
    for (size_t i=0;i<24;++i) {
        auto& slot=views[(start+i)&(slotCount-1)];
        Q known=slot.key.load(std::memory_order_relaxed);
        if (!known && insert && slot.key.compare_exchange_strong(known,key)) return &slot;
        if (known==key) return &slot;
        if (!known) return nullptr;
    }
    if (insert) InterlockedExchange(reinterpret_cast<volatile LONG*>(&shared->header.reserved[0]),1);
    return nullptr;
}
inline void remember(CPU handle,Res* resource) {
    if (auto slot=locate(handle.ptr,true)) slot->resource.store(Q(resource),std::memory_order_release);
}
inline Q lookup(Q key) {
    auto slot=locate(key,false);
    return slot ? slot->resource.load(std::memory_order_acquire) : 0;
}
inline void recordTargets(List* s,UINT n,const CPU* r,BOOL contiguous,const CPU* d) {
    if (d) emit(TargetResource,s,8,lookup(d->ptr));
    if (r) for (UINT i=0;i<n && i<8;++i)
        emit(TargetResource,s,i,lookup(contiguous?r[0].ptr+i*rtvStep:r[i].ptr));
}
#define DEVICE_METHOD(N) inline decltype(ID3D12DeviceVtbl::N) original##N=nullptr
DEVICE_METHOD(CreateShaderResourceView);
DEVICE_METHOD(CreateUnorderedAccessView);
DEVICE_METHOD(CreateConstantBufferView);
DEVICE_METHOD(CreateDescriptorHeap);
DEVICE_METHOD(CreateRootSignature);
DEVICE_METHOD(CopyDescriptors);
DEVICE_METHOD(CopyDescriptorsSimple);
#undef DEVICE_METHOD
inline decltype(ID3D12GraphicsCommandListVtbl::SetComputeRootSignature) originalSetComputeRootSignature=nullptr;
inline decltype(ID3D12GraphicsCommandListVtbl::SetGraphicsRootSignature) originalSetGraphicsRootSignature=nullptr;
inline decltype(ID3D12GraphicsCommandListVtbl::SetGraphicsRootDescriptorTable) originalSetGraphicsRootDescriptorTable=nullptr;
inline void WINAPI onSetComputeRootSignature(List* s,ID3D12RootSignature* r) {
    emit(ComputeSignature,s,Q(r)); originalSetComputeRootSignature(s,r);
}
inline void WINAPI onSetGraphicsRootSignature(List* s,ID3D12RootSignature* r) {
    emit(GraphicsSignature,s,Q(r)); originalSetGraphicsRootSignature(s,r);
}
inline void WINAPI onSetGraphicsRootDescriptorTable(List* s,UINT i,GPU h) {
    emit(GraphicsTable,s,i,h.ptr); originalSetGraphicsRootDescriptorTable(s,i,h);
}
inline void WINAPI onCreateConstantBufferView(Device* d,const D3D12_CONSTANT_BUFFER_VIEW_DESC* desc,CPU h) {
    originalCreateConstantBufferView(d,desc,h);
    remember(h,nullptr);
    if (shared->header.active) emit(ViewCopy,d,h.ptr,0);
}
inline void WINAPI onCreateShaderResourceView(Device* d,Res* r,const D3D12_SHADER_RESOURCE_VIEW_DESC* desc,CPU h) {
    originalCreateShaderResourceView(d,r,desc,h);
    remember(h,r);
    if (shared->header.active) emit(ViewCopy,d,h.ptr,Q(r));
}
inline void WINAPI onCreateUnorderedAccessView(Device* d,Res* r,Res* counter,const D3D12_UNORDERED_ACCESS_VIEW_DESC* desc,CPU h) {
    originalCreateUnorderedAccessView(d,r,counter,desc,h);
    remember(h,r);
    if (shared->header.active) emit(ViewCopy,d,h.ptr,Q(r));
}
inline HRESULT WINAPI onCreateDescriptorHeap(Device* d,const D3D12_DESCRIPTOR_HEAP_DESC* desc,REFIID id,void** out) {
    auto hr=originalCreateDescriptorHeap(d,desc,id,out);
    if (SUCCEEDED(hr) && out && *out && desc && desc->Type==D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV
        && (desc->Flags&D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE)) {
        auto heap=static_cast<ID3D12DescriptorHeap*>(*out);
        CPU cpu{};GPU gpu{};
        heap->lpVtbl->GetCPUDescriptorHandleForHeapStart(heap,&cpu);
        heap->lpVtbl->GetGPUDescriptorHandleForHeapStart(heap,&gpu);
        AcquireSRWLockExclusive(&heapLock);
        UINT i=heapCount.load(std::memory_order_relaxed);
        if (i<_countof(visible)) {
            visible[i]={cpu.ptr,cpu.ptr+Q(desc->NumDescriptors)*viewStep};
            heapCount.store(i+1,std::memory_order_release);
        } else InterlockedExchange(reinterpret_cast<volatile LONG*>(&shared->header.reserved[0]),1);
        ReleaseSRWLockExclusive(&heapLock);
        emit(Heap,heap,cpu.ptr,gpu.ptr,desc->NumDescriptors,viewStep);
    }
    return hr;
}
inline void copyViews(Device* d,Q dst,Q src,UINT n,UINT step,bool gpu) {
    if (!step || (gpu && !shared->header.active)) return;
    for (UINT i=0;i<n;++i) {
        Q start=src+Q(i)*step;
        Q target=dst+Q(i)*step;
        Q resource=lookup(start);
        if (!gpu) remember(CPU{target},reinterpret_cast<Res*>(resource));
        if (shared->header.active) emit(ViewCopy,d,target,resource,start);
    }
}
inline UINT strideFor(D3D12_DESCRIPTOR_HEAP_TYPE type) {
    if (type==D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV) return viewStep;
    if (type==D3D12_DESCRIPTOR_HEAP_TYPE_RTV) return rtvStep;
    if (type==D3D12_DESCRIPTOR_HEAP_TYPE_DSV) return dsvStep;
    return 0;
}
inline void WINAPI onCopyDescriptorsSimple(Device* d,UINT n,CPU dst,CPU src,D3D12_DESCRIPTOR_HEAP_TYPE type) {
    copyViews(d,dst.ptr,src.ptr,n,strideFor(type),gpuOnly(dst.ptr));
    originalCopyDescriptorsSimple(d,n,dst,src,type);
}
inline void WINAPI onCopyDescriptors(Device* d,UINT nd,const CPU* dest,const UINT* counts,
                                     UINT ns,const CPU* src,const UINT* sizes,D3D12_DESCRIPTOR_HEAP_TYPE type) {
    if (auto step=strideFor(type)) {
        UINT i=0,j=0,x=0,y=0;
        while (i<nd && j<ns) {
            UINT a=counts?counts[i]:1,b=sizes?sizes[j]:1;
            UINT n=(a-x<b-y)?a-x:b-y;
            copyViews(d,dest[i].ptr+Q(x)*step,src[j].ptr+Q(y)*step,n,step,gpuOnly(dest[i].ptr));
            x+=n;y+=n;
            if (x==a) {x=0;++i;}
            if (y==b) {y=0;++j;}
        }
    }
    originalCopyDescriptors(d,nd,dest,counts,ns,src,sizes,type);
}
inline HRESULT WINAPI onCreateRootSignature(Device* d,UINT mask,const void* bytes,SIZE_T size,REFIID id,void** out) {
    auto hr=originalCreateRootSignature(d,mask,bytes,size,id,out);
    if (FAILED(hr) || !out || !*out) return hr;
    ID3D12VersionedRootSignatureDeserializer* decoder=nullptr;
    if (FAILED(D3D12CreateVersionedRootSignatureDeserializer(bytes,size,
           IID_ID3D12VersionedRootSignatureDeserializer,reinterpret_cast<void**>(&decoder)))) return hr;
    const D3D12_VERSIONED_ROOT_SIGNATURE_DESC* converted=nullptr;
    if (SUCCEEDED(decoder->lpVtbl->GetRootSignatureDescAtVersion(decoder,D3D_ROOT_SIGNATURE_VERSION_1_0,&converted))) {
        auto& desc=converted->Desc_1_0;
        for (UINT i=0;i<desc.NumParameters;++i) {
            const auto& param=desc.pParameters[i];
            if (param.ParameterType!=D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE) continue;
            UINT offset=0;
            for (UINT j=0;j<param.DescriptorTable.NumDescriptorRanges;++j) {
                const auto& range=param.DescriptorTable.pDescriptorRanges[j];
                if (range.OffsetInDescriptorsFromTableStart!=D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND)
                    offset=range.OffsetInDescriptorsFromTableStart;
                if (range.RegisterSpace==0 && (param.ShaderVisibility==D3D12_SHADER_VISIBILITY_ALL ||
                    param.ShaderVisibility==D3D12_SHADER_VISIBILITY_PIXEL))
                    emit(Range,*out,i,range.RangeType,range.BaseShaderRegister,range.NumDescriptors,offset,param.ShaderVisibility);
                offset+=range.NumDescriptors;
            }
        }
    }
    decoder->lpVtbl->Release(decoder);
    return hr;
}
}
