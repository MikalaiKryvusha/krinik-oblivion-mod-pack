#pragma once
// The world behind the first-person models, drawn by the engine itself.
//
// The engine draws the models into the scene depth first. Nanite then culls and shades nothing behind them. Here the depth
// draws of the models go to a texture of the module. Nanite sees the bare world and shades it with its usual calls.
//   split    keeps the depth of the covered pixels and puts the models into the scene depth, right after Nanite wrote it.
//   restore  keeps the colors of the covered pixels before the engine draws the models over them.
//   forget   takes the covered pixels out of the engine's material depth, so no later Nanite list paints over the models.
// Every pass that reads the scene afterwards finds the values of the original order.
#include "gpu.hpp"
#include "screen.h"
#include "world.h"
#include "models.h"
#include "keep.h"
#include "restore.h"
#include "forget.h"
#include <memory>

namespace ssr {
constexpr UINT minColors=5,maxColors=6,cellSize=8;       // decals write four targets with the same depth
constexpr DXGI_FORMAT cellFormat=DXGI_FORMAT_R16G16B16A16_FLOAT;

// The scene textures as the engine's own views describe them.
struct Layout {
    UINT64 width=0; UINT height=0,colors=0;
    DXGI_FORMAT color[maxColors]{},velocity=DXGI_FORMAT_UNKNOWN,mask=DXGI_FORMAT_UNKNOWN;
    bool operator==(const Layout&) const=default;
    // The shaders exchange floating point colors and one unsigned mask.
    bool supported() const {
        if (!width || colors<minColors || colors>maxColors || mask!=DXGI_FORMAT_R32_UINT || velocity!=DXGI_FORMAT_R16G16B16A16_UNORM) return false;
        for (UINT i=0;i<colors;++i) switch (color[i]) {
        case DXGI_FORMAT_R16G16B16A16_FLOAT: case DXGI_FORMAT_R11G11B10_FLOAT: case DXGI_FORMAT_R10G10B10A2_UNORM:
        case DXGI_FORMAT_R8G8B8A8_UNORM: case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB: case DXGI_FORMAT_B8G8R8A8_UNORM: case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB:
        case DXGI_FORMAT_R16G16B16A16_UNORM: break;
        default: return false;
        }
        return true;
    }
};
// Scene textures of one frame with the states they have between two command lists.
struct Surface { ID3D12Resource* resource=nullptr; State state=D3D12_RESOURCE_STATE_COMMON; };

struct Layer {
    Layout layout;
    // Resting states between the steps: depth writable, colors and the motion of the models render target.
    ComPtr<ID3D12Resource> modelDepth,modelVelocity,worldDepth,color[maxColors];
    CPU modelDepthTarget{},modelVelocityTarget{},worldDepthTarget{},colorTargets[maxColors]{};
    // Whole pictures without the models for the water trace. These and the cells rest readable by compute shaders.
    ComPtr<ID3D12Resource> velocity,previous;
    CPU velocityView{},previousView{};
    std::atomic<UINT64> previousEpoch{0};     // frame that last wrote previous
    ComPtr<ID3D12Resource> cellKinds,cellColor,cellShape,cellLight;
    UINT cellsWide=0,cellsHigh=0;
    static constexpr UINT surfaceNormal=1,surfaceColor=3;     // GBufferA and GBufferC among the color targets
    bool clean=false;                         // submission thread
private:
    friend class HiddenLayers;
    ComPtr<ID3D12DescriptorHeap> targets,depths,views;
    ComPtr<ID3D12PipelineState> keepPass,restorePass;
};

class HiddenLayers {
    static constexpr UINT maxLayers=4;
    ComPtr<ID3D12Device> device;
    ComPtr<ID3D12RootSignature> root;
    ComPtr<ID3D12PipelineState> worldPass,modelPass,forgetPass;
    ComPtr<ID3D12DescriptorHeap> targets,depths;      // views of the engine's textures, rewritten for every step
    std::unique_ptr<Layer> items[maxLayers];
    std::atomic<UINT> ready{0};
    UINT targetStep=0,depthStep=0;

    static CPU at(ID3D12DescriptorHeap* h,UINT i,UINT step) { auto x=h->GetCPUDescriptorHandleForHeapStart(); x.ptr+=SIZE_T(i)*step; return x; }
    bool heap(D3D12_DESCRIPTOR_HEAP_TYPE type,UINT n,ComPtr<ID3D12DescriptorHeap>& out) {
        D3D12_DESCRIPTOR_HEAP_DESC d{}; d.Type=type; d.NumDescriptors=n;
        return SUCCEEDED(device->CreateDescriptorHeap(&d,IID_PPV_ARGS(&out)));
    }
    bool texture(const Layout& l,DXGI_FORMAT format,float clear,ComPtr<ID3D12Resource>& out) {
        const bool depth=format==depthFormat;
        D3D12_RESOURCE_DESC d{};
        d.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D; d.Width=l.width; d.Height=l.height; d.DepthOrArraySize=d.MipLevels=1;
        // The model motion and the first color have 64 bits per pixel each and are never needed at the same time.
        d.Format=depth?DXGI_FORMAT_R32G8X24_TYPELESS:format==l.velocity?DXGI_FORMAT_R16G16B16A16_TYPELESS:format; d.SampleDesc.Count=1;
        d.Flags=depth?D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL:D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
        D3D12_CLEAR_VALUE c{}; c.Format=format; c.DepthStencil.Depth=clear;
        return createTexture(device.Get(),d,depth?D3D12_RESOURCE_STATE_DEPTH_WRITE:D3D12_RESOURCE_STATE_RENDER_TARGET,&c,out);
    }
    bool image(UINT64 width,UINT height,DXGI_FORMAT format,ComPtr<ID3D12Resource>& out) {
        D3D12_RESOURCE_DESC d{};
        d.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D; d.Width=width; d.Height=height; d.DepthOrArraySize=d.MipLevels=1;
        d.Format=format; d.SampleDesc.Count=1; d.Flags=D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
        return createTexture(device.Get(),d,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE,nullptr,out);
    }
    D3D12_GRAPHICS_PIPELINE_STATE_DESC pass(const D3D12_SHADER_BYTECODE& pixel,D3D12_COMPARISON_FUNC test,bool write) const {
        D3D12_GRAPHICS_PIPELINE_STATE_DESC d{};
        d.pRootSignature=root.Get(); d.VS={g_screen,sizeof(g_screen)}; d.PS=pixel;
        d.PrimitiveTopologyType=D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE; d.SampleMask=UINT_MAX; d.SampleDesc.Count=1;
        d.RasterizerState.FillMode=D3D12_FILL_MODE_SOLID; d.RasterizerState.CullMode=D3D12_CULL_MODE_NONE; d.RasterizerState.DepthClipEnable=TRUE;
        for (auto& b:d.BlendState.RenderTarget) b.RenderTargetWriteMask=D3D12_COLOR_WRITE_ENABLE_ALL;
        d.DSVFormat=depthFormat;
        d.DepthStencilState.DepthEnable=TRUE; d.DepthStencilState.DepthFunc=test;
        d.DepthStencilState.DepthWriteMask=write?D3D12_DEPTH_WRITE_MASK_ALL:D3D12_DEPTH_WRITE_MASK_ZERO;
        return d;
    }
    bool create(const D3D12_GRAPHICS_PIPELINE_STATE_DESC& d,ComPtr<ID3D12PipelineState>& out) { return SUCCEEDED(device->CreateGraphicsPipelineState(&d,IID_PPV_ARGS(&out))); }
    static void triangle(ID3D12GraphicsCommandList* list,ID3D12PipelineState* pass,float height) {
        list->SetPipelineState(pass);
        list->SetGraphicsRoot32BitConstants(1,1,&height,0);
        list->DrawInstanced(3,1,0,0);
    }
    void prepare(ID3D12GraphicsCommandList* list,const Layer& l) const {
        list->SetGraphicsRootSignature(root.Get());
        list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        const D3D12_VIEWPORT v{0,0,float(l.layout.width),float(l.layout.height),0,1};
        const D3D12_RECT r{0,0,LONG(l.layout.width),LONG(l.layout.height)};
        list->RSSetViewports(1,&v); list->RSSetScissorRects(1,&r);
    }

public:
    Timing splitCost,restoreCost;

    // Preparation thread.
    bool start(ID3D12Device* d) {
        device=d;
        targetStep=d->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
        depthStep=d->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_DSV);
        D3D12_DESCRIPTOR_RANGE range{D3D12_DESCRIPTOR_RANGE_TYPE_SRV,8,0,0,0};
        D3D12_ROOT_PARAMETER p[2]{};
        p[0].ParameterType=D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE; p[0].DescriptorTable={1,&range}; p[0].ShaderVisibility=D3D12_SHADER_VISIBILITY_PIXEL;
        p[1].ParameterType=D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS; p[1].Constants={0,0,1}; p[1].ShaderVisibility=D3D12_SHADER_VISIBILITY_VERTEX;
        D3D12_ROOT_SIGNATURE_DESC rd{}; rd.NumParameters=2; rd.pParameters=p;
        ComPtr<ID3DBlob> blob;
        if (FAILED(D3D12SerializeRootSignature(&rd,D3D_ROOT_SIGNATURE_VERSION_1,&blob,nullptr)) ||
            FAILED(d->CreateRootSignature(0,blob->GetBufferPointer(),blob->GetBufferSize(),IID_PPV_ARGS(&root)))) return false;
        auto w=pass({g_world,sizeof(g_world)},D3D12_COMPARISON_FUNC_ALWAYS,true);
        auto m=pass({g_models,sizeof(g_models)},D3D12_COMPARISON_FUNC_GREATER,true);
        // Nanite marks the stencil of the world behind a model. The original order leaves zero under it.
        auto& s=m.DepthStencilState;
        s.StencilEnable=TRUE; s.StencilReadMask=s.StencilWriteMask=0xff;
        s.FrontFace=s.BackFace={D3D12_STENCIL_OP_KEEP,D3D12_STENCIL_OP_KEEP,D3D12_STENCIL_OP_REPLACE,D3D12_COMPARISON_FUNC_ALWAYS};
        const auto f=pass({g_forget,sizeof(g_forget)},D3D12_COMPARISON_FUNC_ALWAYS,true);
        return create(w,worldPass) && create(m,modelPass) && create(f,forgetPass) && heap(D3D12_DESCRIPTOR_HEAP_TYPE_RTV,2,targets) && heap(D3D12_DESCRIPTOR_HEAP_TYPE_DSV,1,depths);
    }
    // Entries are published once and never move or change, so readers need no lock.
    Layer* find(const Layout& layout) const {
        for (UINT i=0,n=ready.load(std::memory_order_acquire);i<n;++i) if (items[i]->layout==layout) return items[i].get();
        return nullptr;
    }
    // Preparation thread. A new resolution uses one entry. With a full table the original order stays.
    bool add(const Layout& layout) {
        const UINT free=ready;
        if (!device || free==maxLayers || !layout.supported() || find(layout)) return false;
        auto l=std::make_unique<Layer>();
        l->layout=layout;
        bool ok=texture(layout,depthFormat,0,l->modelDepth) && texture(layout,depthFormat,1,l->worldDepth) &&
                texture(layout,layout.velocity,0,l->modelVelocity) && image(layout.width,layout.height,layout.velocity,l->velocity) &&
                image(layout.width,layout.height,layout.color[0],l->previous) &&
                heap(D3D12_DESCRIPTOR_HEAP_TYPE_RTV,layout.colors+1,l->targets) && heap(D3D12_DESCRIPTOR_HEAP_TYPE_DSV,2,l->depths) &&
                heap(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV,2,l->views);
        l->cellsWide=UINT(layout.width+cellSize-1)/cellSize; l->cellsHigh=(layout.height+cellSize-1)/cellSize;
        ok=ok && image(l->cellsWide,l->cellsHigh,DXGI_FORMAT_R32_UINT,l->cellKinds);
        for (auto t:{std::addressof(l->cellColor),std::addressof(l->cellShape),std::addressof(l->cellLight)}) ok=ok && image(l->cellsWide,l->cellsHigh,cellFormat,*t);
        if (ok && layout.color[0]==DXGI_FORMAT_R16G16B16A16_FLOAT) l->color[0]=l->modelVelocity;
        for (UINT i=0;ok && i<layout.colors;++i) if (!l->color[i]) ok=texture(layout,layout.color[i],0,l->color[i]);
        if (!ok) return false;
        D3D12_DEPTH_STENCIL_VIEW_DESC dv{}; dv.Format=depthFormat; dv.ViewDimension=D3D12_DSV_DIMENSION_TEXTURE2D;
        rawDepthView(device.Get(),l->modelDepth.Get(),&dv,l->modelDepthTarget=at(l->depths.Get(),0,depthStep));
        rawDepthView(device.Get(),l->worldDepth.Get(),&dv,l->worldDepthTarget=at(l->depths.Get(),1,depthStep));
        D3D12_RENDER_TARGET_VIEW_DESC tv{}; tv.ViewDimension=D3D12_RTV_DIMENSION_TEXTURE2D; tv.Format=layout.velocity;
        rawTargetView(device.Get(),l->modelVelocity.Get(),&tv,l->modelVelocityTarget=at(l->targets.Get(),layout.colors,targetStep));
        // The engine's pipelines name a format for every target, so Direct3D 12 allows no null view here. Only the normal
        // and the surface color are read later.
        for (UINT i=0;i<layout.colors;++i) { tv.Format=layout.color[i]; rawTargetView(device.Get(),l->color[i].Get(),&tv,l->colorTargets[i]=at(l->targets.Get(),i,targetStep)); }
        D3D12_SHADER_RESOURCE_VIEW_DESC sd{}; sd.ViewDimension=D3D12_SRV_DIMENSION_TEXTURE2D; sd.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING; sd.Texture2D.MipLevels=1;
        const UINT viewStep=device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        sd.Format=layout.velocity; rawShaderView(device.Get(),l->velocity.Get(),&sd,l->velocityView=at(l->views.Get(),0,viewStep));
        sd.Format=layout.color[0]; rawShaderView(device.Get(),l->previous.Get(),&sd,l->previousView=at(l->views.Get(),1,viewStep));
        auto k=pass({g_keep,sizeof(g_keep)},D3D12_COMPARISON_FUNC_GREATER,false);
        k.NumRenderTargets=layout.colors;
        for (UINT i=0;i<layout.colors;++i) k.RTVFormats[i]=layout.color[i];
        auto r=pass({g_restore,sizeof(g_restore)},D3D12_COMPARISON_FUNC_GREATER,false);
        r.NumRenderTargets=2; r.RTVFormats[0]=layout.velocity; r.RTVFormats[1]=layout.mask;
        if (!create(k,l->keepPass) || !create(r,l->restorePass)) return false;
        items[free]=std::move(l);
        ready.store(free+1,std::memory_order_release);
        return true;
    }

    // Submission thread, once per layer before its first use.
    void clear(ID3D12GraphicsCommandList* list,Layer& l) {
        const float zero[4]{};
        list->ClearDepthStencilView(l.modelDepthTarget,D3D12_CLEAR_FLAG_DEPTH|D3D12_CLEAR_FLAG_STENCIL,0,0,0,nullptr);
        list->ClearDepthStencilView(l.worldDepthTarget,D3D12_CLEAR_FLAG_DEPTH|D3D12_CLEAR_FLAG_STENCIL,1,0,0,nullptr);
        list->ClearRenderTargetView(l.modelVelocityTarget,zero,0,nullptr);
        for (UINT i=0;i<l.layout.colors;++i) list->ClearRenderTargetView(l.colorTargets[i],zero,0,nullptr);
        l.clean=true;
    }
    void split(const Lists::Work& w,Layer& l,const Surface& depth,State stencil) {
        auto list=w.list;
        Barriers b;
        lists.read(w,0,depth.resource,depthRead); lists.read(w,1,l.modelDepth.Get(),depthRead);
        b.add(depth.resource,0,depth.state,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        b.add(l.modelDepth.Get(),0,D3D12_RESOURCE_STATE_DEPTH_WRITE,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        b.put(list);
        prepare(list,l);
        list->SetGraphicsRootDescriptorTable(0,lists.gpu(w));
        list->ClearDepthStencilView(l.worldDepthTarget,D3D12_CLEAR_FLAG_DEPTH|D3D12_CLEAR_FLAG_STENCIL,1,0,0,nullptr);
        list->OMSetRenderTargets(0,nullptr,FALSE,&l.worldDepthTarget);
        triangle(list,worldPass.Get(),0);
        b.add(depth.resource,0,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,D3D12_RESOURCE_STATE_DEPTH_WRITE);
        b.add(depth.resource,1,stencil,D3D12_RESOURCE_STATE_DEPTH_WRITE);
        b.put(list);
        D3D12_DEPTH_STENCIL_VIEW_DESC dv{}; dv.Format=depthFormat; dv.ViewDimension=D3D12_DSV_DIMENSION_TEXTURE2D;
        const CPU target=at(depths.Get(),0,depthStep);
        rawDepthView(device.Get(),depth.resource,&dv,target);
        list->OMSetRenderTargets(0,nullptr,FALSE,&target);
        list->OMSetStencilRef(0);
        triangle(list,modelPass.Get(),0);
        b.add(depth.resource,0,D3D12_RESOURCE_STATE_DEPTH_WRITE,depth.state);
        b.add(depth.resource,1,D3D12_RESOURCE_STATE_DEPTH_WRITE,stencil);
        b.add(l.modelDepth.Get(),0,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,D3D12_RESOURCE_STATE_DEPTH_WRITE);
        b.put(list);
        list->ClearDepthStencilView(l.modelDepthTarget,D3D12_CLEAR_FLAG_DEPTH,0,0,0,nullptr);
    }
    void forget(const Lists::Work& w,Layer& l,const Surface& material) {
        auto list=w.list;
        const auto read=D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,write=D3D12_RESOURCE_STATE_DEPTH_WRITE;
        Barriers b;
        lists.read(w,0,l.worldDepth.Get(),depthRead);
        b.add(l.worldDepth.Get(),0,write,read); b.add(material.resource,all,material.state,write); b.put(list);
        prepare(list,l);
        list->SetGraphicsRootDescriptorTable(0,lists.gpu(w));
        D3D12_DEPTH_STENCIL_VIEW_DESC dv{}; dv.Format=depthFormat; dv.ViewDimension=D3D12_DSV_DIMENSION_TEXTURE2D;
        const CPU target=at(depths.Get(),0,depthStep);
        rawDepthView(device.Get(),material.resource,&dv,target);
        list->OMSetRenderTargets(0,nullptr,FALSE,&target);
        triangle(list,forgetPass.Get(),0);
        b.add(l.worldDepth.Get(),0,read,write); b.add(material.resource,all,write,material.state); b.put(list);
    }
    // The transitions also separate the engine's Nanite lists from its model lists inside one submission.
    // shaded: the covered pixels hold the finished surface of the world. Otherwise the layer keeps that of the last frame.
    void restore(const Lists::Work& w,Layer& l,const Surface* color,const Surface& velocity,const Surface& mask,bool shaded) {
        auto list=w.list;
        const auto read=D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,write=D3D12_RESOURCE_STATE_RENDER_TARGET;
        const UINT n=l.layout.colors;
        const auto copyFrom=D3D12_RESOURCE_STATE_COPY_SOURCE,copyTo=D3D12_RESOURCE_STATE_COPY_DEST,rest=D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
        Barriers b;
        // Every color goes through a transition. It separates the Nanite lists from the model lists.
        for (UINT i=0;i<n;++i) { lists.read(w,i,color[i].resource,l.layout.color[i]); b.add(color[i].resource,all,color[i].state,read); }
        b.add(velocity.resource,all,velocity.state,copyFrom); b.add(l.velocity.Get(),all,rest,copyTo);
        b.put(list);
        list->CopyResource(l.velocity.Get(),velocity.resource);               // the motion of the world, complete at this point
        // The shader names eight inputs. The unused ones read zero.
        for (UINT i=n;i<8;++i) lists.read(w,i,nullptr,DXGI_FORMAT_R8G8B8A8_UNORM);
        prepare(list,l);
        const float front=.99999f;            // passes everywhere except where the world depth is 1
        b.add(velocity.resource,all,copyFrom,write); b.add(l.velocity.Get(),all,copyTo,rest);
        b.add(mask.resource,all,mask.state,write);
        b.add(l.modelVelocity.Get(),all,write,read);
        b.put(list);
        lists.read(w,8,l.modelVelocity.Get(),l.layout.velocity);
        list->SetGraphicsRootDescriptorTable(0,lists.gpu(w,8));
        const CPU to[2]={at(targets.Get(),0,targetStep),at(targets.Get(),1,targetStep)};
        D3D12_RENDER_TARGET_VIEW_DESC tv{}; tv.ViewDimension=D3D12_RTV_DIMENSION_TEXTURE2D;
        tv.Format=l.layout.velocity; rawTargetView(device.Get(),velocity.resource,&tv,to[0]);
        tv.Format=l.layout.mask; rawTargetView(device.Get(),mask.resource,&tv,to[1]);
        list->OMSetRenderTargets(2,to,FALSE,&l.worldDepthTarget);
        triangle(list,l.restorePass.Get(),front);
        b.add(velocity.resource,all,write,velocity.state);
        b.add(mask.resource,all,write,mask.state);
        b.add(l.modelVelocity.Get(),all,read,write);                         // free from here on, the first color may use it
        b.put(list);
        if (shaded) {
            list->SetGraphicsRootDescriptorTable(0,lists.gpu(w));
            list->OMSetRenderTargets(n,l.colorTargets,FALSE,&l.worldDepthTarget);
            triangle(list,l.keepPass.Get(),front);
        }
        for (UINT i=0;i<n;++i) b.add(color[i].resource,all,read,color[i].state);
        b.put(list);
    }
};
inline HiddenLayers layers;
}
