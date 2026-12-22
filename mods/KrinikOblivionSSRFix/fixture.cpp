// Offscreen stand. One small frame in the order of the game: depth, Nanite with culling, custom depth, colors, water trace.
// Every visible texture must be bit for bit equal to the same frame without the module. The hidden layer must be equal to
// a frame that never had the models. The light on the hidden world is compared with that frame too, within a tolerance.
// Any validation error fails the run.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <functional>
#include <memory>
#include <string>
#include <vector>
#include <d3d12.h>
#include <d3d12sdklayers.h>
#include <dxgi1_4.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#pragma warning(disable:4324)                  // pipeline streams are padded on purpose
using Microsoft::WRL::ComPtr;
#define CHECK(expr) do { HRESULT status=(expr); if(FAILED(status)){printf("error line %d hr=%lx\n",__LINE__,status);exit(2);} } while(false)

using List=ID3D12GraphicsCommandList;
using CPU=D3D12_CPU_DESCRIPTOR_HANDLE;
using State=D3D12_RESOURCE_STATES;
constexpr UINT mark=243,slots=24,nearSlots=15,colorCount=5;    // tables of the two water traces
constexpr State RT=D3D12_RESOURCE_STATE_RENDER_TARGET,DW=D3D12_RESOURCE_STATE_DEPTH_WRITE,CS=D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE,PS=D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,
    UA=D3D12_RESOURCE_STATE_UNORDERED_ACCESS,SRC=D3D12_RESOURCE_STATE_COPY_SOURCE,DR=D3D12_RESOURCE_STATE_DEPTH_READ,SR=CS|PS,DS=DR|CS,DA=DR|CS|PS;
constexpr UINT every=D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
constexpr DXGI_FORMAT depthFormat=DXGI_FORMAT_D32_FLOAT_S8X24_UINT;
constexpr DXGI_FORMAT colorFormat[colorCount]={DXGI_FORMAT_R16G16B16A16_FLOAT,DXGI_FORMAT_R10G10B10A2_UNORM,DXGI_FORMAT_B8G8R8A8_UNORM,DXGI_FORMAT_R8G8B8A8_UNORM_SRGB,DXGI_FORMAT_R8G8B8A8_UNORM};

static ComPtr<ID3D12Device> dev;
static ComPtr<ID3D12CommandQueue> queue;
static ComPtr<ID3D12Fence> fence;
static ComPtr<ID3D12RootSignature> root;
static ComPtr<ID3D12DescriptorHeap> visible;
static ComPtr<ID3D12Resource> indices;
static UINT viewStep,targetStep,depthStep,table=0;
static UINT64 step=0;
static HANDLE done;
static int failures=0;
static UINT(*hiddenLayer)(ID3D12Resource**,ID3D12Resource**);
static void(*counters)(UINT64*);
// frames, ordered, models, hidden, broken, guessed, traces, replaced, unresolved, mismatched, waits, pending, far traces, far replaced, late, torn
static std::vector<UINT64> count() { std::vector<UINT64> n(16); counters(n.data()); return n; }

struct Passes { ComPtr<ID3D12PipelineState> land,moving,marked,visibility,cull,emit,emitLate,stencil,material,color,sky,nanite,naniteMoving,copyDepth,water,lit,decal,trace,distant,other; } pass;

static CPU at(ID3D12DescriptorHeap* h,UINT i,UINT s) { auto x=h->GetCPUDescriptorHandleForHeapStart(); x.ptr+=SIZE_T(i)*s; return x; }
static void wait() { CHECK(queue->Signal(fence.Get(),++step)); CHECK(fence->SetEventOnCompletion(step,done)); if(WaitForSingleObject(done,10000)!=WAIT_OBJECT_0){puts("GPU timeout");exit(4);} }
static ComPtr<ID3D12DescriptorHeap> heap(D3D12_DESCRIPTOR_HEAP_TYPE type,UINT n,bool shader=false) {
    D3D12_DESCRIPTOR_HEAP_DESC d{}; d.Type=type; d.NumDescriptors=n; d.Flags=shader?D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE:D3D12_DESCRIPTOR_HEAP_FLAG_NONE;
    ComPtr<ID3D12DescriptorHeap> h; CHECK(dev->CreateDescriptorHeap(&d,IID_PPV_ARGS(&h))); return h;
}
static ComPtr<ID3D12Resource> texture(UINT w,UINT h,UINT mips,DXGI_FORMAT f,D3D12_RESOURCE_FLAGS flags,State state) {
    D3D12_HEAP_PROPERTIES p{}; p.Type=D3D12_HEAP_TYPE_DEFAULT;
    D3D12_RESOURCE_DESC d{}; d.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D; d.Width=w; d.Height=h; d.DepthOrArraySize=1; d.MipLevels=UINT16(mips); d.Format=f; d.SampleDesc.Count=1; d.Flags=flags;
    D3D12_CLEAR_VALUE c{}; c.Format=(flags&D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL)?(f==DXGI_FORMAT_R32G8X24_TYPELESS?depthFormat:DXGI_FORMAT_D32_FLOAT):f;
    ComPtr<ID3D12Resource> r; CHECK(dev->CreateCommittedResource(&p,D3D12_HEAP_FLAG_NONE,&d,state,(flags&(D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL|D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET))?&c:nullptr,IID_PPV_ARGS(&r)));
    return r;
}
static ComPtr<ID3D12Resource> buffer(UINT64 size,D3D12_HEAP_TYPE type,D3D12_RESOURCE_FLAGS flags,State state) {
    D3D12_HEAP_PROPERTIES p{}; p.Type=type;
    D3D12_RESOURCE_DESC d{}; d.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER; d.Width=size; d.Height=1; d.DepthOrArraySize=d.MipLevels=1; d.SampleDesc.Count=1; d.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR; d.Flags=flags;
    ComPtr<ID3D12Resource> r; CHECK(dev->CreateCommittedResource(&p,D3D12_HEAP_FLAG_NONE,&d,state,nullptr,IID_PPV_ARGS(&r))); return r;
}
static void barrier(List* l,ID3D12Resource* r,State a,State b,UINT sub=every) {
    D3D12_RESOURCE_BARRIER x{}; x.Type=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION; x.Transition={r,sub,a,b}; l->ResourceBarrier(1,&x);
}
struct Recorder {
    ComPtr<ID3D12CommandAllocator> alloc; ComPtr<List> list;
    Recorder() {
        CHECK(dev->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,IID_PPV_ARGS(&alloc)));
        CHECK(dev->CreateCommandList(0,D3D12_COMMAND_LIST_TYPE_DIRECT,alloc.Get(),nullptr,IID_PPV_ARGS(&list))); CHECK(list->Close());
    }
};

// A tilted rectangle. id selects its colors. slice is its part of the index buffer.
struct Box { float x0,y0,x1,y1,z,zx,zy; UINT id,slice; float motion=0; };
struct World { std::vector<Box> land,nanite,moving,models; bool marked=true,water=true; };
struct Constants { float rect[4],depth[3],id,size[2],motion[2]; };

struct Scene {
    UINT w,h,pw,ph,mips,frame=0;
    // depth[2], water, custom, material | visibility source and result | color, velocity, mask
    ComPtr<ID3D12Resource> depth[2],water,custom,material,source,sourceDepth,vis,between,decal[4],color[colorCount],velocity,mask,pyramid,furthest,history,out;
    ComPtr<ID3D12DescriptorHeap> views,targets,depths;
    UINT total=0,farAt=0,written=0; std::vector<UINT> offset;  // depth and pyramid, motion and color of the trace, then the far trace
    enum { vDepth0,vDepth1,vWater,vVis,vMask,vSource,vPyramid,vNone,vHistory,vVelocity,vAlbedo,vOut,vVisOut,vFurthest };
    Scene(UINT w_,UINT h_,UINT pw_,UINT ph_,UINT mips_):w(w_),h(h_),pw(pw_),ph(ph_),mips(mips_) {
        const auto D=D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL,R=D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET,U=D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
        for (auto* t:{depth,depth+1,std::addressof(water),std::addressof(custom),std::addressof(material)}) *t=texture(w,h,1,DXGI_FORMAT_R32G8X24_TYPELESS,D,DA);
        sourceDepth=texture(w,h,1,DXGI_FORMAT_R32_TYPELESS,D,DW); between=texture(w,h,1,DXGI_FORMAT_R32G8X24_TYPELESS,D3D12_RESOURCE_FLAG_NONE,D3D12_RESOURCE_STATE_COPY_DEST);
        source=texture(w,h,1,DXGI_FORMAT_R32G32_FLOAT,R,RT); vis=texture(w,h,1,DXGI_FORMAT_R32G32_FLOAT,U,UA);
        for (UINT i=0;i<colorCount;++i) color[i]=texture(w,h,1,colorFormat[i],R,SR);
        for (auto& d:decal) d=texture(w,h,1,DXGI_FORMAT_R8G8B8A8_UNORM,R,RT);
        history=texture(w,h,1,colorFormat[0],R,SR); velocity=texture(w,h,1,DXGI_FORMAT_R16G16B16A16_UNORM,R,CS); mask=texture(w,h,1,DXGI_FORMAT_R32_UINT,R,SR);
        pyramid=texture(pw,ph,mips,DXGI_FORMAT_R16_FLOAT,U,CS); furthest=texture(pw,ph,mips,DXGI_FORMAT_R16_FLOAT,U,CS);
        total=w*h; offset.push_back(0); for (UINT m=0;m<mips;++m) { offset.push_back(total); total+=std::max(pw>>m,1u)*std::max(ph>>m,1u); }
        farAt=total+2*w*h; written=farAt+pw*ph+3*w*h; out=buffer(UINT64(written)*4,D3D12_HEAP_TYPE_DEFAULT,U,UA);
        views=heap(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV,16); targets=heap(D3D12_DESCRIPTOR_HEAP_TYPE_RTV,12); depths=heap(D3D12_DESCRIPTOR_HEAP_TYPE_DSV,6);
        D3D12_DEPTH_STENCIL_VIEW_DESC dv{}; dv.Format=depthFormat; dv.ViewDimension=D3D12_DSV_DIMENSION_TEXTURE2D;
        ID3D12Resource* ds[]={depth[0].Get(),depth[1].Get(),water.Get(),custom.Get(),material.Get()};
        for (UINT i=0;i<5;++i) dev->CreateDepthStencilView(ds[i],&dv,dsv(i));
        dv.Format=DXGI_FORMAT_D32_FLOAT; dev->CreateDepthStencilView(sourceDepth.Get(),&dv,dsv(5));
        for (UINT i=0;i<colorCount;++i) dev->CreateRenderTargetView(color[i].Get(),nullptr,rtv(i));
        dev->CreateRenderTargetView(velocity.Get(),nullptr,rtv(5)); dev->CreateRenderTargetView(mask.Get(),nullptr,rtv(6)); dev->CreateRenderTargetView(source.Get(),nullptr,rtv(7)); for (UINT i=0;i<4;++i) dev->CreateRenderTargetView(decal[i].Get(),nullptr,rtv(8+i));
        read_view(vDepth0,depth[0].Get(),DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS); read_view(vDepth1,depth[1].Get(),DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS);
        read_view(vWater,water.Get(),DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS); read_view(vVis,vis.Get(),DXGI_FORMAT_R32G32_FLOAT); read_view(vMask,mask.Get(),DXGI_FORMAT_R32_UINT);
        read_view(vSource,source.Get(),DXGI_FORMAT_R32G32_FLOAT); read_view(vPyramid,pyramid.Get(),DXGI_FORMAT_R16_FLOAT,mips); read_view(vFurthest,furthest.Get(),DXGI_FORMAT_R16_FLOAT,mips); read_view(vNone,nullptr,DXGI_FORMAT_R32_FLOAT); read_view(vHistory,history.Get(),colorFormat[0]); read_view(vVelocity,velocity.Get(),DXGI_FORMAT_R16G16B16A16_UNORM); read_view(vAlbedo,color[3].Get(),colorFormat[3]);
        D3D12_UNORDERED_ACCESS_VIEW_DESC u{}; u.ViewDimension=D3D12_UAV_DIMENSION_BUFFER; u.Buffer.NumElements=written; u.Buffer.StructureByteStride=4;
        dev->CreateUnorderedAccessView(out.Get(),nullptr,&u,view(vOut)); dev->CreateUnorderedAccessView(vis.Get(),nullptr,nullptr,view(vVisOut));
    }
    CPU view(UINT i) const { return at(views.Get(),i,viewStep); }
    CPU rtv(UINT i) const { return at(targets.Get(),i,targetStep); }
    CPU dsv(UINT i) const { return at(depths.Get(),i,depthStep); }
    void read_view(UINT i,ID3D12Resource* r,DXGI_FORMAT f,UINT levels=1) {
        D3D12_SHADER_RESOURCE_VIEW_DESC s{}; s.Format=f; s.ViewDimension=D3D12_SRV_DIMENSION_TEXTURE2D; s.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING; s.Texture2D.MipLevels=levels;
        dev->CreateShaderResourceView(r,&s,view(i));
    }
};

// The engine's order: pipeline, one copy of the whole table, table. The copy is as long as the table of the shader.
static void bind(List* l,Scene& s,ID3D12PipelineState* p,std::initializer_list<UINT> inputs,int output=-1,UINT size=nearSlots) {
    ID3D12DescriptorHeap* heaps[]={visible.Get()}; l->SetDescriptorHeaps(1,heaps);
    l->SetPipelineState(p);
    const bool compute=output>=0;
    if (compute) l->SetComputeRootSignature(root.Get()); else l->SetGraphicsRootSignature(root.Get());
    CPU from[slots]; std::fill_n(from,slots,s.view(Scene::vNone));
    UINT n=0; for (UINT i:inputs) from[n++]=s.view(i);
    table=(table+32)%4000;
    auto to=at(visible.Get(),table,viewStep);
    dev->CopyDescriptors(1,&to,&size,size,from,nullptr,D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    auto g=visible->GetGPUDescriptorHandleForHeapStart(); g.ptr+=UINT64(table)*viewStep;
    if (compute) {
        dev->CopyDescriptorsSimple(1,at(visible.Get(),table+slots,viewStep),s.view(UINT(output)),D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        l->SetComputeRootDescriptorTable(0,g); g.ptr+=UINT64(slots)*viewStep; l->SetComputeRootDescriptorTable(1,g);
    } else l->SetGraphicsRootDescriptorTable(0,g);
}
static void start(List* l,Scene& s) {
    l->SetGraphicsRootSignature(root.Get()); l->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    D3D12_VIEWPORT v{0,0,float(s.w),float(s.h),0,1}; D3D12_RECT r{0,0,LONG(s.w),LONG(s.h)}; l->RSSetViewports(1,&v); l->RSSetScissorRects(1,&r);
    D3D12_INDEX_BUFFER_VIEW i{indices->GetGPUVirtualAddress(),6*64*4,DXGI_FORMAT_R32_UINT}; l->IASetIndexBuffer(&i);
}
static void draw(List* l,Scene& s,const Box& b) {
    Constants c{{b.x0,b.y0,b.x1,b.y1},{b.z,b.zx,b.zy},float(b.id),{float(s.w),float(s.h)},{b.motion,b.motion*.5f}};
    l->SetGraphicsRoot32BitConstants(2,sizeof(c)/4,&c,0);
    l->DrawIndexedInstanced(6,1,b.slice*6,0,0);
}
static void whole(List* l,Scene& s,float z=0,float id=0) { Box b{0,0,float(s.w),float(s.h),z,0,0,UINT(id),63}; draw(l,s,b); }

enum Step { sPrologue,sLand,sMoving,sCull,sEmit,sCustom,sBetween,sDecals,sBegin,sColor,sMask,sNanite,sNaniteMoving,sEndMotion,sSky,sEndStencil,sWater,sLight,sTrace,sFinish,sCount };
struct Shape {
    std::vector<std::vector<int>> calls{{sPrologue,sLand,sMoving,sCull,sEmit,sCustom,sBetween},{sDecals},{sBegin,sColor,sMask,sNanite,sNaniteMoving,sEndMotion,sSky,sEndStencil,sWater},{sLight,sTrace,sFinish}};
    std::vector<int> recorded{};              // order of recording, submission order when empty
    bool clearInColor=false,otherTrace=false,opaqueTrace=false,opaqueFar=false,noNanite=false,noMoving=false;
    bool ahead=false;                         // two frames, the second one is recorded before the first one is submitted
};
struct Shot { std::vector<std::string> names; std::vector<std::vector<unsigned char>> data; std::vector<UINT> size; std::vector<float> trace; bool hidden=false;
    const float* floats(const char* n) const { for (size_t i=0;i<names.size();++i) if (names[i]==n) return reinterpret_cast<const float*>(data[i].data()); return nullptr; } };

static void record(int what,List* l,Scene& s,const World& w,const Shape& o) {
    const UINT now=s.frame&1; auto depth=s.depth[now].Get(); const CPU target=s.dsv(now); const float zero[4]{};
    CPU colors[6]; for (UINT i=0;i<colorCount;++i) colors[i]=s.rtv(i);
    start(l,s);
    switch (what) {
    case sPrologue: {
        barrier(l,depth,DA,DW,0); barrier(l,depth,DA,DW,1); barrier(l,s.velocity.Get(),CS,RT); barrier(l,s.mask.Get(),SR,RT); barrier(l,s.material.Get(),DA,DW);
        l->ClearDepthStencilView(target,D3D12_CLEAR_FLAG_DEPTH|D3D12_CLEAR_FLAG_STENCIL,0,0,0,nullptr); l->ClearRenderTargetView(s.rtv(5),zero,0,nullptr); l->ClearRenderTargetView(s.rtv(6),zero,0,nullptr);
        // Visibility of the Nanite objects before culling.
        const CPU t=s.rtv(7),d=s.dsv(5); l->ClearRenderTargetView(t,zero,0,nullptr); l->ClearDepthStencilView(d,D3D12_CLEAR_FLAG_DEPTH,0,0,0,nullptr);
        l->SetPipelineState(pass.visibility.Get()); l->OMSetRenderTargets(1,&t,FALSE,&d); for (auto& b:w.nanite) draw(l,s,b);
        break; }
    case sLand: l->SetPipelineState(pass.land.Get()); l->OMSetRenderTargets(0,nullptr,FALSE,&target); for (auto& b:w.land) draw(l,s,b); break;
    case sMoving: {
        l->SetPipelineState(pass.moving.Get()); const CPU t=s.rtv(5); l->OMSetRenderTargets(1,&t,FALSE,&target);
        for (size_t i=0;i<std::max(w.moving.size(),w.models.size());++i) { if (i<w.models.size()) draw(l,s,w.models[i]); if (i<w.moving.size()) draw(l,s,w.moving[i]); }
        break; }
    case sCull:
        barrier(l,depth,DW,DS,0); barrier(l,s.source.Get(),RT,CS);
        bind(l,s,pass.cull.Get(),{Scene::vSource,now},Scene::vVisOut); { UINT c[2]={s.w,s.h}; l->SetComputeRoot32BitConstants(2,2,c,0); } l->Dispatch((s.w+7)/8,(s.h+7)/8,1);
        barrier(l,s.vis.Get(),UA,SR); barrier(l,s.source.Get(),CS,RT);
        break;
    case sEmit: {
        barrier(l,depth,DS,DW,0);
        if (!o.noNanite) {
            const CPU t[2]={s.rtv(6),s.rtv(5)};
            bind(l,s,pass.emit.Get(),{Scene::vVis}); l->OMSetRenderTargets(2,t,FALSE,&target); whole(l,s);
        }
        barrier(l,s.mask.Get(),RT,SR);
        bind(l,s,pass.stencil.Get(),{Scene::vMask}); l->OMSetRenderTargets(0,nullptr,FALSE,&target); l->OMSetStencilRef(4); whole(l,s);
        barrier(l,depth,DW,DS,0);
        const CPU m=s.dsv(4); l->ClearDepthStencilView(m,D3D12_CLEAR_FLAG_DEPTH|D3D12_CLEAR_FLAG_STENCIL,0,0,0,nullptr);
        bind(l,s,pass.material.Get(),{Scene::vMask}); l->OMSetRenderTargets(0,nullptr,FALSE,&m); whole(l,s);
        barrier(l,s.vis.Get(),SR,UA);
        break; }
    case sCustom: {
        barrier(l,s.custom.Get(),DA,DW); const CPU c=s.dsv(3); l->ClearDepthStencilView(c,D3D12_CLEAR_FLAG_DEPTH|D3D12_CLEAR_FLAG_STENCIL,0,0,0,nullptr);
        l->SetPipelineState(pass.marked.Get()); l->OMSetStencilRef(w.marked?mark:0); l->OMSetRenderTargets(0,nullptr,FALSE,&c); for (auto& b:w.models) draw(l,s,b);
        l->OMSetStencilRef(0); for (auto& b:w.moving) draw(l,s,b);             // the game's own marked objects
        barrier(l,s.custom.Get(),DW,DA);
        break; }
    // Decals, occlusion queries and the depth pyramid read the scene here.
    case sBetween:
        barrier(l,depth,DS,SRC,0); barrier(l,depth,DW,SRC,1); l->CopyResource(s.between.Get(),depth);
        barrier(l,depth,SRC,DS,0); barrier(l,depth,SRC,DW,1);
        break;
    // Four targets, the scene depth and nothing but draws. This is no color pass.
    case sDecals: {
        CPU t[4]; for (UINT i=0;i<4;++i) t[i]=s.rtv(8+i);
        l->SetPipelineState(pass.decal.Get()); l->OMSetRenderTargets(4,t,FALSE,&target); { Box b{30,60,150,110,.01f,0,0,50,42}; draw(l,s,b); }
        break; }
    case sBegin:
        for (auto& c:s.color) barrier(l,c.Get(),SR,RT);
        barrier(l,depth,DS,DA,0); if (!o.clearInColor) for (UINT i=0;i<colorCount;++i) l->ClearRenderTargetView(s.rtv(i),zero,0,nullptr);
        break;
    case sColor:
        l->SetPipelineState(pass.color.Get()); l->OMSetRenderTargets(colorCount,colors,FALSE,&target);
        if (o.clearInColor) for (UINT i=0;i<colorCount;++i) l->ClearRenderTargetView(s.rtv(i),zero,0,nullptr);
        l->OMSetStencilRef(0); for (auto& b:w.models) draw(l,s,b);
        l->OMSetStencilRef(134); for (auto& b:w.land) draw(l,s,b);
        l->OMSetStencilRef(2); for (auto& b:w.moving) draw(l,s,b);
        break;
    case sMask: barrier(l,s.mask.Get(),SR,CS); barrier(l,s.mask.Get(),CS,SR); break;
    case sNanite: case sNaniteMoving: {
        const bool moving=what==sNaniteMoving; const CPU m=s.dsv(4);
        if (moving && o.noMoving) break;
        if (moving) { colors[5]=colors[4]; colors[4]=s.rtv(5); }
        bind(l,s,moving?pass.naniteMoving.Get():pass.nanite.Get(),{Scene::vMask}); l->OMSetRenderTargets(moving?6:5,colors,FALSE,&m);
        // One draw per material over the whole screen. The material depth selects the pixels.
        std::vector<UINT> ids; for (auto& b:w.nanite) if ((b.id%2==1)==moving && std::find(ids.begin(),ids.end(),b.id)==ids.end()) ids.push_back(b.id);
        for (UINT id:ids) whole(l,s,float(id)/256,float(id));
        break; }
    case sEndMotion: barrier(l,s.velocity.Get(),RT,CS); break;
    case sSky:
        l->SetPipelineState(pass.sky.Get()); l->OMSetRenderTargets(colorCount,colors,FALSE,&target); l->OMSetStencilRef(0); { Box b{0,0,float(s.w),float(s.h),0,0,0,200,40}; draw(l,s,b); }
        for (auto& c:s.color) barrier(l,c.Get(),RT,SR);
        break;
    case sEndStencil: barrier(l,depth,DW,DA,1); barrier(l,s.material.Get(),DW,DA); break;
    case sWater: {
        barrier(l,s.water.Get(),DA,DW); const CPU t=s.dsv(2); l->ClearDepthStencilView(t,D3D12_CLEAR_FLAG_DEPTH|D3D12_CLEAR_FLAG_STENCIL,0,0,0,nullptr);
        bind(l,s,pass.copyDepth.Get(),{now}); l->OMSetRenderTargets(0,nullptr,FALSE,&t); whole(l,s);
        if (w.water) { l->SetPipelineState(pass.water.Get()); l->OMSetStencilRef(1); Box b{0,float(s.h)*.7f,float(s.w),float(s.h),.02f,0,.02f,1,41}; draw(l,s,b); }
        barrier(l,s.water.Get(),DW,DA);
        break; }
    // The light of the stand is three times the surface color, and the sky has a color of its own.
    case sLight: {
        barrier(l,s.color[0].Get(),SR,RT); const CPU t=s.rtv(0);
        bind(l,s,pass.lit.Get(),{Scene::vAlbedo,now}); l->OMSetRenderTargets(1,&t,FALSE,nullptr); whole(l,s);
        barrier(l,s.color[0].Get(),RT,SR);
        break; }
    case sTrace: {
        const UINT in=o.opaqueTrace?now:Scene::vWater,none=Scene::vNone;
        bind(l,s,o.otherTrace?pass.other.Get():pass.trace.Get(),{none,in,none,Scene::vVelocity,none,none,none,none,Scene::vPyramid,none,none,Scene::vHistory,Scene::vHistory,none,Scene::vWater},Scene::vOut);
        UINT c[6]={s.w,s.h,s.pw,s.ph,s.mips,s.farAt}; l->SetComputeRoot32BitConstants(2,6,c,0); l->Dispatch((std::max(s.w,s.pw)+7)/8,(std::max(s.h,s.ph)+7)/8,1);
        // The far trace follows in the same list.
        const UINT at=o.opaqueTrace||o.opaqueFar?now:Scene::vWater;
        bind(l,s,pass.distant.Get(),{none,none,none,none,none,none,none,none,none,none,none,at,Scene::vVelocity,none,none,none,none,none,none,none,none,Scene::vHistory,Scene::vWater,Scene::vFurthest},Scene::vOut,slots);
        l->SetComputeRoot32BitConstants(2,6,c,0); l->Dispatch((std::max(s.w,s.pw)+7)/8,(std::max(s.h,s.ph)+7)/8,1);
        break; }
    case sFinish:
        barrier(l,s.color[0].Get(),SR,SRC); barrier(l,s.history.Get(),SR,D3D12_RESOURCE_STATE_COPY_DEST); l->CopyResource(s.history.Get(),s.color[0].Get());
        barrier(l,s.history.Get(),D3D12_RESOURCE_STATE_COPY_DEST,SR); barrier(l,s.color[0].Get(),SRC,SR);
        break;
    }
}
static Shot frame(Scene& s,const World& w,const Shape& o={},bool keep=true) {
    static std::vector<std::unique_ptr<Recorder>> recorders;
    while (recorders.size()<sCount+1) recorders.push_back(std::make_unique<Recorder>());
    std::vector<int> order=o.recorded; if (order.empty()) for (auto& c:o.calls) order.insert(order.end(),c.begin(),c.end());
    static std::vector<std::unique_ptr<Recorder>> before;
    while (before.size()<sCount) before.push_back(std::make_unique<Recorder>());
    using Set=std::vector<std::unique_ptr<Recorder>>;
    auto write=[&](Set& set) { for (int what:order) { auto& r=*set[what]; CHECK(r.alloc->Reset()); CHECK(r.list->Reset(r.alloc.Get(),nullptr)); record(what,r.list.Get(),s,w,o); CHECK(r.list->Close()); } };
    auto send=[&](Set& set) { for (auto& c:o.calls) { std::vector<ID3D12CommandList*> l; for (int what:c) l.push_back(set[what]->list.Get()); queue->ExecuteCommandLists(UINT(l.size()),l.data()); } };
    if (o.ahead) { write(before); ++s.frame; }
    write(recorders);
    if (o.ahead) send(before);
    // Another direct queue submits while the notes of this frame wait, the way frame generation presents.
    static ComPtr<ID3D12CommandQueue> second; static std::unique_ptr<Recorder> idle;
    if (!second) { D3D12_COMMAND_QUEUE_DESC q{}; CHECK(dev->CreateCommandQueue(&q,IID_PPV_ARGS(&second))); idle=std::make_unique<Recorder>(); }
    { ID3D12CommandList* one[]={idle->list.Get()}; second->ExecuteCommandLists(1,one); CHECK(second->Signal(fence.Get(),++step)); CHECK(fence->SetEventOnCompletion(step,done)); WaitForSingleObject(done,5000); }
    send(recorders);
    const UINT now=s.frame++&1;
    Shot shot;
    if (!keep) { wait(); return shot; }
    // Copy everything the frame produced.
    struct Item { const char* name; ID3D12Resource* r; UINT plane; State state; };
    std::vector<Item> items{{"depth",s.depth[now].Get(),0,DA},{"stencil",s.depth[now].Get(),1,DA},{"water",s.water.Get(),0,DA},{"velocity",s.velocity.Get(),0,CS},{"mask",s.mask.Get(),0,SR},{"depth between the passes",s.between.Get(),0,D3D12_RESOURCE_STATE_COPY_DEST},{"stencil between the passes",s.between.Get(),1,D3D12_RESOURCE_STATE_COPY_DEST}};
    const char* names[]={"color0","color1","color2","color3","color4"}; for (UINT i=0;i<colorCount;++i) items.push_back({names[i],s.color[i].Get(),0,SR});
    ID3D12Resource *hd=nullptr,*hc[8]{}; const char* hidden[]={"hidden color0","hidden color1","hidden color2","hidden color3","hidden color4","world velocity","previous"};
    if (const UINT n=hiddenLayer(&hd,hc)) { if (hd->GetDesc().Width==s.w) { shot.hidden=true; items.push_back({"hidden depth",hd,0,DW}); for (UINT i=0;i<n+2;++i) if (hc[i]) items.push_back({hidden[i],hc[i],0,i<n?RT:CS}); } }
    auto& r=*recorders[sCount]; CHECK(r.alloc->Reset()); CHECK(r.list->Reset(r.alloc.Get(),nullptr)); auto l=r.list.Get();
    std::vector<ComPtr<ID3D12Resource>> back; std::vector<D3D12_PLACED_SUBRESOURCE_FOOTPRINT> shapes;
    for (auto& i:items) {
        const auto d=i.r->GetDesc(); D3D12_PLACED_SUBRESOURCE_FOOTPRINT f{}; UINT64 size=0; dev->GetCopyableFootprints(&d,i.plane,1,0,&f,nullptr,nullptr,&size);
        back.push_back(buffer(size,D3D12_HEAP_TYPE_READBACK,D3D12_RESOURCE_FLAG_NONE,D3D12_RESOURCE_STATE_COPY_DEST)); shapes.push_back(f);
        barrier(l,i.r,i.state,SRC,i.plane);
        D3D12_TEXTURE_COPY_LOCATION to{},from{}; to.pResource=back.back().Get(); to.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT; to.PlacedFootprint=f; from.pResource=i.r; from.Type=D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX; from.SubresourceIndex=i.plane;
        l->CopyTextureRegion(&to,0,0,0,&from,nullptr); barrier(l,i.r,SRC,i.state,i.plane);
    }
    auto trace=buffer(UINT64(s.written)*4,D3D12_HEAP_TYPE_READBACK,D3D12_RESOURCE_FLAG_NONE,D3D12_RESOURCE_STATE_COPY_DEST);
    barrier(l,s.out.Get(),UA,SRC); l->CopyResource(trace.Get(),s.out.Get()); barrier(l,s.out.Get(),SRC,UA);
    CHECK(l->Close()); ID3D12CommandList* one[]={l}; queue->ExecuteCommandLists(1,one); wait();
    const D3D12_RANGE none{};
    for (size_t i=0;i<items.size();++i) {
        const auto& f=shapes[i].Footprint; const UINT texel=f.Format==DXGI_FORMAT_R16G16B16A16_FLOAT||f.Format==DXGI_FORMAT_R16G16B16A16_UNORM||f.Format==DXGI_FORMAT_R16G16B16A16_TYPELESS?8:(f.Format==DXGI_FORMAT_R8_TYPELESS||f.Format==DXGI_FORMAT_R8_UINT)?1:4;
        std::vector<unsigned char> v(size_t(s.w)*s.h*texel); void* p=nullptr; CHECK(back[i]->Map(0,nullptr,&p));
        for (UINT y=0;y<s.h;++y) memcpy(v.data()+size_t(y)*s.w*texel,static_cast<unsigned char*>(p)+size_t(y)*f.RowPitch,size_t(s.w)*texel);
        back[i]->Unmap(0,&none); shot.names.push_back(items[i].name); shot.data.push_back(std::move(v)); shot.size.push_back(texel);
    }
    shot.trace.resize(s.written); void* p=nullptr; CHECK(trace->Map(0,nullptr,&p)); memcpy(shot.trace.data(),p,shot.trace.size()*4); trace->Unmap(0,&none);
    return shot;
}
static void say(bool ok,const std::string& text) { failures+=!ok; printf("%s %s\n",ok?"PASS":"FAIL",text.c_str()); }
// The first twelve images belong to the game. finished leaves out the two that are taken between the passes.
static bool same(const Shot& a,const Shot& b,std::string& why,bool finished=false) {
    for (size_t i=0;i<12;++i) if (a.data[i]!=b.data[i] && !(finished && a.names[i].find("between")!=std::string::npos)) {
        size_t n=0,first=0; for (size_t k=0;k<a.data[i].size();k+=a.size[i]) if (memcmp(&a.data[i][k],&b.data[i][k],a.size[i])) { if (!n) first=k/a.size[i]; ++n; }
        why=a.names[i]+": "+std::to_string(n)+" pixels differ, first "+std::to_string(first); return false;
    }
    return true;
}
struct Expected { Shot plain,bare; };        // without the module, and without the models
static Expected reference(Scene& s,World w,const Shape& o={}) {
    w.marked=false; for (int i=0;i<12;++i) frame(s,w,{},false);
    Expected e; e.plain=frame(s,w,o); w.models.clear(); e.bare=frame(s,w,o);
    if (e.plain.hidden) say(false,"the module stays passive without marks");
    return e;
}
static float half(unsigned short h) {
    const int e=(h>>10)&31; const float m=float(h&1023)/1024; const float v=e?ldexpf(1+m,e-15):ldexpf(m,-14); return h&0x8000?-v:v;
}
static const unsigned short* shorts(const Shot& s,const char* n) { return reinterpret_cast<const unsigned short*>(s.floats(n)); }
static bool warm(Scene& s,const World& w) {
    static int patience=600;                  // a module that never gets ready must not hold the stand for minutes
    for (int i=0;i<patience;++i) { const auto before=count(); frame(s,w,{},false); if (count()[3]>before[3] && count()[7]>before[7]) return true; if (i>20) Sleep(5); }
    patience=30;
    return false;
}
// late: the motion of moving Nanite objects is not known yet in such a frame and stays zero. Everything else is exact.
static void verify(const char* name,Scene& s,const Shot& got,const Expected& e,bool active=true,bool late=false) {
    std::string why; const size_t n=size_t(s.w)*s.h;
    if (!same(got,e.plain,why)) { say(false,std::string(name)+": visible "+why); return; }
    auto plain=e.plain.floats("depth"),bare=e.bare.floats("depth"),water=e.plain.floats("water");
    std::vector<float> want(s.total,0.f); std::copy_n(water,n,want.begin()); size_t covered=0;
    if (active) {
        if (!got.hidden) { say(false,std::string(name)+": no hidden layer"); return; }
        auto depth=got.floats("hidden depth");
        for (size_t i=0;i<n;++i) {
            const bool model=plain[i]!=bare[i]; covered+=model;
            if (depth[i]!=(model?bare[i]:1.f)) { say(false,std::string(name)+": hidden depth at "+std::to_string(i)+" is "+std::to_string(depth[i])+", expected "+std::to_string(model?bare[i]:1.f)); return; }
            if (model) want[i]=bare[i];
        }
        for (const char* c:{"color1","color2","color3","color4"}) {
            size_t a=0,b=0; while (e.bare.names[a]!=c) ++a; while (got.names[b]!=std::string("hidden ")+c) ++b;
            const UINT t=e.bare.size[a]; size_t wrong=0,first=0;
            for (size_t i=0;i<n;++i) if (plain[i]!=bare[i] && memcmp(&e.bare.data[a][i*t],&got.data[b][i*t],t)) { if (!wrong) first=i; ++wrong; }
            if (wrong) { say(false,std::string(name)+": hidden "+c+" differs in "+std::to_string(wrong)+" of "+std::to_string(covered)+", first "+std::to_string(first)); return; }
        }
        // Whole pictures for the trace. Motion is exact, light is learned from the visible surfaces.
        const auto motion=reinterpret_cast<const UINT64*>(got.floats("world velocity")),motionPlain=reinterpret_cast<const UINT64*>(e.plain.floats("velocity")),motionBare=reinterpret_cast<const UINT64*>(e.bare.floats("velocity"));
        for (size_t i=0;i<n;++i) if (motion[i]!=(plain[i]!=bare[i]?motionBare:motionPlain)[i] && !(late && !motion[i])) { say(false,std::string(name)+": motion of the world at "+std::to_string(i)); return; }
        const auto lit=shorts(got,"previous"),litPlain=shorts(e.plain,"color0"),litBare=shorts(e.bare,"color0"); float worst=0; size_t where=0;
        for (size_t i=0;i<n;++i) for (UINT k=0;k<3;++k) {
            const float have=half(lit[i*4+k]);
            if (plain[i]==bare[i]) { if (lit[i*4+k]!=litPlain[i*4+k]) { say(false,std::string(name)+": finished color of a visible pixel at "+std::to_string(i)); return; } }
            else if (covered<n) { const float want2=half(litBare[i*4+k]),off=std::fabs(have-want2)/(want2+2.f); if (off>worst) { worst=off; where=i; } }
        }
        if (worst>.04f) { say(false,std::string(name)+": light on the hidden world is off by "+std::to_string(worst)+" at "+std::to_string(where)+", "+std::to_string(half(lit[where*4]))+" for "+std::to_string(half(litBare[where*4]))); return; }
        UINT sw=s.w,sh=s.h; std::vector<float> below(want.begin(),want.begin()+n);
        for (UINT m=0;m<s.mips;++m) {
            const UINT lw=std::max(s.pw>>m,1u),lh=std::max(s.ph>>m,1u),w=std::min((sw+1)/2,lw),h=std::min((sh+1)/2,lh); std::vector<float> level(size_t(w)*h);
            for (UINT y=0;y<h;++y) for (UINT x=0;x<w;++x) { float top=0; for (UINT j=0;j<2;++j) for (UINT i=0;i<2;++i) top=std::max(top,below[size_t(std::min(y*2+j,sh-1))*sw+std::min(x*2+i,sw-1)]); level[size_t(y)*w+x]=top; want[s.offset[m+1]+size_t(y)*lw+x]=top; }
            below=level; sw=w; sh=h;
        }
    }
    size_t wrong=0,first=0; for (UINT i=0;i<s.total;++i) if (got.trace[i]!=want[i]) { if (!wrong) first=i; ++wrong; }
    if (wrong) say(false,std::string(name)+": trace input differs in "+std::to_string(wrong)+", first "+std::to_string(first)+" got "+std::to_string(got.trace[first])+" want "+std::to_string(want[first]));
    else {
        // What the trace read of the motion and of the last finished color.
        const auto v=shorts(active?got:e.plain,active?"world velocity":"velocity"),c=shorts(active?got:e.plain,active?"previous":"color0"); size_t bad=0;
        for (size_t i=0;i<n;++i) bad+=std::fabs(got.trace[s.total+i]-v[i*4]/65535.f)>1e-6f || got.trace[s.total+n+i]!=half(c[i*4]);
        // The far trace reads the same world, and the furthest surface of every four pixels.
        const float* furthest=&got.trace[s.farAt]; const float* depth=furthest+size_t(s.pw)*s.ph; size_t farBad=0,levelBad=0;
        for (size_t i=0;i<n;++i) farBad+=depth[i]!=want[i] || std::fabs(depth[n+i]-v[i*4]/65535.f)>1e-6f || depth[2*n+i]!=half(c[i*4]);
        for (UINT y=0;y<(s.h+1)/2;++y) for (UINT x=0;x<(s.w+1)/2;++x) {
            float low=active?1.f:0.f; if (active) for (UINT j=0;j<2;++j) for (UINT i=0;i<2;++i) low=std::min(low,want[size_t(std::min(y*2+j,s.h-1))*s.w+std::min(x*2+i,s.w-1)]);
            levelBad+=std::fabs(furthest[size_t(y)*s.pw+x]-low)>low/1024;
        }
        say(!bad && !farBad && !levelBad,std::string(name)+", covered pixels "+std::to_string(covered)+(bad?", wrong motion or color for the trace "+std::to_string(bad):"")+
            (farBad?", wrong world for the far trace "+std::to_string(farBad):"")+(levelBad?", wrong furthest surfaces "+std::to_string(levelBad):""));
    }
}

// fixture.exe checks validation. plain runs without the debug layer, the way the game does. warp uses the software adapter.
int main(int argc,char** argv) {
    const bool plain=argc>1 && !strcmp(argv[1],"plain"),warp=argc>1 && !strcmp(argv[1],"warp");
    ComPtr<ID3D12Debug> debug;
    if (!plain) { if (SUCCEEDED(D3D12GetDebugInterface(IID_PPV_ARGS(&debug)))) debug->EnableDebugLayer(); else { puts("debug layer missing"); return 5; } }
    HMODULE mod=LoadLibraryW(L"FixtureFix.dll"); if (!mod) return 1;
    auto begin=reinterpret_cast<bool(*)()>(reinterpret_cast<void*>(GetProcAddress(mod,"startFixture")));
    auto identify=reinterpret_cast<void(*)(UINT,const unsigned char*)>(reinterpret_cast<void*>(GetProcAddress(mod,"shaderIdentifier")));
    hiddenLayer=reinterpret_cast<UINT(*)(ID3D12Resource**,ID3D12Resource**)>(reinterpret_cast<void*>(GetProcAddress(mod,"hiddenLayer")));
    counters=reinterpret_cast<void(*)(UINT64*)>(reinterpret_cast<void*>(GetProcAddress(mod,"counters")));
    const char hlsl[]=R"(
cbuffer C:register(b0){float4 Rect;float3 Depth;float Id;float2 Size;float2 Motion;}
Texture2D<float> D0:register(t0); Texture2D<float2> V0:register(t0); Texture2D<uint> M0:register(t0); Texture2D<float> D1:register(t1);
struct V{float4 p:SV_Position;nointerpolation float id:ID;};
V quad(uint i:SV_VertexID){float2 c=float2(i==1||i==2||i==4,i==2||i==4||i==5);float2 q=lerp(Rect.xy,Rect.zw,c)/Size;V v;v.p=float4(q.x*2-1,1-q.y*2,Depth.x+Depth.y*q.x+Depth.z*q.y,1);v.id=Id;return v;}
struct G{float4 a:SV_Target0,b:SV_Target1,c:SV_Target2,d:SV_Target3,e:SV_Target4;};
struct N{float4 a:SV_Target0,b:SV_Target1,c:SV_Target2,d:SV_Target3,v:SV_Target4,e:SV_Target5;};
G shade(float id,float2 p){float3 h=frac(sin(id*float3(12.9,78.2,37.7)+float3(p.x*.13,p.y*.17,(p.x+p.y)*.07))*43.7);G g;g.a=float4(h*8,id);g.b=float4(h.zxy,1);g.c=float4(h.yxz,.25);g.d=float4(h.xzy,.5);g.e=float4(h.zyx,.75);return g;}
float4 motion(V v):SV_Target{return float4(Motion,.25,1);}
float2 visibility(V v):SV_Target{return float2(v.p.z,v.id);}
G color(V v){return shade(v.id,v.p.xy);}
struct E{uint mask:SV_Target0;float4 motion:SV_Target1;float z:SV_Depth;};
E emit(V v){float2 s=V0[uint2(v.p.xy)];if(s.x<=0)discard;E e;e.mask=uint(s.y)|256;e.motion=0;e.z=s.x;return e;}
void stencil(V v){if(!M0[uint2(v.p.xy)])discard;}
float material(V v):SV_Depth{uint m=M0[uint2(v.p.xy)];if(!m)discard;return float(m&255)/256;}
G nanite(V v){return shade(float(M0[uint2(v.p.xy)]&255),v.p.xy);}
N naniteMoving(V v){G g=nanite(v);N n;n.a=g.a;n.b=g.b;n.c=g.c;n.d=g.d;n.e=g.e;n.v=float4(.5,.75,v.id/256,1);return n;}
float copyDepth(V v):SV_Depth{return D0[uint2(v.p.xy)];}
Texture2D<float4> C0:register(t0);
float4 lit(V v):SV_Target{return D1[uint2(v.p.xy)]>0?float4(C0[uint2(v.p.xy)].rgb*3,1):float4(1,2,4,1);}
)";
    const char compute[]=R"(
cbuffer C:register(b0){uint W,H,PW,PH,Mips;}
Texture2D<float2> Source:register(t0); Texture2D<float> Scene:register(t1); RWTexture2D<float2> Vis:register(u0);
// A group of pixels disappears when the scene depth covers all of it, the way Nanite drops a covered cluster.
[numthreads(1,1,1)] void cull(uint2 g:SV_GroupID){bool seen=false;uint2 i;for(i.y=0;i.y<8;++i.y)for(i.x=0;i.x<8;++i.x){uint2 p=g*8+i;if(p.x<W&&p.y<H&&Source[p].x>0&&Source[p].x>=Scene[p])seen=true;}
 for(i.y=0;i.y<8;++i.y)for(i.x=0;i.x<8;++i.x){uint2 p=g*8+i;if(p.x<W&&p.y<H)Vis[p]=seen?Source[p]:0;}}
)";
    const char tracing[]=R"(
cbuffer C:register(b0){uint W,H,PW,PH,Mips,Far;} Texture2D T[24]:register(t0); RWStructuredBuffer<float> O:register(u0);
[numthreads(8,8,1)] void trace(uint2 p:SV_DispatchThreadID){if(p.x<W&&p.y<H)O[p.y*W+p.x]=T[1][p].r;uint base=W*H;for(uint m=0;m<Mips;++m){uint2 s=max(uint2(PW,PH)>>m,1);if(all(p<s))O[base+p.y*s.x+p.x]=T[8].Load(int3(p,m)).r;base+=s.x*s.y;}if(p.x<W&&p.y<H){O[base+p.y*W+p.x]=T[3][p].r;O[base+W*H+p.y*W+p.x]=T[14][p].r==T[1][p].r&&T[12][p].r==T[11][p].r?T[11][p].r:-1;}}
[numthreads(8,8,1)] void distant(uint2 p:SV_DispatchThreadID){uint base=Far;if(p.x<PW&&p.y<PH)O[base+p.y*PW+p.x]=T[23].Load(int3(p,0)).r;base+=PW*PH;if(p.x<W&&p.y<H){uint i=base+p.y*W+p.x;O[i]=T[11][p].r==T[22][p].r?T[11][p].r:-1;O[i+W*H]=T[12][p].r;O[i+2*W*H]=T[21][p].r;}}
[numthreads(8,8,1)] void other(uint2 p:SV_DispatchThreadID){if(p.x<W&&p.y<H)O[p.y*W+p.x]=T[1][p].r;}
)";
    auto compile=[](const char* text,const char* entry,const char* target) { ComPtr<ID3DBlob> b,e; if (FAILED(D3DCompile(text,strlen(text),nullptr,nullptr,nullptr,entry,target,D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&b,&e))) { printf("%s: %s\n",entry,e?static_cast<char*>(e->GetBufferPointer()):"?"); exit(2); } return b; };
    auto traceCode=compile(tracing,"trace","cs_5_1"),emitCode=compile(hlsl,"emit","ps_5_1"),materialCode=compile(hlsl,"material","ps_5_1"),farCode=compile(tracing,"distant","cs_5_1");
    UINT which=0; for (auto b:{traceCode,emitCode,materialCode,farCode}) identify(which++,static_cast<unsigned char*>(b->GetBufferPointer())+4);
    if (!begin()) return 3;
    auto useful=reinterpret_cast<int(*)(void*)>(reinterpret_cast<void*>(GetProcAddress(mod,"firstPersonMarks")));
    say(useful && !useful(nullptr),"marks are not asked for before Direct3D is ready");
    ComPtr<IDXGIAdapter> adapter;
    if (warp) { ComPtr<IDXGIFactory4> factory; CHECK(CreateDXGIFactory2(0,IID_PPV_ARGS(&factory))); CHECK(factory->EnumWarpAdapter(IID_PPV_ARGS(&adapter))); }
    CHECK(D3D12CreateDevice(adapter.Get(),D3D_FEATURE_LEVEL_12_0,IID_PPV_ARGS(&dev)));
    say(useful && useful(nullptr)==1,"marks are asked for once it is");
    ComPtr<ID3D12InfoQueue> info; if (!plain) { CHECK(dev.As(&info)); CHECK(info->SetMessageCountLimit(UINT64(-1))); }
    D3D12_COMMAND_QUEUE_DESC q{}; CHECK(dev->CreateCommandQueue(&q,IID_PPV_ARGS(&queue))); CHECK(dev->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&fence)));
    done=CreateEventW(nullptr,FALSE,FALSE,nullptr);
    viewStep=dev->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV); targetStep=dev->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV); depthStep=dev->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_DSV);
    visible=heap(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV,4096,true);
    indices=buffer(6*64*4,D3D12_HEAP_TYPE_UPLOAD,D3D12_RESOURCE_FLAG_NONE,D3D12_RESOURCE_STATE_GENERIC_READ); { UINT* p=nullptr; CHECK(indices->Map(0,nullptr,reinterpret_cast<void**>(&p))); for (UINT i=0;i<6*64;++i) p[i]=i%6; indices->Unmap(0,nullptr); }
    {
        D3D12_DESCRIPTOR_RANGE a{D3D12_DESCRIPTOR_RANGE_TYPE_SRV,slots,0,0,0},b{D3D12_DESCRIPTOR_RANGE_TYPE_UAV,1,0,0,0};
        D3D12_ROOT_PARAMETER p[3]{}; p[0].ParameterType=p[1].ParameterType=D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE; p[0].DescriptorTable={1,&a}; p[1].DescriptorTable={1,&b};
        p[2].ParameterType=D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS; p[2].Constants={0,0,sizeof(Constants)/4};
        D3D12_ROOT_SIGNATURE_DESC d{}; d.NumParameters=3; d.pParameters=p; ComPtr<ID3DBlob> sig; CHECK(D3D12SerializeRootSignature(&d,D3D_ROOT_SIGNATURE_VERSION_1,&sig,nullptr));
        CHECK(dev->CreateRootSignature(0,sig->GetBufferPointer(),sig->GetBufferSize(),IID_PPV_ARGS(&root)));
    }
    auto vs=compile(hlsl,"quad","vs_5_1");
    using Func=D3D12_COMPARISON_FUNC; const auto GE=D3D12_COMPARISON_FUNC_GREATER_EQUAL,EQ=D3D12_COMPARISON_FUNC_EQUAL,ANY=D3D12_COMPARISON_FUNC_ALWAYS;
    ComPtr<ID3D12Device2> dev2; CHECK(dev.As(&dev2));
    // streamed repeats the way the engine creates its pipelines.
    auto graphics=[&](ComPtr<ID3DBlob> ps,Func test,bool write,bool stencil,std::vector<DXGI_FORMAT> formats,ComPtr<ID3D12PipelineState>& out,bool streamed=false,DXGI_FORMAT dsv=depthFormat) {
        D3D12_GRAPHICS_PIPELINE_STATE_DESC d{}; d.pRootSignature=root.Get(); d.VS={vs->GetBufferPointer(),vs->GetBufferSize()}; if (ps) d.PS={ps->GetBufferPointer(),ps->GetBufferSize()};
        d.PrimitiveTopologyType=D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE; d.SampleMask=UINT_MAX; d.SampleDesc.Count=1; d.RasterizerState.FillMode=D3D12_FILL_MODE_SOLID; d.RasterizerState.CullMode=D3D12_CULL_MODE_NONE; d.RasterizerState.DepthClipEnable=TRUE;
        for (auto& b:d.BlendState.RenderTarget) b.RenderTargetWriteMask=15;
        d.DSVFormat=dsv; auto& x=d.DepthStencilState; x.DepthEnable=dsv!=DXGI_FORMAT_UNKNOWN; x.DepthFunc=test; x.DepthWriteMask=write?D3D12_DEPTH_WRITE_MASK_ALL:D3D12_DEPTH_WRITE_MASK_ZERO; x.StencilEnable=stencil; x.StencilReadMask=x.StencilWriteMask=255;
        x.FrontFace=x.BackFace={D3D12_STENCIL_OP_KEEP,D3D12_STENCIL_OP_KEEP,D3D12_STENCIL_OP_REPLACE,ANY};
        d.NumRenderTargets=UINT(formats.size()); std::copy(formats.begin(),formats.end(),d.RTVFormats);
        if (!streamed) { CHECK(dev->CreateGraphicsPipelineState(&d,IID_PPV_ARGS(&out))); return; }
        struct alignas(void*) Stream {
            D3D12_PIPELINE_STATE_SUBOBJECT_TYPE t0; ID3D12RootSignature* r; alignas(void*) D3D12_PIPELINE_STATE_SUBOBJECT_TYPE t1; D3D12_SHADER_BYTECODE v; alignas(void*) D3D12_PIPELINE_STATE_SUBOBJECT_TYPE t2; D3D12_BLEND_DESC b;
            alignas(void*) D3D12_PIPELINE_STATE_SUBOBJECT_TYPE t3; D3D12_RASTERIZER_DESC s; alignas(void*) D3D12_PIPELINE_STATE_SUBOBJECT_TYPE t4; D3D12_DEPTH_STENCIL_DESC z; alignas(void*) D3D12_PIPELINE_STATE_SUBOBJECT_TYPE t5; UINT m;
            alignas(void*) D3D12_PIPELINE_STATE_SUBOBJECT_TYPE t6; D3D12_PRIMITIVE_TOPOLOGY_TYPE y; alignas(void*) D3D12_PIPELINE_STATE_SUBOBJECT_TYPE t7; DXGI_FORMAT f; alignas(void*) D3D12_PIPELINE_STATE_SUBOBJECT_TYPE t8; D3D12_RT_FORMAT_ARRAY c;
            alignas(void*) D3D12_PIPELINE_STATE_SUBOBJECT_TYPE t9; D3D12_SHADER_BYTECODE p; } st{};
        st.t0=D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_ROOT_SIGNATURE; st.r=root.Get(); st.t1=D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_VS; st.v=d.VS; st.t2=D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_BLEND; st.b=d.BlendState;
        st.t3=D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_RASTERIZER; st.s=d.RasterizerState; st.t4=D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_DEPTH_STENCIL; st.z=x; st.t5=D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_SAMPLE_MASK; st.m=UINT_MAX;
        st.t6=D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_PRIMITIVE_TOPOLOGY; st.y=d.PrimitiveTopologyType; st.t7=D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_DEPTH_STENCIL_FORMAT; st.f=dsv; st.t8=D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_RENDER_TARGET_FORMATS;
        st.c.NumRenderTargets=d.NumRenderTargets; std::copy_n(d.RTVFormats,8,st.c.RTFormats); st.t9=D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_PS; st.p=d.PS;
        D3D12_PIPELINE_STATE_STREAM_DESC sd{sizeof(st),&st}; CHECK(dev2->CreatePipelineState(&sd,IID_PPV_ARGS(&out)));
    };
    const auto V4=DXGI_FORMAT_R16G16B16A16_UNORM; std::vector<DXGI_FORMAT> five(colorFormat,colorFormat+colorCount),six{colorFormat[0],colorFormat[1],colorFormat[2],colorFormat[3],V4,colorFormat[4]};
    graphics(nullptr,GE,true,false,{},pass.land); graphics(compile(hlsl,"motion","ps_5_1"),GE,true,false,{V4},pass.moving); graphics(nullptr,GE,true,true,{},pass.marked);
    graphics(compile(hlsl,"visibility","ps_5_1"),GE,true,false,{DXGI_FORMAT_R32G32_FLOAT},pass.visibility,false,DXGI_FORMAT_D32_FLOAT);
    graphics(emitCode,GE,true,false,{DXGI_FORMAT_R32_UINT,V4},pass.emit,true); graphics(compile(hlsl,"stencil","ps_5_1"),ANY,false,true,{},pass.stencil); graphics(materialCode,ANY,true,false,{},pass.material,true);
    // The game compares its color pass with "nearer or equal". An equal test here hid a defect until the first game run.
    graphics(compile(hlsl,"color","ps_5_1"),GE,false,true,five,pass.color); graphics(compile(hlsl,"color","ps_5_1"),GE,false,true,five,pass.sky);
    graphics(compile(hlsl,"nanite","ps_5_1"),EQ,false,false,five,pass.nanite); graphics(compile(hlsl,"naniteMoving","ps_5_1"),EQ,false,false,six,pass.naniteMoving);
    graphics(compile(hlsl,"copyDepth","ps_5_1"),ANY,true,false,{},pass.copyDepth); graphics(nullptr,GE,true,true,{},pass.water); graphics(compile(hlsl,"lit","ps_5_1"),ANY,false,false,{colorFormat[0]},pass.lit,false,DXGI_FORMAT_UNKNOWN);
    graphics(compile(hlsl,"color","ps_5_1"),D3D12_COMPARISON_FUNC_LESS_EQUAL,false,false,std::vector<DXGI_FORMAT>(4,DXGI_FORMAT_R8G8B8A8_UNORM),pass.decal);
    auto computing=[&](ComPtr<ID3DBlob> cs,ComPtr<ID3D12PipelineState>& out,bool streamed) {
        D3D12_COMPUTE_PIPELINE_STATE_DESC d{}; d.pRootSignature=root.Get(); d.CS={cs->GetBufferPointer(),cs->GetBufferSize()};
        if (!streamed) { CHECK(dev->CreateComputePipelineState(&d,IID_PPV_ARGS(&out))); return; }
        struct alignas(void*) Stream { D3D12_PIPELINE_STATE_SUBOBJECT_TYPE rt; ID3D12RootSignature* r; D3D12_PIPELINE_STATE_SUBOBJECT_TYPE ct; D3D12_SHADER_BYTECODE c; } st{D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_ROOT_SIGNATURE,root.Get(),D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_CS,d.CS};
        D3D12_PIPELINE_STATE_STREAM_DESC sd{sizeof(st),&st}; CHECK(dev2->CreatePipelineState(&sd,IID_PPV_ARGS(&out)));
    };
    computing(compile(compute,"cull","cs_5_1"),pass.cull,false); computing(traceCode,pass.trace,true); computing(farCode,pass.distant,true); computing(compile(tracing,"other","cs_5_1"),pass.other,false);

    Scene s(200,121,128,64,7),big(333,190,256,128,8);
    // Land in front of far Nanite hills, one Nanite rock, one moving creature. The bow crosses all of them and the sky.
    const World view{{{0,80,200,121,.02f,.004f,.03f,10,1},{0,60,70,90,.03f,0,.001f,11,2}},{{20,20,150,85,.012f,.002f,.004f,20,30},{110,30,190,100,.018f,0,.01f,21,31},{90,70,120,95,.06f,0,0,22,32}},{{40,50,60,95,.07f,0,0,30,3,.3f}},
                     {{50,5,85,115,.5f,.02f,.01f,40,4,.6f},{85,40,130,60,.4f,0,.05f,41,5,.7f}}};
    const auto normal=reference(s,view);
    { World m=view; const auto n=count(); bool ok=true; std::string why; for (int i=0;i<10;++i) { auto g=frame(s,m); ok=ok && same(g,normal.plain,why); } say(ok,"nothing visible changes while the module prepares"+(why.empty()?"":": "+why)); say(count()[0]>n[0],"frames are recognized"); }
    say(warm(s,view),"the layer becomes active");
    verify("bow over land, Nanite, a creature and the sky",s,frame(s,view),normal);
    verify("the other depth texture",s,frame(s,view),normal);
    { Shape o; o.calls={{sPrologue,sLand,sMoving},{sCull,sEmit,sCustom,sBetween},{sBegin,sColor,sMask,sNanite,sNaniteMoving,sEndMotion,sSky,sEndStencil,sWater},{sLight,sTrace},{sFinish}}; verify("depth and Nanite depth in two calls",s,frame(s,view,o),normal); }
    { Shape o; o.recorded={sFinish,sTrace,sLight,sColor,sBetween,sNaniteMoving,sEmit,sSky,sMoving,sNanite,sCustom,sLand,sPrologue,sWater,sMask,sCull,sEndStencil,sEndMotion,sBegin}; verify("lists recorded out of order",s,frame(s,view,o),normal); }
    { Shape o; o.calls={{sPrologue,sLand,sMoving,sCull,sEmit,sCustom,sBetween,sDecals,sBegin,sColor,sMask,sNanite,sNaniteMoving,sEndMotion,sSky,sEndStencil,sWater,sLight,sTrace,sFinish}}; verify("the whole frame in one call",s,frame(s,view,o),normal); }
    { Shape o; o.otherTrace=true; auto g=frame(s,view,o); say(std::equal(g.trace.begin(),g.trace.begin()+200*121,g.floats("water")),"another shader with the same table keeps its inputs"); say(std::equal(g.floats("water"),g.floats("water")+200*121,g.trace.begin()+s.farAt+s.pw*s.ph),"a far trace without its first trace keeps its inputs"); }
    { Shape o; o.opaqueTrace=true; auto g=frame(s,view,o); say(std::equal(g.trace.begin(),g.trace.begin()+200*121,g.floats("depth")),"the opaque trace keeps its inputs"); }
    { Shape o; o.opaqueFar=true; const auto n=count(); frame(s,view,o); const auto m=count(); say(m[7]==n[7]+1 && m[13]==n[13],"an opaque far trace after a replaced first trace keeps its inputs"); }
    auto variant=[&](const char* name,const World& w,const Shape& o={}) { const auto e=reference(s,w); if (!warm(s,w)) { say(false,std::string(name)+": not active"); return; } verify(name,s,frame(s,w,o),e); };
    { World w=view; w.land.push_back({60,20,110,70,.8f,0,0,12,6}); variant("a wall in front of the bow stays",w); }
    { World w=view; w.nanite.push_back({60,20,110,70,.8f,0,0,23,33}); variant("a Nanite wall in front of the bow stays",w); }
    { World w=view; w.moving.push_back({70,30,100,100,.45f,0,0,31,7,.2f}); variant("a creature between the parts of the bow",w); }
    { World w=view; w.models={{-20,40,60,140,.5f,0,0,40,4,.6f}}; variant("a model at the corner of the screen",w); }
    { World w=view; w.models={{0,0,200,121,.5f,0,0,40,4,.6f}}; variant("a model over the whole screen",w); }
    { World w=view; w.water=false; variant("no water plane in the depth of the trace",w); }
    { World w=view; w.moving.clear(); w.land.resize(1); variant("few ordinary objects",w); }
    // The bow leaves the screen but stays marked. The trace then gets a plain copy.
    { World w=view; w.models={{-90,-90,-10,-10,.5f,0,0,40,4,.6f}}; const auto e=reference(s,w); say(warm(s,w),"a marked model outside the screen"); verify("nothing is covered",s,frame(s,w),e); }
    // Orders the module does not know keep the picture of the game.
    auto strange=[&](const char* name,const Shape& o) {
        const auto e=reference(s,view,o); warm(s,view); std::string why; // Without Nanite depth the models return to the depth only before the colors. Known limit of one frame.
        bool ok=same(frame(s,view,o),e.plain,why,o.noNanite); say(ok,std::string(name)+", the first frame"+(why.empty()?"":": "+why));
        const auto n=count(); why.clear(); ok=true; for (int i=0;i<20;++i) ok=ok && same(frame(s,view,o),e.plain,why);
        say(ok,std::string(name)+(why.empty()?"":": "+why)); say(count()[3]==n[3],std::string(name)+" uses no layer"); warm(s,view);
    };
    { Shape o; o.clearInColor=true; strange("a clear inside the color list",o); }
    { Shape o; o.noNanite=true; strange("a frame without Nanite depth",o); }
    // One frame of the game in a few hundred: a part of the Nanite colors comes one call later.
    {   Shape o; o.calls={{sPrologue,sLand,sMoving,sCull,sEmit,sCustom,sBetween},{sBegin,sColor,sMask,sNanite},{sNaniteMoving,sEndMotion,sSky,sEndStencil,sWater},{sLight,sTrace,sFinish}};
        auto late=[&](const char* name,const Shape& cut) {
            for (int i=0;i<3;++i) frame(s,view,{},false);                   // the hidden surface of the frame before is complete
            const auto n=count(); const auto g=frame(s,view,cut); const auto m=count(); std::string why; bool ok=same(g,normal.plain,why); say(ok,std::string(name)+" keeps the picture"+(ok?"":": "+why));
            say(m[14]==n[14]+1 && m[4]==n[4],std::string(name)+" is a late frame, the layer stays"); verify(name,s,g,normal,true,true);
            verify((std::string("the frame after ")+name).c_str(),s,frame(s,view),normal);
        };
        late("a part of the Nanite colors one call later",o);
        o.calls={{sPrologue,sLand,sMoving,sCull,sEmit,sCustom,sBetween},{sBegin,sColor},{sMask,sNanite,sNaniteMoving,sEndMotion,sSky,sEndStencil,sWater},{sLight,sTrace,sFinish}};
        late("all Nanite colors one call later",o);
        // The frame before had fewer lists, so the cut is not noticed until the models are drawn.
        { World few=view; few.nanite.resize(1); Shape one; one.noMoving=true; for (int i=0;i<3;++i) frame(s,few,one,false);
          Shape cut; cut.calls={{sPrologue,sLand,sMoving,sCull,sEmit,sCustom,sBetween},{sBegin,sColor,sMask,sNanite},{sNaniteMoving,sEndMotion,sSky,sEndStencil,sWater},{sLight,sTrace,sFinish}};
          const auto n=count(); const auto g=frame(s,view,cut); const auto m=count(); std::string why; const bool ok=same(g,normal.plain,why); say(ok && m[15]==n[15]+1,"a cut that was not expected keeps the picture"+(ok?std::string():": "+why)); }
        // A long row of them ends the layer, one ordinary frame in between does not.
        { const auto n=count(); for (int i=0;i<30;++i) frame(s,view,i%6==5?Shape{}:o,false); const auto m=count(); say(m[4]==n[4],"rows of five late frames keep the layer"); }
        { const auto n=count(); for (int i=0;i<12;++i) frame(s,view,o,false); const auto m=count(); say(m[4]==n[4]+1,"nine late frames in a row end it"); }
        warm(s,view); }
    verify("the known order returns",s,frame(s,view),normal);
    for (int i=0;i<3;++i) { World w=view; w.marked=false; frame(s,w,{},false); }
    { World w=view; w.marked=false; for (int i=0;i<12;++i) frame(s,w,{},false); verify("the original inputs return without marks",s,frame(s,w),normal,false); }
    {   // The first frame of a returning layer has no finished color of the world yet. The water must not notice it.
        bool found=false,ok=false;
        for (int i=0;i<40 && !found;++i) { const auto n=count(); const auto g=frame(s,view); found=count()[3]>n[3]; if (found) ok=std::equal(g.floats("water"),g.floats("water")+200*121,g.trace.begin()) && std::equal(g.floats("water"),g.floats("water")+200*121,g.trace.begin()+s.farAt+s.pw*s.ph); }
        say(found && ok,"the first frame of a returning layer leaves the water alone"); verify("the second one serves it",s,frame(s,view),normal);
        // The same with the next frame already recorded while the layer was still off.
        World w=view; w.marked=false; for (int i=0;i<12;++i) frame(s,w,{},false);
        Shape o; o.ahead=true; auto n=count(); frame(s,view,o,false); const bool none=count()[3]==n[3];
        n=count(); const auto g=frame(s,view); ok=count()[3]==n[3]+1 && std::equal(g.floats("water"),g.floats("water")+200*121,g.trace.begin()) && std::equal(g.floats("water"),g.floats("water")+200*121,g.trace.begin()+s.farAt+s.pw*s.ph);
        say(none && ok,"a frame recorded ahead leaves the water alone too"); verify("the frame after it serves the water",s,frame(s,view),normal);
    }
    {   // Another resolution and back.
        World w=view; for (auto* v:{&w.land,&w.nanite,&w.moving,&w.models}) for (auto& b:*v) { b.x0*=333.f/200; b.x1*=333.f/200; b.y0*=190.f/121; b.y1*=190.f/121; }
        const auto e=reference(big,w); say(warm(big,w),"another resolution becomes active"); verify("another resolution",big,frame(big,w),e);
        reference(s,view); say(warm(s,view),"the first resolution returns"); verify("back to the first resolution",s,frame(s,view),normal);
    }
    {   // Movement. The reference of a moving model is computed for its last place.
        World w=view; const float path=60; const auto n=count();
        for (int i=0;i<300;++i) { const float x=path*float(i%50)/50-30; w=view; for (auto& b:w.models) { b.x0+=x; b.x1+=x; } frame(s,w,{},false); }
        const auto last=frame(s,w); say(count()[3]-n[3]==301,"three hundred frames of a moving model use the layer"); const auto e=reference(s,w); verify("the last of them",s,last,e);
    }
#ifdef SSR_DIAGNOSTIC
    {   // The dump of one frame has to hold the same bytes as the stand's own copies.
        warm(s,view); DeleteFileW(L"FixtureFix.frame.bin"); wchar_t name[80]; swprintf_s(name,L"Local\\KrinikOblivionSSRFix.frame.%lu",GetCurrentProcessId());
        HANDLE e=OpenEventW(EVENT_MODIFY_STATE,FALSE,name); say(e!=nullptr,"the dump can be requested"); if (e) { SetEvent(e); CloseHandle(e); }
        const auto shot=frame(s,view); for (int i=0;i<3;++i) frame(s,view,{},false); Sleep(700);
        FILE* f=nullptr; size_t found=0,equal=0;
        if (!_wfopen_s(&f,L"FixtureFix.frame.bin",L"rb") && f) {
            struct Head { std::string name; UINT w,h,pitch,format; UINT64 size; }; std::vector<Head> heads; char line[200];
            while (fgets(line,200,f) && line[0]!='\n') { char n2[40]; Head x; if (sscanf_s(line,"%39s %u %u %u %u %llu",n2,40u,&x.w,&x.h,&x.pitch,&x.format,&x.size)==6) { x.name=n2; heads.push_back(x); } }
            for (auto& x:heads) {
                std::vector<unsigned char> v(size_t(x.size)); if (fread(v.data(),1,v.size(),f)!=v.size()) break;
                const char* pairs[][2]={{"depth","depth"},{"velocity","velocity"},{"color1","color1"},{"world","hidden depth"},{"hidden1","hidden color1"},{"hidden3","hidden color3"},{"worldvelocity","world velocity"},{"finished","color0"},{"previous","previous"}};
                for (auto& p:pairs) if (x.name==p[0]) for (size_t i=0;i<shot.names.size();++i) if (shot.names[i]==p[1]) {
                    ++found; bool ok=true; const UINT t=shot.size[i]; for (UINT y=0;y<x.h;++y) ok=ok && !memcmp(&v[size_t(y)*x.pitch],&shot.data[i][size_t(y)*x.w*t],size_t(x.w)*t); equal+=ok; if (!ok) printf("differs: %s\n",p[0]);
                }
            }
            fclose(f);
        }
        say(found==9 && equal==9,"the dump holds the frame, "+std::to_string(equal)+" of "+std::to_string(found)+" images");
    }
#endif
    const auto n=count();
    printf("frames %llu ordered %llu models %llu hidden %llu broken %llu guessed %llu traces %llu replaced %llu unresolved %llu mismatched %llu waits %llu pending %llu\n",n[0],n[1],n[2],n[3],n[4],n[5],n[6],n[7],n[8],n[9],n[10],n[11]);
    say(!n[5] && !n[8] && !n[9],"no guessed state, no unknown input");
    UINT bad=0;
    for (UINT64 i=0,c=info?info->GetNumStoredMessages():0;i<c;++i) {
        SIZE_T size=0; info->GetMessage(i,nullptr,&size); std::vector<char> raw(size); auto m=reinterpret_cast<D3D12_MESSAGE*>(raw.data()); CHECK(info->GetMessage(i,m,&size));
        if (m->Severity<=D3D12_MESSAGE_SEVERITY_ERROR) { if (bad<6) printf("D3D12 %d: %s\n",m->ID,m->pDescription); ++bad; }
    }
    failures+=bad!=0; printf("%s %u\n%s\n",plain?"validation off":"validation errors",bad,failures?"FAILED":"ALL PASSED");
    return failures?6:0;
}
