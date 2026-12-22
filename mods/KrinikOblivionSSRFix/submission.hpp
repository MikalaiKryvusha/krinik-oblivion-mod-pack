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
//
// About one frame in a hundred the Nanite colors, or a part of them, come one call later. Nothing can move across calls.
// Such a frame keeps the order of the game: the covered pixels leave the material depth, so the models stay on top. The
// water still gets the hidden depth of this frame, with the surface of the hidden world from the frame before.
#include "recording.hpp"
#include "vtable.hpp"
#include <utility>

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
    static constexpr UINT patience=8;         // late frames in a row before it gives up
    struct Frame {
        ID3D12Resource* depth=nullptr;
        Layer* layer=nullptr;
        bool nanite=false,models=false,split=false,hidden=false,cleared=false,late=false,surveyed=false;
        UINT shaded=0;                        // Nanite color lists seen so far
    } frame;
    UINT usual=0,lateRow=0;                   // Nanite color lists of the last frame, late frames in a row
    View velocity,mask,surfaces[maxColors];
    ID3D12Resource* material=nullptr;
    States states;
    std::vector<Note> found;
    std::vector<ID3D12CommandList*> out;
    std::vector<UINT> later;
    UINT good=0;
    bool open=false;                          // the picture in work shows a model in front of the world
    UINT64 since=0;                           // frame that switched the layer on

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
    // A new frame starts with its first depth list.
    void begin(ID3D12Resource* depth) { if (frame.shaded) usual=frame.shaded; frame={depth}; }
    void restore(ID3D12CommandQueue* queue,const Note& colors,bool shaded) {
        Surface color[maxColors];
        for (UINT i=0;i<colors.count;++i) color[i]={colors.colors[i].resource,state(colors.colors[i].resource,0,D3D12_RESOURCE_STATE_RENDER_TARGET)};
        const Surface v{velocity.resource,state(velocity.resource,0,D3D12_RESOURCE_STATE_RENDER_TARGET)};
        const Surface m{mask.resource,state(mask.resource,0,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE)};
        add(queue,layers.restoreCost,true,[&](const Lists::Work& w) { layers.restore(w,*frame.layer,color,v,m,shaded); });
        frame.hidden=true;
        ++stats.hidden;
    }
#ifdef SSR_DIAGNOSTIC
    // The surfaces of the frame at the end of its color call.
    void dumpSurfaces(ID3D12CommandQueue* queue,const Note& colors) {
        if (!frameDump.begin()) return;
        static Timing cost;
        add(queue,cost,true,[&](const Lists::Work& w) {
            const char* names[maxColors]={"color0","color1","color2","color3","color4","color5"};
            const char* hidden[maxColors+1]={"hidden0","hidden1","hidden2","hidden3","hidden4","hidden5","hidden6"};
            State s;
            if (states.get(frame.depth,0,s)) frameDump.copy(w,"depth",frame.depth,0,s);
            if (states.get(velocity.resource,0,s)) frameDump.copy(w,"velocity",velocity.resource,0,s);
            for (UINT i=0;i<colors.count;++i) if (states.get(colors.colors[i].resource,0,s)) frameDump.copy(w,names[i],colors.colors[i].resource,0,s);
            if (!frame.hidden) return;
            const auto& l=*frame.layer;
            frameDump.copy(w,"world",l.worldDepth.Get(),0,D3D12_RESOURCE_STATE_DEPTH_WRITE);
            for (UINT i=0;i<l.layout.colors;++i) frameDump.copy(w,hidden[i],l.color[i].Get(),0,D3D12_RESOURCE_STATE_RENDER_TARGET);
            frameDump.copy(w,"worldvelocity",l.velocity.Get(),0,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        });
    }
    void dumpFinished(ID3D12CommandQueue* queue,ID3D12Resource* color) {
        State s;
        if (!frameDump.waiting() || !states.get(color,0,s)) return;
        static Timing cost;
        add(queue,cost,true,[&](const Lists::Work& w) { frameDump.copy(w,"finished",color,0,s); });
        if (!active) frameDump.finish(lists.last()+1);
    }
    void dumpPrevious(ID3D12CommandQueue* queue,const Layer& l) {
        if (!frameDump.waiting()) return;
        static Timing cost;
        add(queue,cost,true,[&](const Lists::Work& w) { frameDump.copy(w,"previous",l.previous.Get(),0,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE); });
        frameDump.finish(lists.last()+1);
    }
#endif
    // No Nanite list from here on touches the covered pixels.
    void clear(ID3D12CommandQueue* queue) {
        State s=D3D12_RESOURCE_STATE_DEPTH_WRITE;                             // the game never moves it out of this state
        states.get(material,0,s);
        add(queue,layers.restoreCost,true,[&](const Lists::Work& w) { layers.forget(w,*frame.layer,{material,s}); });
        frame.cleared=true;
    }
    // The frame takes an order the module does not know. It keeps its picture, and the next frames use the original order.
    void giveUp() {
        ++stats.broken;
        frame.hidden=frame.split=frame.models=frame.late=false;
        good=lateRow=0; active=nullptr;
    }
    // Before the list that holds the water trace.
    void trace(ID3D12CommandQueue* queue,const Note& x) {
        auto& l=*x.layer;
        const bool hidden=frame.hidden && frame.layer==&l;
        if (frame.hidden && !hidden) ++stats.mismatched;
        add(queue,world.cost,true,[&](const Lists::Work& w) { world.build(w,*x.target,x.traced,hidden?l.worldDepth.Get():nullptr); });
        const auto readable=D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
        if (hidden) {
            auto surface=[&](const View& v) { return Surface{v.resource,state(v.resource,0,readable)}; };
            const Surface depth{frame.depth,state(frame.depth,0,readable|D3D12_RESOURCE_STATE_DEPTH_READ)};
            add(queue,light.surveyCost,true,[&](const Lists::Work& w) { light.survey(w,l,surface(surfaces[Layer::surfaceColor]),surface(surfaces[Layer::surfaceNormal]),depth,x.traced); });
            frame.surveyed=true;
        } else {
            const Surface v{velocity.resource,state(velocity.resource,0,readable)};
            add(queue,light.surveyCost,true,[&](const Lists::Work& w) { light.copy(w,v,l.velocity.Get()); });
        }
    }
    // After the list that copied the finished color into the history of the game.
    void finish(ID3D12CommandQueue* queue,ID3D12Resource* color) {
#ifdef SSR_DIAGNOSTIC
        dumpFinished(queue,color);
#endif
        const auto l=active.load();
        const bool shown=std::exchange(open,false);
        State s;
        // A picture with a visible model is no picture of the world. The water waits for the next one. The frame that switched
        // the layer on drew its models before their marks were known.
        if (!l || shown || since==epoch || !states.get(color,0,s)) return;
        const auto d=color->GetDesc();
        if (d.Width!=l->layout.width || d.Height!=l->layout.height) return;
        add(queue,light.finishCost,true,[&](const Lists::Work& w) {
            if (frame.surveyed && frame.layer==l) light.finish(w,*l,{color,s}); else light.copy(w,{color,s},l->previous.Get());
        });
        l->previousEpoch=epoch.load(); ++stats.finished;
#ifdef SSR_DIAGNOSTIC
        dumpPrevious(queue,*l);
#endif
    }
    // Decides whether the next frames may use the layer. One color call of the main scene arrives per frame.
    void judge(ID3D12CommandQueue* queue,const Note& color,bool ordered) {
        Layout now;
        const auto size=color.color->GetDesc();
        if ((size.Width<<32|size.Height)!=traceSize) return;                  // another view, a portrait for example
        now.width=size.Width; now.height=size.Height; now.colors=color.count;
        for (UINT i=0;i<color.count;++i) now.color[i]=color.colors[i].format;
        now.velocity=velocity.format; now.mask=mask.format;
        for (auto r:{color.color,velocity.resource,mask.resource,material}) if (r) watched.learn(key(r));
        for (UINT i=0;i<color.count;++i) watched.learn(key(color.colors[i].resource));
        State s;
        bool known=velocity.resource && mask.resource && states.get(velocity.resource,0,s) && states.get(mask.resource,0,s) &&
                   states.get(color.color,0,s) && states.get(color.color,1,s);
        for (UINT i=0;known && i<color.count;++i) known=states.get(color.colors[i].resource,0,s);
        good=ordered && known?std::min(good+1,1000u):0;
        ++stats.frames; if (ordered) ++stats.ordered;
        UINT64 formats=0; for (UINT i=0;i<color.count;++i) formats|=UINT64(now.color[i]&255)<<(i*8);
        stats.formats=formats|UINT64(now.velocity&255)<<48|UINT64(now.mask&255)<<56;
        Layer* layer=nullptr;
        const char* why=!ordered?"another order of the frame":!known?"unknown texture states":good<settle?"settling":!marks.any()?"no marked models":
                        lastTrace+30<epoch?"no water":!now.supported()?"unknown formats":SSR_LEFT_OUT(layer)?"left out":nullptr;
        if (!why) {
            layer=layers.find(now);
            if (!layer) { why="preparing"; preparation.request(color.color,now); }
            else if (!layer->clean) add(queue,layers.splitCost,true,[&](const Lists::Work& w) { layers.clear(w.list,*layer); });
        }
        stats.layer=why?why:"in use";
        if (layer && active.load()!=layer) since=epoch;
        active=layer;
    }
public:
    // False when the call holds nothing the module knows. The caller submits it unchanged.
    bool run(ID3D12CommandQueue* queue,UINT n,ID3D12CommandList* const* from) {
        if (!notes.take(n,from,found)) return false;
        Clock clock(stats.submit);
        int last=-1; UINT before=0,shaded=0; bool ordered=true; const Note* colors=nullptr;
        for (UINT i=0;i<n;++i) if (found[i].shaded) { last=int(i); ++shaded; }
        // A frame change inside this call starts its own count, see below.
        shaded+=frame.shaded;
        out.clear(); later.clear();
        for (UINT i=0;i<n;++i) {
            auto& x=found[i];
            open=open || x.open;
            if (x.models) {
                if (frame.depth!=x.models || frame.split) { shaded-=frame.shaded; begin(x.models); }
                frame.models=true; frame.layer=x.layer;
            }
            const bool color=x.color && x.color==frame.depth;
            if (color && !colors) { colors=&x; std::copy_n(x.colors,maxColors,surfaces); }
            if (color && int(i)<last) { ++before; ordered=ordered && !x.fixed; }
            if (color && frame.models && !frame.split) split(queue);          // the Nanite depth never came
            if (color && frame.split && !frame.hidden) {
                const bool whole=shaded && shaded>=usual;                     // every Nanite color is here or was before
                if (whole && int(i)<last && !x.fixed) { later.push_back(i); continue; }
                const bool done=whole && int(i)>last;
                restore(queue,x,done);
                if (done) lateRow=0;
                else {
                    clear(queue);
                    frame.late=true; ++stats.late;
                    if (!frame.nanite || (x.fixed && int(i)<last) || ++lateRow>patience) {
                        stats.retreat=UINT64(i)<<32|UINT64(UINT(last+1))<<16|UINT64(n)<<8|(x.fixed?1:0)|(frame.nanite?2:0)|(frame.shaded?4:0);
                        giveUp();
                    }
                }
            }
            // More Nanite colors than the frame before had. The models are drawn already.
            if (x.shaded && frame.hidden && !frame.cleared) { clear(queue); ++stats.torn; }
            if (x.target) trace(queue,x);
            out.push_back(from[i]);
            states.apply(x.changes);
            if (x.finished) finish(queue,x.finished);
            if (x.shaded) ++frame.shaded;
            if (x.nanite) {
                ++epoch;
                velocity=x.velocity; mask=x.mask; if (x.material) material=x.material;
                if (frame.models && frame.depth==x.nanite && !frame.split) split(queue); else { shaded-=frame.shaded; begin(x.nanite); }
                frame.nanite=true;
            }
            if (int(i)==last && !later.empty()) {
                restore(queue,found[later[0]],true); lateRow=0;
                for (UINT k:later) out.push_back(from[k]);
            }
        }
#ifdef SSR_DIAGNOSTIC
        if (colors && before && frame.nanite && (colors->color->GetDesc().Width<<32|colors->color->GetDesc().Height)==traceSize) dumpSurfaces(queue,*colors);
#endif
        // A late frame decides nothing about the next ones.
        if (colors && (before || !colors->fixed)) { if (!frame.late) judge(queue,*colors,before && ordered && frame.nanite); frame.nanite=false; }
        rawExecute(queue,UINT(out.size()),out.data());
        lists.submitted(queue);
        return true;
    }
};
inline Submission submission;

inline void STDMETHODCALLTYPE onExecute(ID3D12CommandQueue* q,UINT n,ID3D12CommandList* const* from) {
    // The lists with notes belong to the one queue that draws the scene. Its calls come from one thread at a time. Other
    // queues, for example the one that presents generated frames, never carry such a list.
    static std::atomic<ID3D12CommandQueue*> scene{nullptr};
    if (notes.pending && (scene==q || (!scene && q->GetDesc().Type==D3D12_COMMAND_LIST_TYPE_DIRECT && notes.holds(n,from)))) {
        scene=q;
        if (submission.run(q,n,from)) return;
    }
    rawExecute(q,n,from);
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
    add(e.copyResource,&onCopyResource,originalCopyResource);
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
    frameDump.start(); parts.start();
#endif
    return ok && MH_ApplyQueued()==MH_OK;
}
}
