#pragma once
#include "capture.hpp"
#include <d3d12.h>
#include <cstring>

namespace kt {
// Record the DXBC identifier already present in the container. Never retain a driver-owned blob.
inline void shader(void* pso,U stage,const D3D12_SHADER_BYTECODE& code) noexcept {
    if (!code.pShaderBytecode || code.BytecodeLength<32) return;
    auto p=static_cast<const unsigned char*>(code.pShaderBytecode);
    if (std::memcmp(p,"DXBC",4)!=0) return;
    Q id[2];
    std::memcpy(id,p+4,sizeof(id));
    emit(Shader,pso,stage,id[0],id[1],code.BytecodeLength);
}

struct State {
    D3D12_SHADER_BYTECODE vs{},ps{},cs{};
    U targets{},depth{},write{},test{},format{},stencil{};
    template<typename D> void depthState(const D& d) {
        write=U(d.DepthWriteMask); test=U(d.DepthEnable); stencil=U(d.StencilEnable);
    }
    void save(void* pso) const {
        emit(PipelineInfo,pso,targets,depth,write,test,format,stencil);
        shader(pso,1,vs); shader(pso,2,ps); shader(pso,6,cs);
    }
};

// D3D12 streams contain pointer-aligned tag/value pairs, with natural alignment inside each pair.
template<typename T> struct Pair { U tag; T value; };
template<typename T> constexpr size_t stride=(sizeof(Pair<T>)+7u)&~size_t(7u);
static_assert(stride<UINT> == 8 && stride<D3D12_SHADER_BYTECODE> == 24 && stride<DXGI_SAMPLE_DESC> == 16);
template<typename T> inline bool take(const unsigned char*& p,size_t& n,T& out) {
    if (n<stride<T>) return false;
    std::memcpy(&out,p+offsetof(Pair<T>,value),sizeof(T));
    p+=stride<T>; n-=stride<T>; return true;
}
template<typename T> inline bool skip(const unsigned char*& p,size_t& n) {
    if (n<stride<T>) return false;
    p+=stride<T>; n-=stride<T>; return true;
}

inline void stream(void* pso,const D3D12_PIPELINE_STATE_STREAM_DESC& desc) {
    auto p=static_cast<const unsigned char*>(desc.pPipelineStateSubobjectStream);
    size_t n=desc.SizeInBytes;
    State state{};
    while (n>=sizeof(U)) {
        U tag; std::memcpy(&tag,p,sizeof(tag));
        bool ok=false;
        switch (tag) {
        case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_ROOT_SIGNATURE: ok=skip<void*>(p,n); break;
        case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_VS: ok=take(p,n,state.vs); break;
        case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_PS: ok=take(p,n,state.ps); break;
        case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_CS: ok=take(p,n,state.cs); break;
        case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_DS:
        case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_HS:
        case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_GS:
        case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_AS:
        case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_MS: ok=skip<D3D12_SHADER_BYTECODE>(p,n); break;
        case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_STREAM_OUTPUT: ok=skip<D3D12_STREAM_OUTPUT_DESC>(p,n); break;
        case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_BLEND: ok=skip<D3D12_BLEND_DESC>(p,n); break;
        case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_RASTERIZER: ok=skip<D3D12_RASTERIZER_DESC>(p,n); break;
        case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_DEPTH_STENCIL: {
            D3D12_DEPTH_STENCIL_DESC ds{}; ok=take(p,n,ds); state.depthState(ds); break;
        }
        case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_DEPTH_STENCIL1: {
            D3D12_DEPTH_STENCIL_DESC1 ds{}; ok=take(p,n,ds); state.depthState(ds); break;
        }
        case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_INPUT_LAYOUT: ok=skip<D3D12_INPUT_LAYOUT_DESC>(p,n); break;
        case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_RENDER_TARGET_FORMATS: {
            D3D12_RT_FORMAT_ARRAY rt{}; ok=take(p,n,rt);
            state.targets=rt.NumRenderTargets; if (state.targets) state.format=rt.RTFormats[0]; break;
        }
        case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_DEPTH_STENCIL_FORMAT: ok=take(p,n,state.depth); break;
        case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_SAMPLE_DESC: ok=skip<DXGI_SAMPLE_DESC>(p,n); break;
        case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_CACHED_PSO: ok=skip<D3D12_CACHED_PIPELINE_STATE>(p,n); break;
        case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_VIEW_INSTANCING: ok=skip<D3D12_VIEW_INSTANCING_DESC>(p,n); break;
        case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_SAMPLE_MASK:
        case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_IB_STRIP_CUT_VALUE:
        case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_PRIMITIVE_TOPOLOGY:
        case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_NODE_MASK:
        case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_FLAGS: ok=skip<U>(p,n); break;
        }
        if (!ok) { emit(UnknownStream,pso,tag,n); return; }
    }
    if (n) emit(UnknownStream,pso,~0u,n);
    else state.save(pso);
}
}
