#pragma once
// Observers of the game's command recording. They recognize a few passes and leave notes on their command lists.
//
// The game records on several threads and out of order. An observer therefore never decides about a frame. It only sends
// marked depth draws to the hidden layer, repeats ordinary color draws there, and replaces inputs of the two water traces.
// The submission joins the notes in the order the GPU will see. Everything else passes unchanged.
#include "hidden_light.hpp"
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
#include <vector>

namespace ssr {
#ifdef SSR_DIAGNOSTIC
#define SSR_LEFT_OUT(part) parts.off(Parts::part)
#else
#define SSR_LEFT_OUT(part) false
#endif
using List=ID3D12GraphicsCommandList;
using Pipeline=ID3D12PipelineState;
// Reserved custom stencil value of the first-person models. The game's own objects use 0 in the inspected scenes.
constexpr UINT marker=243;
constexpr UINT traceInputs=15,sceneDepthInput=1,velocityInput=3,pyramidInput=8,historyColorInput=11,translucentColorInput=12,historyDepthInput=14;
// The second trace continues where the first one found nothing. It ends with sixteen steps across the screen that find far
// shores. A step counts only where the stored depth is close to the ray, so a bow in front of a shore hides it here too.
constexpr UINT farInputs=24,farDepth=11,farVelocity=12,farColor=21,farHistoryDepth=22,farPyramid=23;

struct Stats {
    std::atomic<UINT64> traces{0},replaced{0},unresolved{0},waiting{0},mismatched{0};   // water trace
    std::atomic<UINT64> farTraces{0},farReplaced{0},farAlone{0};                        // its continuation
    std::atomic<UINT64> frames{0},ordered{0},models{0},hidden{0},finished{0},broken{0},guessed{0};  // hidden layer
    std::atomic<UINT64> late{0},torn{0};      // frames whose Nanite colors came in a later call, expected and not expected
    Timing record,submit;                     // CPU ticks of QueryPerformanceCounter
    std::atomic<const char*> layer{"no frame yet"};                                     // what the last frame decided
    std::atomic<UINT64> retreat{0};           // last unexpected frame: color list, last Nanite list, lists of the call, flags
    std::atomic<UINT64> formats{0};           // scene formats, one byte each: colors, velocity, mask
};
inline Stats stats;
inline std::atomic<UINT64> epoch{1};          // submitted frames
inline std::atomic<UINT64> lastTrace{0};      // epoch of the last recorded water trace
inline std::atomic<UINT64> traceSize{0};      // width and height of its depth
inline std::atomic<ID3D12Resource*> historyColor{nullptr};   // the finished color of the last frame, input of the trace
inline std::atomic<Layer*> active{nullptr};   // set by the submission while the frame order is the inspected one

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

// Pipelines are recognized by the identifier of their shader container, Steam 1.512.105.0.
using Identifier=std::array<unsigned char,16>;
enum class Pass:unsigned char { other,trace,naniteDepth,naniteMaterial,farTrace };
constexpr UINT shaderCount=4;
inline Identifier shaders[shaderCount]{
    {0x63,0xee,0x6e,0xdb,0xe0,0x63,0x5b,0xb1,0x12,0xd9,0x8c,0xfc,0x76,0xe3,0x40,0x48},   // ReflectionTraceScreenTexturesCS #743
    {0xd3,0xaa,0xf4,0xab,0x7b,0x9f,0x22,0x58,0x91,0x42,0x5f,0x00,0x8b,0x87,0xbf,0x90},   // EmitSceneDepthPS
    {0x41,0x62,0xf2,0x2f,0xcc,0xb6,0xe0,0xc3,0x6e,0x8c,0x3d,0x6f,0x43,0x7c,0x74,0xda},   // EmitMaterialDepthPS
    {0x5e,0x1e,0xd5,0x72,0x55,0xb9,0x15,0xb7,0x6c,0x2d,0x9d,0x0c,0xb2,0x12,0xb3,0x53},   // ReflectionTraceVoxelsCS
};
inline std::atomic<Pipeline*> pipelines[shaderCount][4]{};
inline Pass passOf(Pipeline* p) {
    if (p) for (UINT i=0;i<shaderCount;++i) for (auto& slot:pipelines[i]) if (slot.load(std::memory_order_relaxed)==p) return Pass(i+1);
    return Pass::other;
}
// An address can be reused, so every creation confirms or clears its entry.
inline void learn(void* created,const D3D12_SHADER_BYTECODE& code) {
    auto p=static_cast<Pipeline*>(created);
    auto bytes=static_cast<const unsigned char*>(code.pShaderBytecode);
    const bool container=bytes && code.BytecodeLength>=20 && !std::memcmp(bytes,"DXBC",4);
    for (UINT i=0;i<shaderCount;++i) {
        const bool match=container && !std::memcmp(bytes+4,shaders[i].data(),16);
        bool present=false;
        for (auto& slot:pipelines[i]) if (slot==p) { present=true; if (!match) slot=nullptr; }
        if (match && !present) for (auto& slot:pipelines[i]) { Pipeline* empty=nullptr; if (slot.compare_exchange_strong(empty,p)) break; }
    }
}
// Pixel or compute shader of a pipeline stream. Tag and value pairs, each aligned to a pointer.
inline D3D12_SHADER_BYTECODE shaderOf(const D3D12_PIPELINE_STATE_STREAM_DESC& desc) {
    constexpr auto room=[](size_t size,size_t align) { return ((align>4?8:4)+size+7)&~size_t(7); };
    auto p=static_cast<const unsigned char*>(desc.pPipelineStateSubobjectStream);
    size_t left=desc.SizeInBytes;
    while (left>=8) {
        UINT tag; std::memcpy(&tag,p,4);
        size_t size=0;
        switch (tag) {
        case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_PS:
        case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_CS: {
            D3D12_SHADER_BYTECODE code{};
            if (left>=24) std::memcpy(&code,p+8,sizeof(code));
            return code;
        }
        case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_ROOT_SIGNATURE: size=room(8,8); break;
        case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_VS: case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_DS: case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_HS:
        case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_GS: case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_AS: case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_MS:
            size=room(sizeof(D3D12_SHADER_BYTECODE),8); break;
        case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_STREAM_OUTPUT: size=room(sizeof(D3D12_STREAM_OUTPUT_DESC),8); break;
        case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_BLEND: size=room(sizeof(D3D12_BLEND_DESC),4); break;
        case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_RASTERIZER: size=room(sizeof(D3D12_RASTERIZER_DESC),4); break;
        case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_DEPTH_STENCIL: size=room(sizeof(D3D12_DEPTH_STENCIL_DESC),4); break;
        case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_DEPTH_STENCIL1: size=room(sizeof(D3D12_DEPTH_STENCIL_DESC1),4); break;
        case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_INPUT_LAYOUT: size=room(sizeof(D3D12_INPUT_LAYOUT_DESC),8); break;
        case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_RENDER_TARGET_FORMATS: size=room(sizeof(D3D12_RT_FORMAT_ARRAY),4); break;
        case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_SAMPLE_DESC: size=room(sizeof(DXGI_SAMPLE_DESC),4); break;
        case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_CACHED_PSO: size=room(sizeof(D3D12_CACHED_PIPELINE_STATE),8); break;
        case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_VIEW_INSTANCING: size=room(sizeof(D3D12_VIEW_INSTANCING_DESC),8); break;
        case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_SAMPLE_MASK: case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_IB_STRIP_CUT_VALUE:
        case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_PRIMITIVE_TOPOLOGY: case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_DEPTH_STENCIL_FORMAT:
        case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_NODE_MASK: case D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_FLAGS: size=8; break;
        default: return {};
        }
        if (left<size) break;
        p+=size; left-=size;
    }
    return {};
}

// Views the passes are recognized by. A reused handle drops its old meaning.
struct View { ID3D12Resource* resource=nullptr; DXGI_FORMAT format=DXGI_FORMAT_UNKNOWN; };
class Views {
    std::shared_mutex lock;
    std::unordered_map<SIZE_T,View> known;
public:
    void set(CPU h,View v,bool wanted) {
        if (!wanted) {
            std::shared_lock read(lock);
            if (!known.contains(h.ptr)) return;
        }
        std::unique_lock write(lock);
        if (wanted) known[h.ptr]=v; else known.erase(h.ptr);
    }
    View find(SIZE_T h) {
        std::shared_lock read(lock);
        auto i=known.find(h);
        return i==known.end()?View{}:i->second;
    }
};
inline Views shaderViews,depthViews,targetViews;

// Small tables shared by the recording threads. An entry that was not seen lately no longer counts, because its address can
// belong to something else by now.
template<UINT size,UINT64 age> class Recent {
    struct Entry { std::atomic<UINT64> key{0},epoch{0}; };
    Entry items[size];
    // Most questions are about something that was never learned. One bit answers them without a walk through the table.
    std::atomic<UINT64> seen[16]{};
    static UINT bit(UINT64 key) { return UINT((key*0x9e3779b97f4a7c15ull)>>54); }
public:
    void learn(UINT64 key) {
        const UINT64 now=epoch;
        seen[bit(key)>>6].fetch_or(1ull<<(bit(key)&63),std::memory_order_relaxed);
        Entry* oldest=&items[0];
        for (auto& e:items) {
            if (e.key==key) { e.epoch=now; return; }
            if (e.epoch<oldest->epoch) oldest=&e;
        }
        oldest->key=key; oldest->epoch=now;
    }
    bool has(UINT64 key) const {
        if (!(seen[bit(key)>>6].load(std::memory_order_relaxed)>>(bit(key)&63)&1)) return false;
        for (auto& e:items) if (e.key.load(std::memory_order_relaxed)==key) return e.epoch+age>=epoch;
        return false;
    }
    bool any() const { for (auto& e:items) if (e.key && e.epoch+age>=epoch) return true; return false; }
};
inline UINT64 key(const void* p) { return UINT64(reinterpret_cast<uintptr_t>(p)); }
// Part of an index buffer that a marked model draws. All passes of the frame use the same part for the same mesh.
inline UINT64 key(UINT64 buffer,UINT count,UINT first,INT base) {
    UINT64 h=1469598103934665603ull;
    for (UINT64 x:{buffer,UINT64(count),UINT64(first),UINT64(UINT(base))}) { h^=x; h*=1099511628211ull; h^=h>>29; }
    return h|1;
}
inline Recent<64,8> marks;
inline Recent<8,16> materialDepths;
inline Recent<48,64> watched;                 // textures whose transitions the submission has to know

// Scene depth with its velocity, learned from the pass that writes the Nanite depth. The engine alternates between two.
class Scenes {
    struct Entry { std::atomic<ID3D12Resource*> depth{nullptr},velocity{nullptr}; std::atomic<UINT64> epoch{0}; };
    Entry items[8];
public:
    void learn(ID3D12Resource* depth,ID3D12Resource* velocity) {
        Entry* oldest=&items[0];
        for (auto& e:items) {
            if (e.depth==depth) { e.velocity=velocity; e.epoch=epoch.load(); return; }
            if (e.epoch<oldest->epoch) oldest=&e;
        }
        oldest->velocity=velocity; oldest->epoch=epoch.load(); oldest->depth=depth;
    }
    // False for a texture that is no scene depth.
    bool find(ID3D12Resource* depth,ID3D12Resource*& velocity) const {
        for (auto& e:items) if (e.depth.load(std::memory_order_relaxed)==depth) { velocity=e.velocity; return e.epoch+16>=epoch; }
        return false;
    }
};
inline Scenes scenes;

struct Change { ID3D12Resource* resource; UINT plane; State after; };
struct Note {
    ID3D12CommandList* list=nullptr;
    UINT64 epoch=0;
    ID3D12Resource* models=nullptr;           // scene depth whose marked draws went to the layer
    bool open=false;                          // a marked model went into the scene depth itself
    Layer* layer=nullptr;
    ID3D12Resource* nanite=nullptr;           // scene depth that receives the Nanite depth here
    View velocity,mask;
    ID3D12Resource* material=nullptr;         // depth that tells Nanite the material of a pixel
    ID3D12Resource* color=nullptr;            // scene depth of ordinary color draws
    View colors[maxColors]; UINT count=0;
    bool fixed=false;                         // the list holds more than draws and cannot move
    bool shaded=false;                        // Nanite color draws
    ID3D12Resource* traced=nullptr; Target* target=nullptr;
    ID3D12Resource* finished=nullptr;         // source of the copy into the color history
    std::vector<Change> changes;
};
class Notes {
    std::mutex lock;
    std::vector<Note> items;
    auto at(ID3D12CommandList* list) { return std::find_if(items.begin(),items.end(),[&](const Note& n) { return n.list==list; }); }
public:
    std::atomic<UINT> pending{0};
    template<typename F> void add(ID3D12CommandList* list,F change) {
        std::lock_guard hold(lock);
        auto i=at(list);
        if (i==items.end()) { items.push_back({}); i=items.end()-1; i->list=list; }
        i->epoch=epoch; change(*i);
        pending=UINT(items.size());
    }
    // A list that is recorded again was submitted or thrown away.
    void drop(ID3D12CommandList* list) {
        if (!pending) return;
        std::lock_guard hold(lock);
        auto i=at(list);
        if (i!=items.end()) { items.erase(i); pending=UINT(items.size()); }
    }
    bool holds(UINT n,ID3D12CommandList* const* from) {
        std::lock_guard hold(lock);
        for (UINT k=0;k<n;++k) if (at(from[k])!=items.end()) return true;
        return false;
    }
    bool take(UINT n,ID3D12CommandList* const* from,std::vector<Note>& out) {
        out.clear(); out.resize(n);
        if (!pending) return false;
        std::lock_guard hold(lock);
        bool any=false;
        for (UINT k=0;k<n && !items.empty();++k) {
            auto i=at(from[k]);
            if (i==items.end()) continue;
            out[k]=std::move(*i); items.erase(i); any=true;
        }
        pending=UINT(items.size());
        return any;
    }
};
inline Notes notes;

// Preparation of pipelines and textures on its own thread. The renderer posts a request and keeps the original order
// until the answer is published. A refused request stays refused.
class Preparation {
    std::mutex lock;
    std::condition_variable wake;
    ComPtr<ID3D12Device> device;
    D3D12_RESOURCE_DESC depth{},pyramid{};
    Layout layout;
    std::atomic<bool> targetBusy{false},layerBusy{false};
    bool wantTarget=false,wantLayer=false,started=false,failed=false;
    template<typename F> void post(ID3D12Resource* any,F fill) {
        std::lock_guard hold(lock);
        if (!device && FAILED(any->GetDevice(IID_PPV_ARGS(&device)))) return;
        fill(); wake.notify_one();
    }
public:
    std::atomic<UINT64> prepared{0},milliseconds{0};
    void request(ID3D12Resource* any,const D3D12_RESOURCE_DESC& d,const D3D12_RESOURCE_DESC& p) {
        if (!targetBusy.exchange(true)) post(any,[&] { depth=d; pyramid=p; wantTarget=true; });
    }
    void request(ID3D12Resource* any,const Layout& l) {
        if (!layerBusy.exchange(true)) post(any,[&] { layout=l; wantLayer=true; });
    }
    // Returns after a request was served or the period passed.
    void serve(DWORD period) {
        std::unique_lock hold(lock);
        if (!wake.wait_for(hold,std::chrono::milliseconds(period),[&]{ return wantTarget || wantLayer; })) return;
        const auto begin=GetTickCount64();
        if (!started && !failed) { started=lists.start(device.Get()) && layers.start(device.Get()) && light.start(device.Get()) && world.start(device.Get()); failed=!started; }
        const bool first=wantLayer;
        const Layout l=layout;
        const auto d=depth,p=pyramid;
        if (first) wantLayer=false; else wantTarget=false;
        hold.unlock();                        // creation takes long, the renderer must not wait for this lock
        if (started && (first?layers.add(l):world.add(d,p))) {
            milliseconds=GetTickCount64()-begin;
            ++prepared; (first?layerBusy:targetBusy)=false;
        }
    }
};
inline Preparation preparation;

enum class Role:unsigned char { other,custom,depth,color };
struct Recording {
    int nested;
    // Targets of the list that this thread records.
    List* list; Role role; UINT count; bool hasDepth; CPU colors[8],depthTarget; ID3D12Resource* depth; Layer* layer;
    List* pipelineList; Pass pass;
    List* stencilList; UINT stencil; bool fresh,marking;
    List* indexList; UINT64 index;
    List* busyList;                           // holds a transition or a clear since its reset
    // What the first water trace of a list received. The second one follows in the same list.
    struct { List* list; ID3D12Resource* scene; Target* target; Layer* layer; } traced;
};
inline thread_local Recording here{};
// A layer above the runtime can forward to the same entry point. Only the outer call carries the game's objects.
struct Outer {
    const bool first;
    Outer():first(!here.nested++) {}
    ~Outer() { --here.nested; }
};

#define SSR_ORIGINAL(R,N,...) inline R (STDMETHODCALLTYPE* original##N)(__VA_ARGS__)=nullptr
SSR_ORIGINAL(HRESULT,Reset,List*,ID3D12CommandAllocator*,Pipeline*);
SSR_ORIGINAL(void,SetPipelineState,List*,Pipeline*);
SSR_ORIGINAL(void,SetStencilRef,List*,UINT);
SSR_ORIGINAL(void,SetRenderTargets,List*,UINT,const CPU*,BOOL,const CPU*);
SSR_ORIGINAL(void,SetIndexBuffer,List*,const D3D12_INDEX_BUFFER_VIEW*);
SSR_ORIGINAL(void,DrawIndexed,List*,UINT,UINT,UINT,INT,UINT);
SSR_ORIGINAL(void,ResourceBarrier,List*,UINT,const D3D12_RESOURCE_BARRIER*);
SSR_ORIGINAL(void,CopyResource,List*,ID3D12Resource*,ID3D12Resource*);
SSR_ORIGINAL(void,ClearTarget,List*,CPU,const FLOAT*,UINT,const D3D12_RECT*);
SSR_ORIGINAL(void,ClearDepth,List*,CPU,D3D12_CLEAR_FLAGS,FLOAT,UINT8,UINT,const D3D12_RECT*);
SSR_ORIGINAL(void,CopyDescriptors,ID3D12Device*,UINT,const CPU*,const UINT*,UINT,const CPU*,const UINT*,D3D12_DESCRIPTOR_HEAP_TYPE);
SSR_ORIGINAL(HRESULT,CreateCompute,ID3D12Device*,const D3D12_COMPUTE_PIPELINE_STATE_DESC*,REFIID,void**);
SSR_ORIGINAL(HRESULT,CreateGraphics,ID3D12Device*,const D3D12_GRAPHICS_PIPELINE_STATE_DESC*,REFIID,void**);
SSR_ORIGINAL(HRESULT,CreateStream,ID3D12Device2*,const D3D12_PIPELINE_STATE_STREAM_DESC*,REFIID,void**);
#undef SSR_ORIGINAL

inline HRESULT STDMETHODCALLTYPE onCreateCompute(ID3D12Device* d,const D3D12_COMPUTE_PIPELINE_STATE_DESC* desc,REFIID id,void** out) {
    const auto hr=originalCreateCompute(d,desc,id,out);
    if (SUCCEEDED(hr) && desc && out && *out) learn(*out,desc->CS);
    return hr;
}
inline HRESULT STDMETHODCALLTYPE onCreateGraphics(ID3D12Device* d,const D3D12_GRAPHICS_PIPELINE_STATE_DESC* desc,REFIID id,void** out) {
    const auto hr=originalCreateGraphics(d,desc,id,out);
    if (SUCCEEDED(hr) && desc && out && *out) learn(*out,desc->PS);
    return hr;
}
inline HRESULT STDMETHODCALLTYPE onCreateStream(ID3D12Device2* d,const D3D12_PIPELINE_STATE_STREAM_DESC* desc,REFIID id,void** out) {
    const auto hr=originalCreateStream(d,desc,id,out);
    if (SUCCEEDED(hr) && desc && out && *out) learn(*out,shaderOf(*desc));
    return hr;
}

inline bool flat(const D3D12_RESOURCE_DESC& d) { return d.Dimension==D3D12_RESOURCE_DIMENSION_TEXTURE2D && d.SampleDesc.Count==1 && d.DepthOrArraySize==1; }
inline bool depthTexture(const D3D12_RESOURCE_DESC& d) { return flat(d) && d.Format==DXGI_FORMAT_R32G8X24_TYPELESS && (d.Flags&D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL); }
inline bool colorTexture(const D3D12_RESOURCE_DESC& d) {
    return flat(d) && d.MipLevels==1 && (d.Format==DXGI_FORMAT_R16G16B16A16_FLOAT || d.Format==DXGI_FORMAT_R16G16B16A16_TYPELESS || d.Format==DXGI_FORMAT_R11G11B10_FLOAT);
}
inline bool pyramidTexture(const D3D12_RESOURCE_DESC& d) { return flat(d) && d.MipLevels>=4 && (d.Flags&D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS); }
inline void STDMETHODCALLTYPE onCreateShaderView(ID3D12Device* d,ID3D12Resource* r,const D3D12_SHADER_RESOURCE_VIEW_DESC* desc,CPU h) {
    rawShaderView(d,r,desc,h);
    bool wanted=false;
    if (r && desc && desc->ViewDimension==D3D12_SRV_DIMENSION_TEXTURE2D && !desc->Texture2D.MostDetailedMip && !desc->Texture2D.PlaneSlice) {
        const auto info=r->GetDesc();
        wanted=depthTexture(info) || pyramidTexture(info) || colorTexture(info);
    }
    shaderViews.set(h,{r,desc?desc->Format:DXGI_FORMAT_UNKNOWN},wanted);
}
inline void STDMETHODCALLTYPE onCreateDepthView(ID3D12Device* d,ID3D12Resource* r,const D3D12_DEPTH_STENCIL_VIEW_DESC* desc,CPU h) {
    rawDepthView(d,r,desc,h);
    depthViews.set(h,{r,depthFormat},r && depthTexture(r->GetDesc()));
}
inline void STDMETHODCALLTYPE onCreateTargetView(ID3D12Device* d,ID3D12Resource* r,const D3D12_RENDER_TARGET_VIEW_DESC* desc,CPU h) {
    rawTargetView(d,r,desc,h);
    bool wanted=false; auto format=DXGI_FORMAT_UNKNOWN;
    if (r && (!desc || (desc->ViewDimension==D3D12_RTV_DIMENSION_TEXTURE2D && !desc->Texture2D.MipSlice && !desc->Texture2D.PlaneSlice))) {
        const auto info=r->GetDesc();
        format=desc && desc->Format!=DXGI_FORMAT_UNKNOWN?desc->Format:info.Format;
        wanted=flat(info) && info.MipLevels==1;
    }
    targetViews.set(h,{r,format},wanted);
}

inline HRESULT STDMETHODCALLTYPE onReset(List* s,ID3D12CommandAllocator* a,Pipeline* p) {
    Outer call;
    const auto hr=originalReset(s,a,p);
    if (!call.first) return hr;
    notes.drop(s);
    if (here.list==s) here.list=nullptr;
    if (here.stencilList==s) here.stencilList=nullptr;
    if (here.indexList==s) here.indexList=nullptr;
    if (here.busyList==s) here.busyList=nullptr;
    if (here.traced.list==s) here.traced.list=nullptr;
    here.pipelineList=s; here.pass=passOf(p);
    return hr;
}
inline void STDMETHODCALLTYPE onSetPipelineState(List* s,Pipeline* p) {
    Outer call;
    originalSetPipelineState(s,p);
    if (!call.first) return;
    here.pipelineList=s; here.pass=passOf(p);
    here.fresh=false;
}
inline void STDMETHODCALLTYPE onSetStencilRef(List* s,UINT value) {
    Outer call;
    originalSetStencilRef(s,value);
    if (!call.first) return;
    here.stencilList=s; here.stencil=value; here.fresh=true;
    here.marking=value==marker && here.list==s && here.role==Role::custom;
}
inline void STDMETHODCALLTYPE onSetIndexBuffer(List* s,const D3D12_INDEX_BUFFER_VIEW* v) {
    Outer call;
    originalSetIndexBuffer(s,v);
    if (call.first) { here.indexList=s; here.index=v?v->BufferLocation:0; }
}
inline void STDMETHODCALLTYPE onSetRenderTargets(List* s,UINT n,const CPU* colors,BOOL contiguous,const CPU* depth) {
    Outer call;
    originalSetRenderTargets(s,n,colors,contiguous,depth);
    if (!call.first) return;
    here.list=s; here.role=Role::other; here.layer=nullptr; here.depth=nullptr; here.marking=false;
    here.count=std::min(n,8u); here.hasDepth=depth!=nullptr;
    if (!depth) return;
    here.depthTarget=*depth;
    here.depth=depthViews.find(depth->ptr).resource;
    if (!here.depth) return;
    static const UINT step=[](List* l) { ComPtr<ID3D12Device> d; return SUCCEEDED(l->GetDevice(IID_PPV_ARGS(&d)))?d->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV):0; }(s);
    for (UINT i=0;i<here.count;++i) here.colors[i]=contiguous?CPU{colors[0].ptr+SIZE_T(i)*step}:colors[i];
    ID3D12Resource* velocity=nullptr;
    const bool scene=scenes.find(here.depth,velocity);
    if (!n) {
        // The custom depth pass has no color targets. The stencil value and the target arrive in either order. The value
        // outlives its pass, so an old one does not count after a pipeline change.
        if (!scene) { here.role=Role::custom; here.marking=here.stencilList==s && here.stencil==marker && here.fresh; }
        return;
    }
    if (!scene) {
        if (n>=minColors && materialDepths.has(key(here.depth))) notes.add(s,[](Note& x) { x.shaded=true; });
        return;
    }
    View seen[8];
    for (UINT i=0;i<here.count;++i) seen[i]=targetViews.find(here.colors[i].ptr);
    auto layer=active.load();
    if (layer) {
        const auto size=here.depth->GetDesc();
        if (size.Width!=layer->layout.width || size.Height!=layer->layout.height) layer=nullptr;
    }
    if (n==1 && seen[0].resource==velocity) {
        here.role=Role::depth;
        here.layer=layer;
    } else if (n>=minColors && n<=maxColors) {
        here.role=Role::color;
        bool plain=true,same=layer && layer->layout.colors==n;
        for (UINT i=0;i<n;++i) {
            plain=plain && seen[i].resource && seen[i].resource!=velocity;
            same=same && seen[i].format==layer->layout.color[i];
        }
        here.layer=plain && same?layer:nullptr;
        const bool busy=here.busyList==s || !plain;
        notes.add(s,[&](Note& x) { x.color=here.depth; x.count=n; std::copy_n(seen,n,x.colors); x.fixed=x.fixed || busy; });
    }
}
inline void busy(List* s) {
    here.busyList=s;
    if (here.list==s && here.role==Role::color) notes.add(s,[](Note& x) { x.fixed=true; });
}
inline void STDMETHODCALLTYPE onCopyResource(List* s,ID3D12Resource* to,ID3D12Resource* from) {
    Outer call;
    originalCopyResource(s,to,from);
    if (!call.first) return;
    busy(s);
    if (to && to==historyColor) notes.add(s,[&](Note& x) { x.finished=from; });
}
inline void STDMETHODCALLTYPE onClearTarget(List* s,CPU h,const FLOAT* c,UINT n,const D3D12_RECT* r) {
    Outer call;
    originalClearTarget(s,h,c,n,r);
    if (call.first) busy(s);
}
inline void STDMETHODCALLTYPE onClearDepth(List* s,CPU h,D3D12_CLEAR_FLAGS f,FLOAT d,UINT8 v,UINT n,const D3D12_RECT* r) {
    Outer call;
    originalClearDepth(s,h,f,d,v,n,r);
    if (call.first) busy(s);
}
inline void STDMETHODCALLTYPE onResourceBarrier(List* s,UINT n,const D3D12_RESOURCE_BARRIER* bars) {
    Outer call;
    originalResourceBarrier(s,n,bars);
    if (!call.first) return;
    busy(s);
    for (UINT i=0;i<n;++i) {
        const auto& t=bars[i].Transition;
        if (bars[i].Type!=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION || !watched.has(key(t.pResource))) continue;
        // The first half of a split transition leaves the texture between two states. Zero marks that as unknown.
        const auto after=bars[i].Flags==D3D12_RESOURCE_BARRIER_FLAG_BEGIN_ONLY?D3D12_RESOURCE_STATE_COMMON:t.StateAfter;
        notes.add(s,[&](Note& x) { x.changes.push_back({t.pResource,t.Subresource,after}); });
    }
}
inline void setTargets(List* s) { originalSetRenderTargets(s,here.count,here.colors,FALSE,here.hasDepth?&here.depthTarget:nullptr); }
inline void STDMETHODCALLTYPE onDrawIndexed(List* s,UINT n,UINT instances,UINT first,INT base,UINT offset) {
    Outer call;
    if (!call.first || here.list!=s || !here.depth) { originalDrawIndexed(s,n,instances,first,base,offset); return; }
    if (here.pipelineList==s && here.pass==Pass::naniteDepth && here.count==2) {
        const auto mask=targetViews.find(here.colors[0].ptr),velocity=targetViews.find(here.colors[1].ptr);
        scenes.learn(here.depth,velocity.resource);
        notes.add(s,[&](Note& x) { x.nanite=here.depth; x.mask=mask; x.velocity=velocity; });
    } else if (here.pipelineList==s && here.pass==Pass::naniteMaterial) {
        materialDepths.learn(key(here.depth));
        notes.add(s,[&](Note& x) { x.material=here.depth; });
    } else if (here.role==Role::custom && here.marking && here.indexList==s) {
        marks.learn(key(here.index,n,first,base));
    } else if (here.role==Role::depth && here.indexList==s && marks.has(key(here.index,n,first,base))) {
        if (!here.layer) {
            notes.add(s,[](Note& x) { x.open=true; });
            originalDrawIndexed(s,n,instances,first,base,offset);
            return;
        }
        // The model waits in the layer. The submission puts it into the scene depth after Nanite.
        originalSetRenderTargets(s,1,&here.layer->modelVelocityTarget,FALSE,&here.layer->modelDepthTarget);
        originalDrawIndexed(s,n,instances,first,base,offset);
        setTargets(s);
        notes.add(s,[&](Note& x) { x.models=here.depth; x.layer=here.layer; });
        return;
    } else if (here.role==Role::color && here.layer && !(here.indexList==s && marks.has(key(here.index,n,first,base)))) {
        // Once more for the covered pixels. The depth test of the game lets nearer surfaces pass too, so the models
        // themselves stay out by their marks. Everywhere else the hidden depth is 1 and rejects the draw.
        originalDrawIndexed(s,n,instances,first,base,offset);
        if (SSR_LEFT_OUT(secondDraw)) return;
        originalSetRenderTargets(s,here.count,here.layer->colorTargets,FALSE,&here.layer->worldDepthTarget);
        originalDrawIndexed(s,n,instances,first,base,offset);
        setTargets(s);
        return;
    }
    originalDrawIndexed(s,n,instances,first,base,offset);
}

// The table of the trace. The water pass is the one that uses a single view for its depth and its history depth.
inline bool replace(List* list,const CPU* from,CPU (&to)[traceInputs]) {
    ++stats.traces;
    Clock clock(stats.record);
    auto scene=shaderViews.find(from[sceneDepthInput].ptr).resource;
    auto pyramid=shaderViews.find(from[pyramidInput].ptr).resource;
    if (!scene || !pyramid) { ++stats.unresolved; return false; }
    const auto depthInfo=scene->GetDesc(),pyramidInfo=pyramid->GetDesc();
    lastTrace=epoch.load(); traceSize=depthInfo.Width<<32|depthInfo.Height;
    historyColor=shaderViews.find(from[historyColorInput].ptr).resource;
    const auto layer=active.load();
    if (!layer || layer->layout.width!=depthInfo.Width || layer->layout.height!=depthInfo.Height || SSR_LEFT_OUT(traces)) return false;
    if (!depthTexture(depthInfo) || !pyramidTexture(pyramidInfo)) { ++stats.unresolved; return false; }
    auto target=world.find(depthInfo,pyramidInfo);
    if (!target) { ++stats.waiting; preparation.request(scene,depthInfo,pyramidInfo); return false; }
    notes.add(list,[&](Note& n) { n.traced=scene; n.target=target; n.layer=layer; });
    // The color belongs to the frame before. Without it the ray would pass the bow and find the bow's own color behind it.
    if (layer->previousEpoch+2<=epoch) { ++stats.waiting; return false; }
    std::copy_n(from,traceInputs,to);
    to[sceneDepthInput]=to[historyDepthInput]=target->depthView;             // the game uses one view for both
    to[pyramidInput]=target->pyramidView;
    to[velocityInput]=layer->velocityView;
    to[historyColorInput]=layer->previousView;
    // The game binds the same picture a second time for its search along translucent surfaces.
    if (shaderViews.find(from[translucentColorInput].ptr).resource==historyColor) to[translucentColorInput]=layer->previousView;
    here.traced={list,scene,target,layer};
    ++stats.replaced;
    return true;
}
// The table of the second trace. The submission has built everything for the first one, which stands before it in the list.
// The same depth tells the water apart from the opaque surfaces.
inline bool replaceFar(List* list,const CPU* from,CPU (&to)[farInputs]) {
    ++stats.farTraces;
    const auto& t=here.traced;
    const auto pyramid=shaderViews.find(from[farPyramid].ptr).resource;
    if (t.list!=list || !pyramid || shaderViews.find(from[farDepth].ptr).resource!=t.scene) { ++stats.farAlone; return false; }
    const auto d=pyramid->GetDesc();
    if (d.Width!=t.target->pyramidWidth || d.Height!=t.target->pyramidHeight) { ++stats.farAlone; return false; }
    std::copy_n(from,farInputs,to);
    to[farDepth]=to[farHistoryDepth]=t.target->depthView;
    to[farPyramid]=t.target->furthestView;
    to[farVelocity]=t.layer->velocityView;
    to[farColor]=t.layer->previousView;
    ++stats.farReplaced;
    return true;
}
inline void STDMETHODCALLTYPE onCopyDescriptors(ID3D12Device* d,UINT nd,const CPU* dest,const UINT* counts,UINT ns,const CPU* src,
                                                const UINT* sizes,D3D12_DESCRIPTOR_HEAP_TYPE type) {
    // The engine copies the whole table right after it sets the pipeline of the trace.
    if (here.pass==Pass::trace && type==D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV && nd==1 && !sizes) {
        if (ns==traceInputs && counts && counts[0]==traceInputs && src[sceneDepthInput].ptr==src[historyDepthInput].ptr) {
            CPU to[traceInputs];
            const auto list=here.pipelineList;
            here.pass=Pass::other;
            if (replace(list,src,to)) { originalCopyDescriptors(d,nd,dest,counts,ns,to,sizes,type); return; }
        }
    }
    if (here.pass==Pass::farTrace && type==D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV && nd==1 && !sizes) {
        if (ns==farInputs && counts && counts[0]==farInputs) {
            CPU to[farInputs];
            here.pass=Pass::other;
            if (replaceFar(here.pipelineList,src,to)) { originalCopyDescriptors(d,nd,dest,counts,ns,to,sizes,type); return; }
        }
    }
    originalCopyDescriptors(d,nd,dest,counts,ns,src,sizes,type);
}
}
