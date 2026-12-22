#pragma once
// CPU half. Recognizes the water trace and hands it two different inputs. Everything else passes unchanged.
//
// The engine gives the memory of the custom depth texture to other passes as soon as its last reader is done. At the
// water trace it already holds foreign data. The mask is therefore copied at the transition that ends its pass.
//
// The game records command lists on several threads. The trace can be recorded before the marked models of the same
// frame. Recording therefore only leaves notes on a list, and the submission order joins them.
#include "world_depth.hpp"
#ifdef SSR_DIAGNOSTIC
#include "diagnostics.hpp"
#endif
#include <MinHook.h>
#include <array>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <mutex>
#include <shared_mutex>
#include <unordered_map>
#include "vtable.hpp"

namespace ssr {
using List=ID3D12GraphicsCommandList;
// Reserved custom stencil value of the first-person models. The game's own objects use 0 in the inspected scenes.
constexpr UINT marker=243;
// ReflectionTraceScreenTexturesCS #743 of Steam 1.512.105.0, DXBC container identifier.
inline std::array<unsigned char,16> traceShader{0x63,0xee,0x6e,0xdb,0xe0,0x63,0x5b,0xb1,0x12,0xd9,0x8c,0xfc,0x76,0xe3,0x40,0x48};
constexpr UINT traceInputs=15,sceneDepthInput=1,pyramidInput=8,historyDepthInput=14;
constexpr int keepFrames=4;                   // traces without a marked model before the original inputs return

struct Stats {
    std::atomic<UINT64> traces{0},replaced{0},masked{0},unresolved{0},waiting{0},mismatched{0},expired{0},split{0},missing{0};
    Timing record,submit;                     // CPU ticks of QueryPerformanceCounter
};
inline Stats stats;
inline WorldDepth world;

class Clock {
    Timing& to;
    LARGE_INTEGER from{};
public:
    explicit Clock(Timing& t):to(t) { QueryPerformanceCounter(&from); }
    ~Clock() {
        LARGE_INTEGER now; QueryPerformanceCounter(&now);
        const UINT64 n=UINT64(now.QuadPart-from.QuadPart);
        ++to.count; to.ticks+=n;
        if (n>to.worst) to.worst=n;
    }
};

// Creation-time registry of the few views that matter. A reused handle drops its old meaning.
class Views {
    std::shared_mutex lock;
    std::unordered_map<SIZE_T,ID3D12Resource*> known;
public:
    void set(CPU h,ID3D12Resource* r,bool wanted) {
        if (!wanted) {
            std::shared_lock read(lock);
            if (!known.contains(h.ptr)) return;
        }
        std::unique_lock write(lock);
        if (wanted) known[h.ptr]=r; else known.erase(h.ptr);
    }
    ID3D12Resource* find(SIZE_T h) {
        std::shared_lock read(lock);
        auto i=known.find(h);
        return i==known.end()?nullptr:i->second;
    }
};
inline Views shaderViews,depthViews;
#ifdef SSR_DIAGNOSTIC
inline Views writableViews;
#endif

struct Note { ID3D12CommandList* list=nullptr; ID3D12Resource* marked=nullptr; ID3D12Resource* scene=nullptr; Target* target=nullptr; UINT64 epoch=0; bool seen=false; };
class Notes {
    std::mutex lock;
    std::vector<Note> items;
public:
    std::atomic<UINT> pending{0};
    std::atomic<UINT64> epoch{0};
    template<typename F> void add(ID3D12CommandList* list,F change) {
        std::lock_guard hold(lock);
        // A list that was recorded but never submitted leaves a note behind. Drop it before the pointer is reused.
        std::erase_if(items,[&](const Note& n) { bool old=n.epoch+8<epoch; if (old) ++stats.expired; return old; });
        auto i=std::find_if(items.begin(),items.end(),[&](const Note& n) { return n.list==list; });
        if (i==items.end()) { items.push_back({}); i=items.end()-1; i->list=list; }
        i->epoch=epoch; change(*i);
        pending=UINT(items.size());
    }
    bool take(ID3D12CommandList* list,Note& out) {
        std::lock_guard hold(lock);
        auto i=std::find_if(items.begin(),items.end(),[&](const Note& n) { return n.list==list; });
        if (i==items.end()) return false;
        out=*i; items.erase(i); pending=UINT(items.size());
        return out.epoch+8>=epoch;
    }
};
inline Notes notes;
// Preparation of pipelines and textures. The renderer posts one request and keeps its own inputs until the answer is published.
class Preparation {
    std::mutex lock;
    std::condition_variable wake;
    ComPtr<ID3D12Device> device;
    D3D12_RESOURCE_DESC depth{},pyramid{};
    std::atomic<bool> busy{false};
    bool requested=false,started=false,failed=false;
public:
    std::atomic<UINT64> prepared{0},milliseconds{0};
    void request(ID3D12Resource* scene,const D3D12_RESOURCE_DESC& d,const D3D12_RESOURCE_DESC& p) {
        if (busy.exchange(true)) return;
        std::lock_guard hold(lock);
        if (!device && FAILED(scene->GetDevice(IID_PPV_ARGS(&device)))) return;
        depth=d; pyramid=p; requested=true;
        wake.notify_one();
    }
    // Returns after a request was served or the period passed.
    void serve(DWORD period) {
        std::unique_lock hold(lock);
        if (!wake.wait_for(hold,std::chrono::milliseconds(period),[&]{ return requested; })) return;
        requested=false;
        const auto begin=GetTickCount64();
        if (!started && !failed) { started=world.start(device.Get()); failed=!started; }
        const bool ok=started && world.create(depth,pyramid);
        milliseconds=GetTickCount64()-begin;
        // A refused request stays refused. The flag keeps later frames from asking again.
        if (ok) { ++prepared; busy=false; }
    }
};
inline Preparation preparation;
// Custom depth textures that held marked models in the last frames. The engine alternates between several. The transition
// that ends the pass can stand in another command list, and that list can be recorded first.
class Sources {
    struct Entry { std::atomic<ID3D12Resource*> resource{nullptr}; std::atomic<UINT64> epoch{0}; };
    Entry entries[8];
public:
    void learn(ID3D12Resource* r,UINT64 now) {
        Entry* oldest=&entries[0];
        for (auto& e:entries) {
            if (e.resource==r) { e.epoch=now; return; }
            if (!e.resource) { oldest=&e; break; }
            if (e.epoch<oldest->epoch) oldest=&e;
        }
        oldest->epoch=now; oldest->resource=r;
    }
    // An address that was not used lately can belong to another texture by now.
    bool current(ID3D12Resource* r,UINT64 now) const {
        for (auto& e:entries) if (e.resource.load(std::memory_order_relaxed)==r) return e.epoch+16>=now;
        return false;
    }
};
inline Sources sources;
inline std::atomic<int> active{0};            // set by a submitted marked model, counts down without one
inline std::array<std::atomic<ID3D12PipelineState*>,4> tracePipelines{};

struct Recording { int nested; List *trace,*targets; SIZE_T depth; UINT stencil; List* stencilList; bool fresh;
    List *markedList,*maskList; ID3D12Resource* maskSource; UINT planes; D3D12_RESOURCE_STATES after[2];
#ifdef SSR_DIAGNOSTIC
    List* traced; ID3D12Resource* outputs[2];
#endif
};
inline thread_local Recording here{};
// A layer above the runtime can forward to the same entry point. Only the outer call carries the game's objects.
struct Outer {
    const bool first;
    Outer():first(!here.nested++) {}
    ~Outer() { --here.nested; }
};

#define SSR_ORIGINAL(R,N,...) inline R (STDMETHODCALLTYPE* original##N)(__VA_ARGS__)=nullptr
SSR_ORIGINAL(void,SetPipelineState,List*,ID3D12PipelineState*);
SSR_ORIGINAL(void,SetStencilRef,List*,UINT);
SSR_ORIGINAL(void,SetRenderTargets,List*,UINT,const CPU*,BOOL,const CPU*);
SSR_ORIGINAL(void,ResourceBarrier,List*,UINT,const D3D12_RESOURCE_BARRIER*);
SSR_ORIGINAL(void,CreateDepthView,ID3D12Device*,ID3D12Resource*,const D3D12_DEPTH_STENCIL_VIEW_DESC*,CPU);
SSR_ORIGINAL(void,CopyDescriptors,ID3D12Device*,UINT,const CPU*,const UINT*,UINT,const CPU*,const UINT*,D3D12_DESCRIPTOR_HEAP_TYPE);
SSR_ORIGINAL(HRESULT,CreateCompute,ID3D12Device*,const D3D12_COMPUTE_PIPELINE_STATE_DESC*,REFIID,void**);
SSR_ORIGINAL(HRESULT,CreateStream,ID3D12Device2*,const D3D12_PIPELINE_STATE_STREAM_DESC*,REFIID,void**);
#ifdef SSR_DIAGNOSTIC
SSR_ORIGINAL(void,CreateWritableView,ID3D12Device*,ID3D12Resource*,ID3D12Resource*,const D3D12_UNORDERED_ACCESS_VIEW_DESC*,CPU);
SSR_ORIGINAL(void,ExecuteIndirect,List*,ID3D12CommandSignature*,UINT,ID3D12Resource*,UINT64,ID3D12Resource*,UINT64);
#endif
#undef SSR_ORIGINAL

// Pipelines. An address can be reused, so every creation confirms or clears its entry.
inline void learn(void* pipeline,const D3D12_SHADER_BYTECODE& code) {
    auto p=static_cast<ID3D12PipelineState*>(pipeline);
    auto bytes=static_cast<const unsigned char*>(code.pShaderBytecode);
    const bool match=bytes && code.BytecodeLength>=20 && !std::memcmp(bytes,"DXBC",4) && !std::memcmp(bytes+4,traceShader.data(),16);
    for (auto& slot:tracePipelines) if (slot==p) { if (!match) slot=nullptr; return; }
    if (match) for (auto& slot:tracePipelines) { ID3D12PipelineState* empty=nullptr; if (slot.compare_exchange_strong(empty,p)) return; }
}
inline HRESULT STDMETHODCALLTYPE onCreateCompute(ID3D12Device* d,const D3D12_COMPUTE_PIPELINE_STATE_DESC* desc,REFIID id,void** out) {
    const auto hr=originalCreateCompute(d,desc,id,out);
    if (SUCCEEDED(hr) && desc && out && *out) learn(*out,desc->CS);
    return hr;
}
inline D3D12_SHADER_BYTECODE computeShader(const D3D12_PIPELINE_STATE_STREAM_DESC& desc) {
    auto p=static_cast<const unsigned char*>(desc.pPipelineStateSubobjectStream);
    size_t left=desc.SizeInBytes;
    while (left>=8) {
        UINT tag; std::memcpy(&tag,p,4);
        size_t size=0;
        switch (tag) {
        case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_CS: {
            D3D12_SHADER_BYTECODE code{};
            if (left>=24) std::memcpy(&code,p+8,sizeof(code));
            return code;
        }
        case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_ROOT_SIGNATURE: size=16; break;
        case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_CACHED_PSO: size=24; break;
        case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_NODE_MASK:
        case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_FLAGS: size=8; break;
        default: return {};                   // a graphics pipeline
        }
        if (left<size) break;
        p+=size; left-=size;
    }
    return {};
}
inline HRESULT STDMETHODCALLTYPE onCreateStream(ID3D12Device2* d,const D3D12_PIPELINE_STATE_STREAM_DESC* desc,REFIID id,void** out) {
    const auto hr=originalCreateStream(d,desc,id,out);
    if (SUCCEEDED(hr) && desc && out && *out) learn(*out,computeShader(*desc));
    return hr;
}

inline bool depthTexture(const D3D12_RESOURCE_DESC& d) {
    return d.Dimension==D3D12_RESOURCE_DIMENSION_TEXTURE2D && d.Format==DXGI_FORMAT_R32G8X24_TYPELESS && d.SampleDesc.Count==1 &&
           d.DepthOrArraySize==1 && (d.Flags&D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL);
}
inline bool pyramidTexture(const D3D12_RESOURCE_DESC& d) {
    return d.Dimension==D3D12_RESOURCE_DIMENSION_TEXTURE2D && d.MipLevels>=4 && d.DepthOrArraySize==1 && (d.Flags&D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
}
inline void STDMETHODCALLTYPE onCreateShaderView(ID3D12Device* d,ID3D12Resource* r,const D3D12_SHADER_RESOURCE_VIEW_DESC* desc,CPU h) {
    rawShaderView(d,r,desc,h);
    bool wanted=false;
    if (r && desc && desc->ViewDimension==D3D12_SRV_DIMENSION_TEXTURE2D && !desc->Texture2D.MostDetailedMip && !desc->Texture2D.PlaneSlice) {
        const auto info=r->GetDesc();
        wanted=depthTexture(info) || pyramidTexture(info);
    }
    shaderViews.set(h,r,wanted);
}
inline void STDMETHODCALLTYPE onCreateDepthView(ID3D12Device* d,ID3D12Resource* r,const D3D12_DEPTH_STENCIL_VIEW_DESC* desc,CPU h) {
    originalCreateDepthView(d,r,desc,h);
    depthViews.set(h,r,r && depthTexture(r->GetDesc()));
}

// Marked models. The custom depth pass has no color targets. The stencil value and the target can arrive in either order.
inline void noteMarked(List* list) {
    if (here.stencilList!=list || here.stencil!=marker || here.targets!=list || !here.depth) return;
    if (auto r=depthViews.find(here.depth)) {
        sources.learn(r,notes.epoch);
        here.markedList=list;
        notes.add(list,[](Note& n) { n.seen=true; });
    }
}
// Direct queue lists only. Copies leave the recorded pipeline, bindings and targets untouched.
inline void keepMask(List* list) {
    const auto info=here.maskSource->GetDesc();
    auto mask=world.mask(info.Width,info.Height);
    if (!mask) return;                        // still being prepared
    D3D12_RESOURCE_BARRIER b[3]{};
    for (auto& x:b) x.Type=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b[0].Transition={mask,D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE,D3D12_RESOURCE_STATE_COPY_DEST};
    for (UINT i=0;i<2;++i) b[i+1].Transition={here.maskSource,i,here.after[i],D3D12_RESOURCE_STATE_COPY_SOURCE};
    originalResourceBarrier(list,3,b);
    list->CopyResource(mask,here.maskSource);
    // Return the source through a write state. Going straight from copy source to the engine's read state let the next
    // pass overwrite the source before the copy finished on GeForce RTX 5070 Ti. The software adapter was correct.
    for (auto& x:b) std::swap(x.Transition.StateBefore,x.Transition.StateAfter);
    for (UINT i=0;i<2;++i) b[i+1].Transition.StateAfter=D3D12_RESOURCE_STATE_DEPTH_WRITE;
    originalResourceBarrier(list,3,b);
    for (UINT i=0;i<2;++i) { b[i+1].Transition.StateBefore=D3D12_RESOURCE_STATE_DEPTH_WRITE; b[i+1].Transition.StateAfter=here.after[i]; }
    originalResourceBarrier(list,2,b+1);
    notes.add(list,[&](Note& n) { n.marked=mask; });
}
inline void STDMETHODCALLTYPE onResourceBarrier(List* s,UINT n,const D3D12_RESOURCE_BARRIER* bars) {
    Outer call;
    originalResourceBarrier(s,n,bars);
    if (!call.first) return;
    if (active<=0 && here.markedList!=s) return;
    for (UINT i=0;i<n;++i) {
        const auto& t=bars[i].Transition;
        if (bars[i].Type!=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION || t.StateBefore!=D3D12_RESOURCE_STATE_DEPTH_WRITE ||
            bars[i].Flags!=D3D12_RESOURCE_BARRIER_FLAG_NONE || !sources.current(t.pResource,notes.epoch)) continue;
        if (here.maskList!=s || here.maskSource!=t.pResource) { here.maskList=s; here.maskSource=t.pResource; here.planes=0; }
        for (UINT p=0;p<2;++p) if (t.Subresource==p || t.Subresource==D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES) { here.planes|=1u<<p; here.after[p]=t.StateAfter; }
    }
    if (here.maskList!=s || here.planes!=3) return;
    here.planes=0; here.maskList=nullptr;
    if (here.markedList!=s) ++stats.split;
    here.markedList=nullptr;
    keepMask(s);
}
inline void STDMETHODCALLTYPE onSetStencilRef(List* s,UINT value) {
    Outer call;
    originalSetStencilRef(s,value);
    if (!call.first) return;
    here.stencil=value; here.stencilList=s; here.fresh=true;
    if (value==marker) noteMarked(s);
}
inline void STDMETHODCALLTYPE onSetRenderTargets(List* s,UINT n,const CPU* colors,BOOL contiguous,const CPU* depth) {
    Outer call;
    originalSetRenderTargets(s,n,colors,contiguous,depth);
    if (!call.first) return;
    here.targets=s; here.depth=(!n && depth)?depth->ptr:0;
    // The value outlives its pass. A target set after a pipeline change belongs to the next pass until the value is set again.
    if (here.stencil==marker && here.fresh) noteMarked(s);
}
inline void STDMETHODCALLTYPE onSetPipelineState(List* s,ID3D12PipelineState* p) {
    Outer call;
    originalSetPipelineState(s,p);
    if (!call.first) return;
    here.trace=nullptr;
    here.fresh=false;
    if (p) for (auto& known:tracePipelines) if (known.load(std::memory_order_relaxed)==p) { here.trace=s; break; }
}

// The table of the trace. The water pass is the one that uses a single view for its depth and its history depth.
inline bool replace(List* list,const CPU* from,CPU (&to)[traceInputs]) {
    ++stats.traces;
    if (active<=0) return false;
    Clock clock(stats.record);
    auto scene=shaderViews.find(from[sceneDepthInput].ptr);
    auto pyramid=shaderViews.find(from[pyramidInput].ptr);
    if (!scene || !pyramid) { ++stats.unresolved; return false; }
    const auto depthInfo=scene->GetDesc(),pyramidInfo=pyramid->GetDesc();
    if (!depthTexture(depthInfo) || !pyramidTexture(pyramidInfo)) { ++stats.unresolved; return false; }
    auto target=world.find(depthInfo,pyramidInfo);
    if (!target) { ++stats.waiting; preparation.request(scene,depthInfo,pyramidInfo); return false; }
    std::copy_n(from,traceInputs,to);
    to[sceneDepthInput]=target->depthView;
    to[pyramidInput]=target->pyramidView;
    notes.add(list,[&](Note& n) { n.scene=scene; n.target=target; });
    ++stats.replaced;
    return true;
}
#ifdef SSR_DIAGNOSTIC
inline void STDMETHODCALLTYPE onCreateWritableView(ID3D12Device* d,ID3D12Resource* r,ID3D12Resource* counter,const D3D12_UNORDERED_ACCESS_VIEW_DESC* desc,CPU h) {
    originalCreateWritableView(d,r,counter,desc,h);
    writableViews.set(h,r,r && r->GetDesc().Dimension==D3D12_RESOURCE_DIMENSION_TEXTURE2D);
}
inline void STDMETHODCALLTYPE onExecuteIndirect(List* s,ID3D12CommandSignature* sig,UINT n,ID3D12Resource* args,UINT64 at,ID3D12Resource* count,UINT64 countAt) {
    originalExecuteIndirect(s,sig,n,args,at,count,countAt);
    if (here.traced==s) { here.traced=nullptr; traceOutputs.copy(s,here.outputs); }
}
#endif
inline void STDMETHODCALLTYPE onCopyDescriptors(ID3D12Device* d,UINT nd,const CPU* dest,const UINT* counts,UINT ns,const CPU* src,
                                                const UINT* sizes,D3D12_DESCRIPTOR_HEAP_TYPE type) {
#ifdef SSR_DIAGNOSTIC
    if (here.trace && type==D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV && nd==1 && ns==2 && !sizes)
        for (UINT i=0;i<2;++i) here.outputs[i]=writableViews.find(src[i].ptr);
#endif
    if (here.trace && type==D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV && nd==1 && ns==traceInputs && counts && counts[0]==traceInputs &&
        !sizes && src[sceneDepthInput].ptr==src[historyDepthInput].ptr) {
        CPU to[traceInputs];
        auto list=here.trace;
#ifdef SSR_DIAGNOSTIC
        here.traced=list;
#endif
        here.trace=nullptr;
        if (replace(list,src,to)) { originalCopyDescriptors(d,nd,dest,counts,ns,to,sizes,type); return; }
    }
    originalCopyDescriptors(d,nd,dest,counts,ns,src,sizes,type);
}

inline void STDMETHODCALLTYPE onExecute(ID3D12CommandQueue* q,UINT n,ID3D12CommandList* const* lists) {
    if (!notes.pending) { rawExecute(q,n,lists); return; }
    static bool seen=false;
    static ID3D12Resource* marked=nullptr;    // current frame, touched only by the single submission thread of this queue
    UINT start=0;
    for (UINT i=0;i<n;++i) {
        Note note;
        if (!notes.take(lists[i],note)) continue;
        if (note.seen) { active=keepFrames; seen=true; }
        if (note.marked) marked=note.marked;
        if (!note.target) continue;
        if (i>start) rawExecute(q,i-start,lists+start);
        start=i;
        {
            Clock clock(stats.submit);
            if (marked) {
                const auto info=marked->GetDesc();
                if (info.Width!=note.target->width || info.Height!=note.target->height) { ++stats.mismatched; marked=nullptr; }
            }
            if (!seen) { marked=nullptr; --active; }          // copied, but nothing was marked in this frame
            if (marked) ++stats.masked; else if (seen) ++stats.missing;
            world.build(q,*note.target,note.scene,marked,marker);
        }
        marked=nullptr; seen=false;
        ++notes.epoch;
    }
    rawExecute(q,n-start,lists+start);
}

inline bool hook(void* device) {
    Entries e{};
    if (!entries(device,e)) return false;
    bool ok=true;
    auto add=[&](void* at,auto* detour,auto& original) {
        ok=ok && MH_CreateHook(at,reinterpret_cast<void*>(detour),reinterpret_cast<void**>(&original))==MH_OK && MH_QueueEnableHook(at)==MH_OK;
    };
    add(e.setPipelineState,&onSetPipelineState,originalSetPipelineState);
    add(e.setStencilRef,&onSetStencilRef,originalSetStencilRef);
    add(e.setRenderTargets,&onSetRenderTargets,originalSetRenderTargets);
    add(e.resourceBarrier,&onResourceBarrier,originalResourceBarrier);
    add(e.execute,&onExecute,rawExecute);
    add(e.createShaderView,&onCreateShaderView,rawShaderView);
    add(e.createDepthView,&onCreateDepthView,originalCreateDepthView);
    add(e.copyDescriptors,&onCopyDescriptors,originalCopyDescriptors);
    add(e.createCompute,&onCreateCompute,originalCreateCompute);
    add(e.createStream,&onCreateStream,originalCreateStream);
#ifdef SSR_DIAGNOSTIC
    traceOutputs.open();
    add(e.createWritableView,&onCreateWritableView,originalCreateWritableView);
    add(e.executeIndirect,&onExecuteIndirect,originalExecuteIndirect);
#endif
    return ok && MH_ApplyQueued()==MH_OK;
}
}
