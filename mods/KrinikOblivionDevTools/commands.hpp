#pragma once
#include "pipelines.hpp"
#include <MinHook.h>

namespace kt {
using List=ID3D12GraphicsCommandList;
using Queue=ID3D12CommandQueue;
using Device=ID3D12Device;
using Res=ID3D12Resource;
using PSO=ID3D12PipelineState;
using CPU=D3D12_CPU_DESCRIPTOR_HANDLE;
using GPU=D3D12_GPU_DESCRIPTOR_HANDLE;
void recordTargets(List*,UINT,const CPU*,BOOL,const CPU*);

// Each observer calls the D3D12 implementation exactly once with unchanged arguments.
#define ORIGINAL(T,N) inline decltype(T##Vtbl::N) original##N=nullptr
ORIGINAL(ID3D12GraphicsCommandList,Reset);
ORIGINAL(ID3D12GraphicsCommandList,Close);
ORIGINAL(ID3D12GraphicsCommandList,DrawIndexedInstanced);
ORIGINAL(ID3D12GraphicsCommandList,DrawInstanced);
ORIGINAL(ID3D12GraphicsCommandList,Dispatch);
ORIGINAL(ID3D12GraphicsCommandList,SetPipelineState);
ORIGINAL(ID3D12GraphicsCommandList,IASetIndexBuffer);
ORIGINAL(ID3D12GraphicsCommandList,OMSetRenderTargets);
ORIGINAL(ID3D12GraphicsCommandList,OMSetStencilRef);
ORIGINAL(ID3D12GraphicsCommandList,ExecuteIndirect);
ORIGINAL(ID3D12GraphicsCommandList,ResourceBarrier);
ORIGINAL(ID3D12GraphicsCommandList,CopyResource);
ORIGINAL(ID3D12GraphicsCommandList,CopyTextureRegion);
ORIGINAL(ID3D12GraphicsCommandList,SetComputeRootDescriptorTable);
ORIGINAL(ID3D12CommandQueue,ExecuteCommandLists);
ORIGINAL(ID3D12Device,CreateGraphicsPipelineState);
ORIGINAL(ID3D12Device,CreateComputePipelineState);
ORIGINAL(ID3D12Device2,CreatePipelineState);
ORIGINAL(ID3D12Device,CreateRenderTargetView);
ORIGINAL(ID3D12Device,CreateDepthStencilView);
#undef ORIGINAL

inline HRESULT WINAPI onReset(List* self,ID3D12CommandAllocator* a,PSO* p) {
    auto hr=originalReset(self,a,p);
    if (SUCCEEDED(hr)) emit(Reset,self,Q(p));
    return hr;
}
inline HRESULT WINAPI onClose(List* self) {
    auto hr=originalClose(self);
    if (SUCCEEDED(hr)) emit(Close,self);
    return hr;
}
inline void WINAPI onDrawIndexedInstanced(List* s,UINT n,UINT instances,UINT first,INT base,UINT offset) {
    emit(Indexed,s,n,instances,first,U(base),offset);
    originalDrawIndexedInstanced(s,n,instances,first,base,offset);
}
inline void WINAPI onDrawInstanced(List* s,UINT n,UINT instances,UINT first,UINT offset) {
    emit(Draw,s,n,instances,first,offset);
    originalDrawInstanced(s,n,instances,first,offset);
}
inline void WINAPI onDispatch(List* s,UINT x,UINT y,UINT z) {
    emit(Dispatch,s,x,y,z);
    originalDispatch(s,x,y,z);
}
inline void WINAPI onSetPipelineState(List* s,PSO* p) {
    emit(Pipeline,s,Q(p)); originalSetPipelineState(s,p);
}
inline void WINAPI onIASetIndexBuffer(List* s,const D3D12_INDEX_BUFFER_VIEW* v) {
    if (shared->header.active) emit(Index,s,v?v->BufferLocation:0,v?v->SizeInBytes:0,v?U(v->Format):0);
    originalIASetIndexBuffer(s,v);
}
inline void WINAPI onOMSetRenderTargets(List* s,UINT n,const CPU* r,BOOL contiguous,const CPU* d) {
    if (shared->header.active) emit(Targets,s,n,n&&r?r[0].ptr:0,d?d->ptr:0,contiguous,
        n>1&&r&&!contiguous?r[1].ptr:0,n>2&&r&&!contiguous?r[2].ptr:0);
    if (shared->header.active) recordTargets(s,n,r,contiguous,d);
    originalOMSetRenderTargets(s,n,r,contiguous,d);
}
inline void WINAPI onOMSetStencilRef(List* s,UINT stencil) {
    emit(Stencil,s,stencil); originalOMSetStencilRef(s,stencil);
}
inline void WINAPI onExecuteIndirect(List* s,ID3D12CommandSignature* sig,UINT n,Res* args,UINT64 offset,Res* count,UINT64 index) {
    emit(Indirect,s,Q(sig),n,Q(args),offset,Q(count),index);
    originalExecuteIndirect(s,sig,n,args,offset,count,index);
}
inline void WINAPI onResourceBarrier(List* s,UINT n,const D3D12_RESOURCE_BARRIER* bars) {
    if (shared->header.active) for (UINT i=0;i<n;++i) {
        if (bars[i].Type!=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION) continue;
        const auto& b=bars[i].Transition;
        emit(Transition,s,Q(b.pResource),b.StateBefore,b.StateAfter,b.Subresource,bars[i].Flags);
    }
    originalResourceBarrier(s,n,bars);
}
inline void WINAPI onCopyResource(List* s,Res* dst,Res* src) {
    emit(Copy,s,Q(dst),Q(src)); originalCopyResource(s,dst,src);
}
inline void WINAPI onCopyTextureRegion(List* s,const D3D12_TEXTURE_COPY_LOCATION* dst,UINT x,UINT y,UINT z,
                                       const D3D12_TEXTURE_COPY_LOCATION* src,const D3D12_BOX* box) {
    if (shared->header.active && dst && src) emit(TextureCopy,s,Q(dst->pResource),Q(src->pResource),x,y,z);
    originalCopyTextureRegion(s,dst,x,y,z,src,box);
}
inline void WINAPI onSetComputeRootDescriptorTable(List* s,UINT i,GPU handle) {
    emit(ComputeTable,s,i,handle.ptr); originalSetComputeRootDescriptorTable(s,i,handle);
}
inline void WINAPI onExecuteCommandLists(Queue* q,UINT n,ID3D12CommandList* const* lists) {
    if (shared->header.active) for (UINT i=0;i<n;++i) emit(Submit,q,Q(lists[i]),i,n,GetCurrentThreadId());
    originalExecuteCommandLists(q,n,lists);
}
inline HRESULT WINAPI onCreateGraphicsPipelineState(Device* dev,const D3D12_GRAPHICS_PIPELINE_STATE_DESC* d,REFIID id,void** out) {
    auto hr=originalCreateGraphicsPipelineState(dev,d,id,out);
    if (SUCCEEDED(hr) && out && *out && d) {
        State s{}; s.vs=d->VS; s.ps=d->PS; s.targets=d->NumRenderTargets;
        s.depth=d->DSVFormat; s.depthState(d->DepthStencilState);
        if (s.targets) s.format=d->RTVFormats[0];
        s.save(*out);
    }
    return hr;
}
inline HRESULT WINAPI onCreateComputePipelineState(Device* dev,const D3D12_COMPUTE_PIPELINE_STATE_DESC* d,REFIID id,void** out) {
    auto hr=originalCreateComputePipelineState(dev,d,id,out);
    if (SUCCEEDED(hr) && out && *out && d) { State s{}; s.cs=d->CS; s.save(*out); }
    return hr;
}
inline HRESULT WINAPI onCreatePipelineState(ID3D12Device2* dev,const D3D12_PIPELINE_STATE_STREAM_DESC* d,REFIID id,void** out) {
    auto hr=originalCreatePipelineState(dev,d,id,out);
    if (SUCCEEDED(hr) && out && *out && d) stream(*out,*d);
    return hr;
}
void remember(CPU,Res*);
inline void WINAPI onCreateRenderTargetView(Device* dev,Res* resource,const D3D12_RENDER_TARGET_VIEW_DESC* d,CPU h) {
    originalCreateRenderTargetView(dev,resource,d,h);
    remember(h,resource);
    emit(Rtv,dev,h.ptr,Q(resource));
}
inline void WINAPI onCreateDepthStencilView(Device* dev,Res* resource,const D3D12_DEPTH_STENCIL_VIEW_DESC* d,CPU h) {
    originalCreateDepthStencilView(dev,resource,d,h);
    remember(h,resource);
    emit(Dsv,dev,h.ptr,Q(resource));
}
}
