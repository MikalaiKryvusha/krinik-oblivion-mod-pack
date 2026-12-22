#pragma once
// Joins the notes in the order the GPU sees and adds the module's own lists.
//
// Order of the game              Order with a covered world
//   depth with the models          depth, models go to the layer
//   Nanite depth                   Nanite depth
//                                  split: hidden depth, models enter the scene depth
//   model colors                   (waits)
//   Nanite colors                  Nanite colors, hidden pixels included
//                                  restore: hidden colors, motion and mask of the models
//                                  model colors
//   the rest                       the rest
// The color lists move only inside one ExecuteCommandLists call and only when they hold nothing but draws.
#include "recording.hpp"
#include "vtable.hpp"

namespace ssr {
// States of the watched textures between two command lists. Used by the submission thread only.
class States {
    struct Entry { ID3D12Resource* resource=nullptr; State plane[2]{}; UINT64 epoch[2]{}; };
    std::vector<Entry> items;
    Entry& at(ID3D12Resource* r) {
        for (auto& e:items) if (e.resource==r) return e;
        if (items.size()>=64) items.erase(std::min_element(items.begin(),items.end(),[](auto& a,auto& b) { return std::max(a.epoch[0],a.epoch[1])<std::max(b.epoch[0],b.epoch[1]); }));
        items.push_back({r}); return items.back();
    }
public:
    void apply(const std::vector<Change>& changes) {
        for (auto& c:changes) {
            auto& e=at(c.resource);
            for (UINT p=0;p<2;++p) if (c.plane==p || c.plane==all) { e.plane[p]=c.after; e.epoch[p]=c.after==D3D12_RESOURCE_STATE_COMMON?0:epoch.load(); }
        }
    }
    // The engine moves every watched texture in every frame. A state that was not confirmed lately is unknown.
    bool get(ID3D12Resource* r,UINT plane,State& out) {
        for (auto& e:items) if (e.resource==r) { out=e.plane[plane]; return e.epoch[plane] && e.epoch[plane]+3>=epoch; }
        return false;
    }
};

class Submission {
    static constexpr UINT settle=8;           // frames in the inspected order before the module changes anything
    struct Frame {
        ID3D12Resource* depth=nullptr;
        Layer* layer=nullptr;
        bool nanite=false,models=false,split=false,shaded=false,hidden=false;
    } frame;
    View velocity,mask;
    States states;
    std::vector<Note> found;
    std::vector<ID3D12CommandList*> out;
    std::vector<UINT> later;
    UINT good=0;

    State state(ID3D12Resource* r,UINT plane,State expected) {
        State s;
        if (states.get(r,plane,s)) return s;
        ++stats.guessed;
        return expected;
    }
    template<typename F> void add(ID3D12CommandQueue* queue,Timing& cost,bool must,F record) {
        Outer own;                            // the observers ignore the module's own calls
        Lists::Work w;
        if (!lists.begin(queue,w,must)) return;
        record(w);
        if (lists.end(w,cost)) out.push_back(w.list);
    }
    void split(ID3D12CommandQueue* queue) {
        const Surface depth{frame.depth,state(frame.depth,0,D3D12_RESOURCE_STATE_DEPTH_READ|D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE)};
        const auto stencil=state(frame.depth,1,D3D12_RESOURCE_STATE_DEPTH_WRITE);
        add(queue,layers.splitCost,true,[&](const Lists::Work& w) { layers.split(w,*frame.layer,depth,stencil); });
        frame.split=true; frame.hidden=false;
        ++stats.models;
    }
    void restore(ID3D12CommandQueue* queue,const Note& colors) {
        Surface color[maxColors];
        for (UINT i=0;i<colors.count;++i) color[i]={colors.colors[i].resource,state(colors.colors[i].resource,0,D3D12_RESOURCE_STATE_RENDER_TARGET)};
        const Surface v{velocity.resource,state(velocity.resource,0,D3D12_RESOURCE_STATE_RENDER_TARGET)};
        const Surface m{mask.resource,state(mask.resource,0,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE)};
        add(queue,layers.restoreCost,true,[&](const Lists::Work& w) { layers.restore(w,*frame.layer,color,v,m); });
        frame.hidden=true;
        ++stats.hidden;
    }
    // Decides whether the next frames may use the layer. One color call of the main scene arrives per frame.
    void judge(ID3D12CommandQueue* queue,const Note& color,bool ordered) {
        Layout now;
        const auto size=color.color->GetDesc();
        if ((size.Width<<32|size.Height)!=traceSize) return;                  // another view, a portrait for example
        now.width=size.Width; now.height=size.Height; now.colors=color.count;
        for (UINT i=0;i<color.count;++i) now.color[i]=color.colors[i].format;
        now.velocity=velocity.format; now.mask=mask.format;
        for (auto r:{color.color,velocity.resource,mask.resource}) if (r) watched.learn(key(r));
        for (UINT i=0;i<color.count;++i) watched.learn(key(color.colors[i].resource));
        State s;
        bool known=velocity.resource && mask.resource && states.get(velocity.resource,0,s) && states.get(mask.resource,0,s) &&
                   states.get(color.color,0,s) && states.get(color.color,1,s);
        for (UINT i=0;known && i<color.count;++i) known=states.get(color.colors[i].resource,0,s);
        good=ordered && known?std::min(good+1,1000u):0;
        ++stats.frames; if (ordered) ++stats.ordered;
        Layer* layer=nullptr;
        if (good>=settle && marks.any() && lastTrace+30>=epoch && now.supported()) {
            layer=layers.find(now);
            if (!layer) preparation.request(color.color,now);
            else if (!layer->clean) add(queue,layers.splitCost,true,[&](const Lists::Work& w) { layers.clear(w.list,*layer); });
        }
        active=layer;
    }
public:
    void run(ID3D12CommandQueue* queue,UINT n,ID3D12CommandList* const* from) {
        if (!notes.take(n,from,found)) { rawExecute(queue,n,from); return; }
        Clock clock(stats.submit);
        int last=-1; UINT before=0; bool ordered=true; const Note* colors=nullptr;
        for (UINT i=0;i<n;++i) if (found[i].shaded) last=int(i);
        out.clear(); later.clear();
        for (UINT i=0;i<n;++i) {
            auto& x=found[i];
            if (x.models) {
                if (frame.depth!=x.models || frame.split) frame={x.models};
                frame.models=true; frame.layer=x.layer;
            }
            const bool color=x.color && x.color==frame.depth;
            if (color && !colors) colors=&x;
            if (color && int(i)<last) { ++before; ordered=ordered && !x.fixed; }
            if (color && frame.models && !frame.split) split(queue);          // the Nanite depth never came
            if (color && frame.split && !frame.hidden) {
                if (int(i)<last && !x.fixed) { later.push_back(i); continue; }
                if (int(i)<last || !frame.shaded) ++stats.broken;             // the next frames use the original order
                restore(queue,x);
            }
            if (x.target) {
                const auto size=frame.depth?frame.depth->GetDesc():D3D12_RESOURCE_DESC{};
                const bool same=size.Width==x.target->width && size.Height==x.target->height;
                if (frame.hidden && !same) ++stats.mismatched;
                add(queue,world.cost,false,[&](const Lists::Work& w) { world.build(w,*x.target,x.traced,frame.hidden && same?frame.layer->worldDepth.Get():nullptr); });
            }
            out.push_back(from[i]);
            states.apply(x.changes);
            frame.shaded=frame.shaded || x.shaded;
            if (x.nanite) {
                ++epoch;
                velocity=x.velocity; mask=x.mask;
                if (frame.models && frame.depth==x.nanite && !frame.split) split(queue); else frame={x.nanite};
                frame.nanite=true;
            }
            if (int(i)==last && !later.empty()) {
                restore(queue,found[later[0]]);
                for (UINT k:later) out.push_back(from[k]);
            }
        }
        if (colors && (before || !colors->fixed)) { judge(queue,*colors,before && ordered && frame.nanite); frame.nanite=false; }
        rawExecute(queue,UINT(out.size()),out.data());
        lists.submitted(queue);
    }
};
inline Submission submission;

inline void STDMETHODCALLTYPE onExecute(ID3D12CommandQueue* q,UINT n,ID3D12CommandList* const* from) {
    // One direct queue draws the scene. Its calls come from one thread at a time.
    static std::atomic<ID3D12CommandQueue*> direct{nullptr};
    if (notes.pending && direct!=q && q->GetDesc().Type==D3D12_COMMAND_LIST_TYPE_DIRECT) { ID3D12CommandQueue* none=nullptr; direct.compare_exchange_strong(none,q); }
    if (!notes.pending || direct!=q) { rawExecute(q,n,from); return; }
    submission.run(q,n,from);
}

inline bool hook(void* device) {
    Entries e{};
    if (!entries(device,e)) return false;
    bool ok=true;
    auto add=[&](void* at,auto* detour,auto& original) {
        ok=ok && MH_CreateHook(at,reinterpret_cast<void*>(detour),reinterpret_cast<void**>(&original))==MH_OK && MH_QueueEnableHook(at)==MH_OK;
    };
    add(e.reset,&onReset,originalReset);
    add(e.setPipelineState,&onSetPipelineState,originalSetPipelineState);
    add(e.setStencilRef,&onSetStencilRef,originalSetStencilRef);
    add(e.setRenderTargets,&onSetRenderTargets,originalSetRenderTargets);
    add(e.setIndexBuffer,&onSetIndexBuffer,originalSetIndexBuffer);
    add(e.drawIndexed,&onDrawIndexed,originalDrawIndexed);
    add(e.resourceBarrier,&onResourceBarrier,originalResourceBarrier);
    add(e.clearTarget,&onClearTarget,originalClearTarget);
    add(e.clearDepth,&onClearDepth,originalClearDepth);
    add(e.execute,&onExecute,rawExecute);
    add(e.createShaderView,&onCreateShaderView,rawShaderView);
    add(e.createTargetView,&onCreateTargetView,rawTargetView);
    add(e.createDepthView,&onCreateDepthView,rawDepthView);
    add(e.copyDescriptors,&onCopyDescriptors,originalCopyDescriptors);
    add(e.createCompute,&onCreateCompute,originalCreateCompute);
    add(e.createGraphics,&onCreateGraphics,originalCreateGraphics);
    add(e.createStream,&onCreateStream,originalCreateStream);
#ifdef SSR_DIAGNOSTIC
    traceOutputs.open();
    add(e.createWritableView,&onCreateWritableView,originalCreateWritableView);
    add(e.executeIndirect,&onExecuteIndirect,originalExecuteIndirect);
#endif
    return ok && MH_ApplyQueued()==MH_OK;
}
}
