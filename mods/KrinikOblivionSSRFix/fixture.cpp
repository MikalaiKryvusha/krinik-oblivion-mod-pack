// Offscreen stand. Real depth draws, a fifteen-slot trace table and an exact comparison with a CPU reference.
// Run with the Direct3D 12 debug layer. Any validation error fails the run.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <functional>
#include <vector>
#include <d3d12.h>
#include <d3d12sdklayers.h>
#include <dxgi1_4.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
using Microsoft::WRL::ComPtr;
#define CHECK(expr) do { HRESULT status=(expr); if(FAILED(status)){printf("error line %d hr=%lx\n",__LINE__,status);exit(2);} } while(false)

constexpr UINT mark=243,slots=15;
struct Box { UINT x0,y0,x1,y1; float z; UINT stencil; };
static ComPtr<ID3D12Device> dev;
static ComPtr<ID3D12CommandQueue> queue;
static ComPtr<ID3D12Fence> fence;
static ComPtr<ID3D12RootSignature> drawRoot,traceRoot;
static ComPtr<ID3D12PipelineState> drawPass,tracePass,otherPass;
static ComPtr<ID3D12DescriptorHeap> visible,offline,depthHeap;
static UINT viewStep,depthStep;
static UINT64 step=0;
static HANDLE done;
static int failures=0;

static D3D12_CPU_DESCRIPTOR_HANDLE at(ID3D12DescriptorHeap* h,UINT i,UINT s) { auto x=h->GetCPUDescriptorHandleForHeapStart(); x.ptr+=SIZE_T(i)*s; return x; }
static void wait() { CHECK(queue->Signal(fence.Get(),++step)); CHECK(fence->SetEventOnCompletion(step,done)); if(WaitForSingleObject(done,10000)!=WAIT_OBJECT_0){puts("GPU timeout");exit(4);} }

struct Recorder {
    ComPtr<ID3D12CommandAllocator> alloc;
    ComPtr<ID3D12GraphicsCommandList> list;
    Recorder() {
        CHECK(dev->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,IID_PPV_ARGS(&alloc)));
        CHECK(dev->CreateCommandList(0,D3D12_COMMAND_LIST_TYPE_DIRECT,alloc.Get(),nullptr,IID_PPV_ARGS(&list)));
        CHECK(list->Close());
    }
    ID3D12GraphicsCommandList* begin() { CHECK(alloc->Reset()); CHECK(list->Reset(alloc.Get(),nullptr)); return list.Get(); }
};
static ComPtr<ID3D12Resource> texture(UINT w,UINT h,UINT mips,DXGI_FORMAT f,D3D12_RESOURCE_FLAGS flags,D3D12_RESOURCE_STATES state) {
    D3D12_HEAP_PROPERTIES heap{}; heap.Type=D3D12_HEAP_TYPE_DEFAULT;
    D3D12_RESOURCE_DESC d{}; d.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D; d.Width=w; d.Height=h; d.DepthOrArraySize=1;
    d.MipLevels=UINT16(mips); d.Format=f; d.SampleDesc.Count=1; d.Flags=flags;
    D3D12_CLEAR_VALUE clear{}; clear.Format=DXGI_FORMAT_D32_FLOAT_S8X24_UINT;
    ComPtr<ID3D12Resource> r;
    CHECK(dev->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&d,state,(flags&D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL)?&clear:nullptr,IID_PPV_ARGS(&r)));
    return r;
}
static ComPtr<ID3D12Resource> buffer(UINT64 size,D3D12_HEAP_TYPE type,D3D12_RESOURCE_FLAGS flags,D3D12_RESOURCE_STATES state) {
    D3D12_HEAP_PROPERTIES heap{}; heap.Type=type;
    D3D12_RESOURCE_DESC d{}; d.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER; d.Width=size; d.Height=1; d.DepthOrArraySize=d.MipLevels=1;
    d.SampleDesc.Count=1; d.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR; d.Flags=flags;
    ComPtr<ID3D12Resource> r;
    CHECK(dev->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&d,state,nullptr,IID_PPV_ARGS(&r)));
    return r;
}

struct Scene {
    UINT w,h,pw,ph,mips,base;
    ComPtr<ID3D12Heap> shared;                // the engine places custom depth and later textures in the same memory
    ComPtr<ID3D12Resource> depth,opaque,custom,foreign,pyramid,out,read;
    std::vector<UINT> offset;                 // full depth, then every level
    UINT total=0;
    Scene(UINT w_,UINT h_,UINT pw_,UINT ph_,UINT mips_,UINT index):w(w_),h(h_),pw(pw_),ph(ph_),mips(mips_),base(index*32) {
        auto ds=D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;
        const auto rest=D3D12_RESOURCE_STATE_DEPTH_READ|D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
        depth=texture(w,h,1,DXGI_FORMAT_R32G8X24_TYPELESS,ds,rest);
        opaque=texture(w,h,1,DXGI_FORMAT_R32G8X24_TYPELESS,ds,rest);
        {
            D3D12_RESOURCE_DESC d=depth->GetDesc();
            const auto need=dev->GetResourceAllocationInfo(0,1,&d);
            D3D12_HEAP_DESC hd2{}; hd2.SizeInBytes=need.SizeInBytes; hd2.Alignment=need.Alignment; hd2.Properties.Type=D3D12_HEAP_TYPE_DEFAULT; hd2.Flags=D3D12_HEAP_FLAG_ALLOW_ONLY_RT_DS_TEXTURES;
            CHECK(dev->CreateHeap(&hd2,IID_PPV_ARGS(&shared)));
            D3D12_CLEAR_VALUE clear{}; clear.Format=DXGI_FORMAT_D32_FLOAT_S8X24_UINT;
            CHECK(dev->CreatePlacedResource(shared.Get(),0,&d,rest,&clear,IID_PPV_ARGS(&custom)));
            CHECK(dev->CreatePlacedResource(shared.Get(),0,&d,rest,&clear,IID_PPV_ARGS(&foreign)));
        }
        pyramid=texture(pw,ph,mips,DXGI_FORMAT_R16_FLOAT,D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        offset.push_back(0); total=w*h;
        for (UINT m=0;m<mips;++m) { offset.push_back(total); total+=std::max(pw>>m,1u)*std::max(ph>>m,1u); }
        out=buffer(UINT64(total)*4,D3D12_HEAP_TYPE_DEFAULT,D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        read=buffer(UINT64(total)*4,D3D12_HEAP_TYPE_READBACK,D3D12_RESOURCE_FLAG_NONE,D3D12_RESOURCE_STATE_COPY_DEST);
        D3D12_DEPTH_STENCIL_VIEW_DESC dv{}; dv.Format=DXGI_FORMAT_D32_FLOAT_S8X24_UINT; dv.ViewDimension=D3D12_DSV_DIMENSION_TEXTURE2D;
        ID3D12Resource* targets[]={depth.Get(),opaque.Get(),custom.Get(),foreign.Get()};
        for (UINT i=0;i<4;++i) dev->CreateDepthStencilView(targets[i],&dv,at(depthHeap.Get(),index*4+i,depthStep));
        view(0,nullptr); view(1,depth.Get()); view(2,opaque.Get()); viewPyramid(3);
        D3D12_UNORDERED_ACCESS_VIEW_DESC u{}; u.Format=DXGI_FORMAT_UNKNOWN; u.ViewDimension=D3D12_UAV_DIMENSION_BUFFER;
        u.Buffer.NumElements=total; u.Buffer.StructureByteStride=4;
        dev->CreateUnorderedAccessView(out.Get(),nullptr,&u,at(offline.Get(),base+4,viewStep));
    }
    void view(UINT i,ID3D12Resource* r) {
        D3D12_SHADER_RESOURCE_VIEW_DESC s{}; s.Format=r?DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS:DXGI_FORMAT_R32_FLOAT;
        s.ViewDimension=D3D12_SRV_DIMENSION_TEXTURE2D; s.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING; s.Texture2D.MipLevels=1;
        dev->CreateShaderResourceView(r,&s,at(offline.Get(),base+i,viewStep));
    }
    void viewPyramid(UINT i) {
        D3D12_SHADER_RESOURCE_VIEW_DESC s{}; s.Format=DXGI_FORMAT_R16_FLOAT; s.ViewDimension=D3D12_SRV_DIMENSION_TEXTURE2D;
        s.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING; s.Texture2D.MipLevels=mips;
        dev->CreateShaderResourceView(pyramid.Get(),&s,at(offline.Get(),base+i,viewStep));
    }
    D3D12_CPU_DESCRIPTOR_HANDLE dsv(UINT i) const { return at(depthHeap.Get(),base/32*4+i,depthStep); }
};

static void barrier(ID3D12GraphicsCommandList* l,ID3D12Resource* r,D3D12_RESOURCE_STATES a,D3D12_RESOURCE_STATES b) {
    D3D12_RESOURCE_BARRIER x{}; x.Type=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION; x.Transition={r,D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,a,b}; l->ResourceBarrier(1,&x);
}
// The engine ends the custom depth pass with one transition per plane.
static void endMask(ID3D12GraphicsCommandList* l,Scene& s) {
    for (UINT i=0;i<2;++i) {
        D3D12_RESOURCE_BARRIER x{}; x.Type=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        x.Transition={s.custom.Get(),i,D3D12_RESOURCE_STATE_DEPTH_WRITE,D3D12_RESOURCE_STATE_DEPTH_READ|D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE}; l->ResourceBarrier(1,&x);
    }
}
// stencilFirst repeats the engine's state order, where the reference value can precede the target.
static void drawDepth(ID3D12GraphicsCommandList* l,Scene& s,UINT which,const std::vector<Box>& boxes,bool stencilFirst=false,bool finish=true) {
    auto r=which==0?s.depth.Get():which==1?s.opaque.Get():which==2?s.custom.Get():s.foreign.Get();
    const auto rest=D3D12_RESOURCE_STATE_DEPTH_READ|D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
    if (which>=2) {
        D3D12_RESOURCE_BARRIER x{}; x.Type=D3D12_RESOURCE_BARRIER_TYPE_ALIASING; x.Aliasing={which==2?s.foreign.Get():s.custom.Get(),r}; l->ResourceBarrier(1,&x);
    }
    barrier(l,r,rest,D3D12_RESOURCE_STATE_DEPTH_WRITE);
    auto target=s.dsv(which);
    l->ClearDepthStencilView(target,D3D12_CLEAR_FLAG_DEPTH|D3D12_CLEAR_FLAG_STENCIL,0,0,0,nullptr);
    l->SetGraphicsRootSignature(drawRoot.Get());
    l->SetPipelineState(drawPass.Get());
    l->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    if (stencilFirst && !boxes.empty()) l->OMSetStencilRef(boxes[0].stencil);
    l->OMSetRenderTargets(0,nullptr,FALSE,&target);
    D3D12_VIEWPORT vp{0,0,float(s.w),float(s.h),0,1}; l->RSSetViewports(1,&vp);
    bool first=true;
    for (auto& b:boxes) {
        D3D12_RECT c{LONG(b.x0),LONG(b.y0),LONG(b.x1),LONG(b.y1)}; l->RSSetScissorRects(1,&c);
        if (!first || !stencilFirst) l->OMSetStencilRef(b.stencil);
        first=false;
        l->SetGraphicsRoot32BitConstants(0,1,&b.z,0);
        l->DrawInstanced(3,1,0,0);
    }
    if (which!=2) { barrier(l,r,D3D12_RESOURCE_STATE_DEPTH_WRITE,rest); return; }
    if (finish) endMask(l,s);
}
// The game's allocator gives the memory of the custom depth texture to another texture right after its pass.
static void takeMemory(ID3D12GraphicsCommandList* l,Scene& s) { drawDepth(l,s,3,{{0,0,s.w,s.h,.9f,9},{s.w/3,0,s.w/2,s.h,.95f,77}}); }
static void drawMask(ID3D12GraphicsCommandList* l,Scene& s,const std::vector<Box>& boxes,bool stencilFirst=false) {
    drawDepth(l,s,2,boxes,stencilFirst);
    takeMemory(l,s);
}
static UINT table=0;
// The engine's order. Pipeline, root signature, one copy of the whole table, table, dispatch.
static void trace(ID3D12GraphicsCommandList* l,Scene& s,bool water,ID3D12PipelineState* pass=nullptr,const std::function<void()>& outputs={},
                  const std::function<void(UINT,UINT)>& launch={}) {
    ID3D12DescriptorHeap* heaps[]={visible.Get()}; l->SetDescriptorHeaps(1,heaps);
    l->SetPipelineState(pass?pass:tracePass.Get());
    l->SetComputeRootSignature(traceRoot.Get());
    D3D12_CPU_DESCRIPTOR_HANDLE from[slots];
    for (auto& x:from) x=at(offline.Get(),s.base,viewStep);
    from[1]=at(offline.Get(),s.base+(water?1:2),viewStep);
    from[8]=at(offline.Get(),s.base+3,viewStep);
    from[14]=at(offline.Get(),s.base+1,viewStep);
    table=(table+16)%4096;
    if (outputs) outputs();
    auto to=at(visible.Get(),table,viewStep); UINT count=slots;
    dev->CopyDescriptors(1,&to,&count,slots,from,nullptr,D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    dev->CopyDescriptorsSimple(1,at(visible.Get(),table+15,viewStep),at(offline.Get(),s.base+4,viewStep),D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    auto g=visible->GetGPUDescriptorHandleForHeapStart(); g.ptr+=UINT64(table)*viewStep; l->SetComputeRootDescriptorTable(0,g);
    g.ptr+=UINT64(15)*viewStep; l->SetComputeRootDescriptorTable(1,g);
    UINT c[5]={s.w,s.h,s.pw,s.ph,s.mips}; l->SetComputeRoot32BitConstants(2,5,c,0);
    const UINT gx=(std::max(s.w,s.pw)+7)/8,gy=(std::max(s.h,s.ph)+7)/8;
    if (launch) launch(gx,gy); else l->Dispatch(gx,gy,1);
    barrier(l,s.out.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS,D3D12_RESOURCE_STATE_COPY_SOURCE);
    l->CopyResource(s.read.Get(),s.out.Get());
    barrier(l,s.out.Get(),D3D12_RESOURCE_STATE_COPY_SOURCE,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
}
static std::vector<float> values(Scene& s) {
    std::vector<float> v(s.total); void* p=nullptr; CHECK(s.read->Map(0,nullptr,&p)); memcpy(v.data(),p,v.size()*4);
    D3D12_RANGE none{}; s.read->Unmap(0,&none); return v;
}
struct Plane { std::vector<float> z; std::vector<UINT> s; };
static Plane paint(const Scene& s,const std::vector<Box>& boxes) {
    Plane p{std::vector<float>(size_t(s.w)*s.h),std::vector<UINT>(size_t(s.w)*s.h)};
    for (auto& b:boxes) for (UINT y=b.y0;y<b.y1;++y) for (UINT x=b.x0;x<b.x1;++x) if (b.z>p.z[size_t(y)*s.w+x]) { p.z[size_t(y)*s.w+x]=b.z; p.s[size_t(y)*s.w+x]=b.stencil; }
    return p;
}
// The same filling as the module, written independently. The gap keeps one edge, two edges or none.
static void fill(std::vector<float>& z,UINT w,UINT h) {
    auto line=[](std::vector<float*> p,auto single) {
        for (size_t i=0;i<p.size();) {
            if (*p[i]>=0) { ++i; continue; }
            size_t e=i; while (e<p.size() && *p[e]<0) ++e;
            const bool a=i>0,b=e<p.size();
            const float from=a?*p[i-1]:b?*p[e]:0,to=b?*p[e]:from;
            for (size_t k=i;k<e;++k) { const float v=from+(to-from)*float(k-i+1)/float(e-i+1); if (a&&b) *p[k]=v; else single(p[k],v); }
            i=e;
        }
    };
    std::vector<float> edge(z.size(),0.f);
    std::vector<unsigned char> open(z.size(),0);
    for (UINT x=0;x<w;++x) { std::vector<float*> p; for (UINT y=0;y<h;++y) p.push_back(&z[size_t(y)*w+x]);
        line(p,[&](float* q,float v) { edge[q-z.data()]=v; open[q-z.data()]=1; }); }
    for (UINT y=0;y<h;++y) { std::vector<float*> p; for (UINT x=0;x<w;++x) p.push_back(&z[size_t(y)*w+x]);
        line(p,[&](float*,float) {}); }
    for (size_t i=0;i<z.size();++i) if (open[i] && z[i]<0) z[i]=edge[i];
}
// original keeps the untouched inputs. The pyramid of the stand is cleared, so zero levels prove that the original is bound.
static void expect(const char* name,Scene& s,const std::vector<Box>& depth,const std::vector<Box>& custom,bool original,bool loud=true) {
    auto got=values(s); auto d=paint(s,depth),c=paint(s,custom);
    std::vector<float> want(s.total,0.f);
    for (size_t i=0;i<d.z.size();++i) want[i]=(!original && c.s[i]==mark && c.z[i]>=d.z[i]*0.998f)?-1:d.z[i];
    if (!original) {
        { std::vector<float> z(want.begin(),want.begin()+size_t(s.w)*s.h); fill(z,s.w,s.h); std::copy(z.begin(),z.end(),want.begin()); }
        UINT sw=s.w,sh=s.h;
        std::vector<float> below(want.begin(),want.begin()+s.w*s.h);
        for (UINT m=0;m<s.mips;++m) {
            const UINT lw=std::max(s.pw>>m,1u),lh=std::max(s.ph>>m,1u),w=std::min((sw+1)/2,lw),h=std::min((sh+1)/2,lh);
            std::vector<float> level(size_t(w)*h);
            for (UINT y=0;y<h;++y) for (UINT x=0;x<w;++x) {
                float top=0;
                for (UINT j=0;j<2;++j) for (UINT i=0;i<2;++i) top=std::max(top,below[size_t(std::min(y*2+j,sh-1))*sw+std::min(x*2+i,sw-1)]);
                level[size_t(y)*w+x]=top; want[s.offset[m+1]+size_t(y)*lw+x]=top;
            }
            below=level; sw=w; sh=h;
        }
    }
    UINT wrong=0,firstBad=0;
    for (UINT i=0;i<s.total;++i) if (std::fabs(got[i]-want[i])>2e-6f+2e-5f*std::fabs(want[i])) { if (!wrong) firstBad=i; ++wrong; }
    UINT holes=0; for (size_t i=0;i<d.z.size();++i) holes+=d.z[i]!=got[i];
    if (wrong) { ++failures; printf("FAIL %s: %u of %u differ, first %u got %g want %g\n",name,wrong,s.total,firstBad,got[firstBad],want[firstBad]); }
    else if (loud) printf("PASS %s: %u values equal, %u pixels removed\n",name,s.total,holes);
}

// fixture.exe checks validation. plain runs without the debug layer, the way the game does. warp uses the software adapter.
int main(int argc,char** argv) {
    const bool plain=argc>1 && !strcmp(argv[1],"plain"),warp=argc>1 && !strcmp(argv[1],"warp");
    ComPtr<ID3D12Debug> debug;
    if (!plain) { if (SUCCEEDED(D3D12GetDebugInterface(IID_PPV_ARGS(&debug)))) debug->EnableDebugLayer(); else { puts("debug layer missing"); return 5; } }
    HMODULE mod=LoadLibraryW(L"FixtureFix.dll");
    if (!mod) return 1;
    auto start=reinterpret_cast<bool(*)()>(reinterpret_cast<void*>(GetProcAddress(mod,"startFixture")));
    auto identify=reinterpret_cast<void(*)(const unsigned char*)>(reinterpret_cast<void*>(GetProcAddress(mod,"traceIdentifier")));
    auto counters=reinterpret_cast<void(*)(UINT64*)>(reinterpret_cast<void*>(GetProcAddress(mod,"counters")));
    const char hlsl[]=
        "cbuffer C:register(b0){uint W,H,PW,PH,Mips;} Texture2D T[15]:register(t0); RWStructuredBuffer<float> O:register(u0);"
        "[numthreads(8,8,1)] void cs(uint2 p:SV_DispatchThreadID){ if(p.x<W&&p.y<H) O[p.y*W+p.x]=T[1][p].r;"
        "uint base=W*H; for(uint m=0;m<Mips;++m){uint2 s=max(uint2(PW,PH)>>m,1); if(all(p<s)) O[base+p.y*s.x+p.x]=T[8].Load(int3(p,m)).r; base+=s.x*s.y;} }"
        "[numthreads(8,8,1)] void other(uint2 p:SV_DispatchThreadID){ if(p.x<W&&p.y<H) O[p.y*W+p.x]=T[1][p].r; }";
    const char draw[]="cbuffer Z:register(b0){float z;} float4 vs(uint i:SV_VertexID):SV_Position{return float4(i==1?3:-1,i==2?-3:1,z,1);}";
    ComPtr<ID3DBlob> cs,other,vs,sig,err;
    if (FAILED(D3DCompile(hlsl,sizeof(hlsl),nullptr,nullptr,nullptr,"cs","cs_5_1",0,0,&cs,&err))) { puts(static_cast<char*>(err->GetBufferPointer())); return 2; }
    CHECK(D3DCompile(hlsl,sizeof(hlsl),nullptr,nullptr,nullptr,"other","cs_5_1",0,0,&other,nullptr));
    CHECK(D3DCompile(draw,sizeof(draw),nullptr,nullptr,nullptr,"vs","vs_5_1",0,0,&vs,nullptr));
    identify(static_cast<unsigned char*>(cs->GetBufferPointer())+4);
    if (!start()) return 3;
    ComPtr<IDXGIAdapter> adapter;
    if (warp) { ComPtr<IDXGIFactory4> factory; CHECK(CreateDXGIFactory2(0,IID_PPV_ARGS(&factory))); CHECK(factory->EnumWarpAdapter(IID_PPV_ARGS(&adapter))); }
    CHECK(D3D12CreateDevice(adapter.Get(),D3D_FEATURE_LEVEL_12_0,IID_PPV_ARGS(&dev)));
    ComPtr<ID3D12InfoQueue> info; if (!plain) { CHECK(dev.As(&info)); CHECK(info->SetMessageCountLimit(UINT64(-1))); }
    D3D12_COMMAND_QUEUE_DESC q{}; CHECK(dev->CreateCommandQueue(&q,IID_PPV_ARGS(&queue)));
    CHECK(dev->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&fence)));
    done=CreateEventW(nullptr,FALSE,FALSE,nullptr);
    viewStep=dev->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    depthStep=dev->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_DSV);
    D3D12_DESCRIPTOR_HEAP_DESC hd{}; hd.Type=D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV; hd.NumDescriptors=128; CHECK(dev->CreateDescriptorHeap(&hd,IID_PPV_ARGS(&offline)));
    hd.NumDescriptors=4112; hd.Flags=D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE; CHECK(dev->CreateDescriptorHeap(&hd,IID_PPV_ARGS(&visible)));
    hd={}; hd.Type=D3D12_DESCRIPTOR_HEAP_TYPE_DSV; hd.NumDescriptors=12; CHECK(dev->CreateDescriptorHeap(&hd,IID_PPV_ARGS(&depthHeap)));
    auto rootOf=[&](D3D12_ROOT_PARAMETER* p,UINT n,ComPtr<ID3D12RootSignature>& r) {
        D3D12_ROOT_SIGNATURE_DESC d{}; d.NumParameters=n; d.pParameters=p; CHECK(D3D12SerializeRootSignature(&d,D3D_ROOT_SIGNATURE_VERSION_1,&sig,nullptr));
        CHECK(dev->CreateRootSignature(0,sig->GetBufferPointer(),sig->GetBufferSize(),IID_PPV_ARGS(&r)));
    };
    D3D12_ROOT_PARAMETER z{}; z.ParameterType=D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS; z.Constants={0,0,1}; rootOf(&z,1,drawRoot);
    D3D12_DESCRIPTOR_RANGE a{D3D12_DESCRIPTOR_RANGE_TYPE_SRV,slots,0,0,0},b{D3D12_DESCRIPTOR_RANGE_TYPE_UAV,1,0,0,0};
    D3D12_ROOT_PARAMETER t[3]{}; t[0].ParameterType=t[1].ParameterType=D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE; t[0].DescriptorTable={1,&a}; t[1].DescriptorTable={1,&b};
    t[2].ParameterType=D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS; t[2].Constants={0,0,5}; rootOf(t,3,traceRoot);
    D3D12_COMPUTE_PIPELINE_STATE_DESC cd{}; cd.pRootSignature=traceRoot.Get(); cd.CS={cs->GetBufferPointer(),cs->GetBufferSize()};
    // The engine creates compute pipelines through a stream.
    struct alignas(void*) Stream { D3D12_PIPELINE_STATE_SUBOBJECT_TYPE rt; ID3D12RootSignature* r; D3D12_PIPELINE_STATE_SUBOBJECT_TYPE ct; D3D12_SHADER_BYTECODE c; }
        stream{D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_ROOT_SIGNATURE,traceRoot.Get(),D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_CS,cd.CS};
    D3D12_PIPELINE_STATE_STREAM_DESC sd{sizeof(stream),&stream};
    ComPtr<ID3D12Device2> dev2; CHECK(dev.As(&dev2)); CHECK(dev2->CreatePipelineState(&sd,IID_PPV_ARGS(&tracePass)));
    cd.CS={other->GetBufferPointer(),other->GetBufferSize()}; CHECK(dev->CreateComputePipelineState(&cd,IID_PPV_ARGS(&otherPass)));
    D3D12_GRAPHICS_PIPELINE_STATE_DESC pd{}; pd.pRootSignature=drawRoot.Get(); pd.VS={vs->GetBufferPointer(),vs->GetBufferSize()};
    pd.PrimitiveTopologyType=D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE; pd.SampleMask=UINT_MAX; pd.SampleDesc.Count=1; pd.RasterizerState.FillMode=D3D12_FILL_MODE_SOLID;
    pd.RasterizerState.CullMode=D3D12_CULL_MODE_NONE; pd.RasterizerState.DepthClipEnable=TRUE; pd.DSVFormat=DXGI_FORMAT_D32_FLOAT_S8X24_UINT;
    auto& ds=pd.DepthStencilState; ds.DepthEnable=TRUE; ds.DepthWriteMask=D3D12_DEPTH_WRITE_MASK_ALL; ds.DepthFunc=D3D12_COMPARISON_FUNC_GREATER; ds.StencilEnable=TRUE;
    ds.StencilReadMask=ds.StencilWriteMask=255; ds.FrontFace={D3D12_STENCIL_OP_KEEP,D3D12_STENCIL_OP_KEEP,D3D12_STENCIL_OP_REPLACE,D3D12_COMPARISON_FUNC_ALWAYS}; ds.BackFace=ds.FrontFace;
    CHECK(dev->CreateGraphicsPipelineState(&pd,IID_PPV_ARGS(&drawPass)));

    Scene s(200,121,128,64,7,0),big(333,190,256,128,8,1);
    Recorder r1,r2,r3;
    auto submit=[&](std::initializer_list<Recorder*> rs) { std::vector<ID3D12CommandList*> l; for (auto r:rs) l.push_back(r->list.Get()); queue->ExecuteCommandLists(UINT(l.size()),l.data()); wait(); };
    const std::vector<Box> world{{0,0,200,121,.01f,0},{20,10,90,60,.05f,0}},bow{{40,0,80,121,.5f,mark}},seen{{40,0,80,121,.5f,0}},game{{100,20,140,50,.3f,0},{150,20,170,50,.3f,5}};
    auto with=[](std::vector<Box> x,const std::vector<Box>& y) { x.insert(x.end(),y.begin(),y.end()); return x; };
    // One frame in a single list, the simplest shape.
    auto frame=[&](Scene& c,const std::vector<Box>& d,const std::vector<Box>& m,bool water=true,bool first=false) {
        auto l=r1.begin(); drawDepth(l,c,0,d); drawDepth(l,c,1,d); drawMask(l,c,m,first); CHECK(l->Close());
        l=r2.begin(); trace(l,c,water); CHECK(l->Close()); submit({&r1,&r2});
    };
    const auto scene=with(world,seen);
    // Preparation runs on its own thread. Every frame before the answer must keep the original inputs.
    auto warm=[&](Scene& c,const std::vector<Box>& d,const std::vector<Box>& m,const char* name) {
        UINT64 before[10],now[10]; counters(before); int i=0;
        for (;i<400;++i) { frame(c,d,m); counters(now); if (now[1]>before[1]) break; expect(name,c,d,m,true,false); Sleep(5); }
        printf("%s %s: %d frames until ready\n",i<400?"PASS":"FAIL",name,i); failures+=i==400;
    };
    frame(s,scene,game); expect("no marked model keeps the original inputs",s,scene,game,true);
    frame(s,scene,with(game,bow)); expect("first marked frame arms the next one",s,scene,with(game,bow),true);
    warm(s,scene,bow,"original inputs while preparing");
    frame(s,scene,with(game,bow)); expect("marked model is removed",s,scene,with(game,bow),false);
    frame(s,scene,bow,true,true); expect("stencil value set before the target",s,scene,bow,false);
    const auto wall=with(scene,{{50,30,120,90,.8f,0}});
    frame(s,wall,bow); expect("a wall in front of the model stays",s,wall,bow,false);
    const auto pickup=with(scene,{{150,20,170,50,.3f,0}});
    frame(s,pickup,with(game,bow)); expect("another stencil value stays",s,pickup,with(game,bow),false);
    const std::vector<Box> corner{{0,70,60,121,.5f,mark}}; const auto held=with(world,{{0,70,60,121,.5f,0}});
    frame(s,held,corner); expect("a model in the corner of the screen",s,held,corner,false);
    const std::vector<Box> slope{{60,30,140,80,.5f,mark}}; std::vector<Box> hill; for (UINT y=0;y<121;++y) hill.push_back({0,y,200,y+1,.02f+.001f*float(y),0});
    const auto slopeSeen=with(hill,{{60,30,140,80,.5f,0}});
    frame(s,slopeSeen,slope); expect("a flat slope continues behind the model",s,slopeSeen,slope,false);
    { auto v=values(s); auto flat=paint(s,hill); float off=0; for (size_t i=0;i<flat.z.size();++i) off=std::max(off,std::fabs(v[i]-flat.z[i])); const bool ok=off<1e-6f; failures+=!ok; printf("%s the hidden slope is restored, largest error %g\n",ok?"PASS":"FAIL",off); }
    // The engine can end the pass in the next list.
    { auto l=r1.begin(); drawDepth(l,s,0,scene); drawDepth(l,s,2,bow,false,false); CHECK(l->Close()); l=r3.begin(); endMask(l,s); takeMemory(l,s); CHECK(l->Close());
      l=r2.begin(); trace(l,s,true); CHECK(l->Close()); submit({&r1,&r3,&r2}); expect("the pass ends in another list",s,scene,bow,false); }
    { auto l=r3.begin(); endMask(l,s); takeMemory(l,s); CHECK(l->Close()); l=r1.begin(); drawDepth(l,s,0,scene); drawDepth(l,s,2,bow,false,false); CHECK(l->Close());
      l=r2.begin(); trace(l,s,true); CHECK(l->Close()); submit({&r1,&r3,&r2}); expect("the ending list is recorded first",s,scene,bow,false); }
    frame(s,scene,bow,false); expect("the opaque trace keeps the original inputs",s,scene,bow,true);
    // Trace recorded first and submitted last, three lists in one call.
    { auto l=r3.begin(); trace(l,s,true); CHECK(l->Close()); l=r1.begin(); drawDepth(l,s,0,scene); CHECK(l->Close());
      l=r2.begin(); drawMask(l,s,bow); CHECK(l->Close()); submit({&r1,&r2,&r3}); expect("trace recorded before the model",s,scene,bow,false); }
    { auto l=r1.begin(); drawDepth(l,s,0,scene); drawMask(l,s,bow); CHECK(l->Close()); l=r2.begin(); trace(l,s,true,otherPass.Get()); CHECK(l->Close()); submit({&r1,&r2});
      auto v=values(s); auto d=paint(s,scene); bool same=std::equal(d.z.begin(),d.z.end(),v.begin()); failures+=!same; printf("%s another shader with the same table\n",same?"PASS":"FAIL"); }
    for (int i=0;i<3;++i) frame(s,scene,game);
    expect("no model in this frame gives an unmasked copy",s,scene,{},false);
    for (int i=0;i<3;++i) frame(s,scene,game);
    expect("the original inputs return after the model is gone",s,scene,game,true);
    const std::vector<Box> far1{{0,0,333,190,.02f,0},{30,40,200,120,.07f,0}},near1{{100,0,130,190,.6f,mark}}; const auto large=with(far1,{{100,0,130,190,.6f,0}});
    warm(big,large,near1,"original inputs while preparing a new size"); frame(big,large,near1); expect("another resolution",big,large,near1,false);
    frame(s,scene,bow); expect("back to the first resolution",s,scene,bow,false);
    // The same descriptor slot now holds something else.
    s.view(1,nullptr); frame(s,scene,bow); { auto v=values(s); bool zero=std::all_of(v.begin(),v.begin()+s.w*s.h,[](float x){return x==0;}); failures+=!zero; printf("%s a reused view passes unchanged\n",zero?"PASS":"FAIL"); }
    s.view(1,s.depth.Get()); frame(s,scene,bow); expect("the restored view works again",s,scene,bow,false);
    for (int i=0;i<300;++i) { const UINT x=UINT(i)%150; const std::vector<Box> m{{x,10,x+40,100,.5f,mark}}; auto f=with(world,{{x,10,x+40,100,.5f,0}}); frame(s,f,m); if (i==299) expect("three hundred frames of a moving model",s,f,m,false); }
#ifdef SSR_DIAGNOSTIC
    {   // Both dumps through the engine's shape. Two output textures copied before the inputs, then an indirect dispatch.
        ComPtr<ID3D12Resource> hit=texture(100,60,1,DXGI_FORMAT_R32_UINT,D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        ComPtr<ID3D12Resource> light=texture(100,60,1,DXGI_FORMAT_R32_FLOAT,D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        dev->CreateUnorderedAccessView(hit.Get(),nullptr,nullptr,at(offline.Get(),100,viewStep));
        dev->CreateUnorderedAccessView(light.Get(),nullptr,nullptr,at(offline.Get(),101,viewStep));
        D3D12_INDIRECT_ARGUMENT_DESC ad{}; ad.Type=D3D12_INDIRECT_ARGUMENT_TYPE_DISPATCH;
        D3D12_COMMAND_SIGNATURE_DESC cs2{}; cs2.ByteStride=12; cs2.NumArgumentDescs=1; cs2.pArgumentDescs=&ad;
        ComPtr<ID3D12CommandSignature> command; CHECK(dev->CreateCommandSignature(&cs2,nullptr,IID_PPV_ARGS(&command)));
        auto args=buffer(12,D3D12_HEAP_TYPE_UPLOAD,D3D12_RESOURCE_FLAG_NONE,D3D12_RESOURCE_STATE_GENERIC_READ);
        wchar_t name[80]; DeleteFileW(L"FixtureFix.bin"); DeleteFileW(L"FixtureFix.trace.bin");
        for (auto shape:{L"Local\\KrinikOblivionSSRFix.%lu",L"Local\\KrinikOblivionSSRFix.trace.%lu"}) {
            swprintf_s(name,shape,GetCurrentProcessId());
            HANDLE e=OpenEventW(EVENT_MODIFY_STATE,FALSE,name); if (!e) { ++failures; puts("FAIL dump event"); continue; }
            SetEvent(e); CloseHandle(e);
        }
        frame(s,scene,bow);
        auto l=r1.begin(); drawDepth(l,s,0,scene); drawMask(l,s,bow);
        ID3D12DescriptorHeap* heaps[]={visible.Get()}; l->SetDescriptorHeaps(1,heaps);
        dev->CopyDescriptorsSimple(1,at(visible.Get(),4100,viewStep),at(offline.Get(),100,viewStep),D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        auto g=visible->GetGPUDescriptorHandleForHeapStart(); g.ptr+=UINT64(4100)*viewStep; const UINT fill[4]={0xabcd,0,0,0};
        l->ClearUnorderedAccessViewUint(g,at(offline.Get(),100,viewStep),hit.Get(),fill,0,nullptr); CHECK(l->Close());
        l=r2.begin();
        trace(l,s,true,nullptr,[&]{ D3D12_CPU_DESCRIPTOR_HANDLE from[2]={at(offline.Get(),100,viewStep),at(offline.Get(),101,viewStep)},to=at(visible.Get(),4104,viewStep); UINT two=2;
                dev->CopyDescriptors(1,&to,&two,2,from,nullptr,D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV); },
            [&](UINT x,UINT y){ UINT* p=nullptr; CHECK(args->Map(0,nullptr,reinterpret_cast<void**>(&p))); p[0]=x; p[1]=y; p[2]=1; args->Unmap(0,nullptr);
                l->ExecuteIndirect(command.Get(),1,args.Get(),0,nullptr,0); });
        CHECK(l->Close()); submit({&r1,&r2}); expect("indirect trace",s,scene,bow,false);
        Sleep(1800);
        FILE* file=nullptr; bool good=false;
        if (!_wfopen_s(&file,L"FixtureFix.bin",L"rb") && file) {
            UINT head[2]{}; std::vector<float> v(size_t(s.w)*s.h*4); good=fread(head,4,2,file)==2 && head[0]==s.w && head[1]==s.h && fread(v.data(),4,v.size(),file)==v.size(); fclose(file);
            UINT marked=0,gone=0; for (size_t i=0;i<v.size();i+=4) { marked+=v[i+2]==mark; gone+=v[i]!=v[i+3]; } good=good && marked==4840 && gone==4840;
        }
        failures+=!good; printf("%s depth dump\n",good?"PASS":"FAIL"); good=false; file=nullptr;
        if (!_wfopen_s(&file,L"FixtureFix.trace.bin",L"rb") && file) {
            UINT head[4]{}; good=fread(head,4,4,file)==4 && head[0]==100 && head[1]==60 && head[3]==DXGI_FORMAT_R32_UINT; std::vector<UINT> row(head[2]/4);
            good=good && fread(row.data(),4,row.size(),file)==row.size() && row[0]==0xabcd && row[99]==0xabcd; fclose(file);
        }
        failures+=!good; printf("%s trace dump\n",good?"PASS":"FAIL");
    }
#endif
    UINT64 n[10]; counters(n);
    printf("traces %llu replaced %llu marked %llu unresolved %llu mismatch %llu late %llu expired %llu pending %llu split %llu missing %llu\n",n[0],n[1],n[2],n[3],n[4],n[5],n[6],n[7],n[8],n[9]);
    failures+=n[5]!=0; failures+=n[3]!=1; failures+=n[4]!=0;
    UINT bad=0;
    for (UINT64 i=0,c=info?info->GetNumStoredMessages():0;i<c;++i) {
        SIZE_T size=0; info->GetMessage(i,nullptr,&size); std::vector<char> raw(size); auto m=reinterpret_cast<D3D12_MESSAGE*>(raw.data()); CHECK(info->GetMessage(i,m,&size));
        if (m->Severity<=D3D12_MESSAGE_SEVERITY_ERROR) { if (bad<6) printf("D3D12 %d: %s\n",m->ID,m->pDescription); ++bad; }
    }
    failures+=bad!=0; printf("%s %u\n%s\n",plain?"validation off":"validation errors",bad,failures?"FAILED":"ALL PASSED");
    return failures?6:0;
}
