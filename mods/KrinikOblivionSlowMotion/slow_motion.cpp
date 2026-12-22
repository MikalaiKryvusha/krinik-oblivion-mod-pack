// KrinikOblivionSlowMotion. Player credit comes from TES, time dilation belongs to Unreal.
// [NOT-TESTED] Live acceptance: KUMM testcases/TC_komp_kill_credit.md
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <vector>
#include "msprsdk_ue.h"
#include "msprsdk_rules.h"
#include "msprsdk_scene.h"
#include "build_info.h"

MSPR_MOD_EXPORT const MsprModManifest MsprSdkModManifest = {
    sizeof(MsprModManifest), MSPR_MOD_MANIFEST_MAGIC, MSPR_API_VERSION, MSPR_API_VERSION,
    {1,0,0,KOMP_BUILD}, "krinik.oblivion.slowmotion", "KrinikOblivionSlowMotion", "Krinik",
    0,0,0,0,
    "Time slows to 10% for 0.7 seconds when you kill a target or knock it unconscious.",
    "", "ue4ss:KillSlowMotion",
    "Когда вы убиваете цель или лишаете её сознания, время замедляется в десять раз на 0,7 секунды."
};

namespace {
using U = uint32_t;
using Id = uint64_t;
using Clock = std::chrono::steady_clock;
constexpr float slow = 0.1f;
constexpr auto duration = std::chrono::milliseconds(700);
const MsprSdkApi* sdk;
MsprMod* owner;
MsprRuleHook* kills;
MsprSubscription* worlds;
std::atomic<uintptr_t> readyWorld{0}; // zero between worlds, no UObject crosses threads

// Separate TES and Unreal counters. Only handlers that actually do work are timed.
struct Costs {
    unsigned count{};
    double sum{}, worst{};
    Clock::time_point next = Clock::now()+std::chrono::minutes(1);
    void add(Clock::time_point begin, const char* label) {
        const auto now=Clock::now();
        const double us=std::chrono::duration<double,std::micro>(now-begin).count();
        ++count; sum+=us;
        if(us>worst) worst=us;
        if(now>=next) {
            sdk->logf(owner,"%s count=%u total_us=%.2f max_us=%.2f",label,count,sum,worst);
            count=0; sum=worst=0; next=now+std::chrono::minutes(1);
        }
    }
};
Costs tesCost,ueCost;
struct Measure {
    Costs& costs;
    const char* label;
    Clock::time_point begin=Clock::now();
    ~Measure(){ costs.add(begin,label); }
};

struct Dilation {
    // Verified from GameplayStatics on 1.512.105.0. Use the reflected size, not C++ tail padding.
    struct Args { MsprUObject* world; float value; };
    static_assert(offsetof(Args,value)==8);
    MsprWeak world{};
    MsprUObject* defaults{};
    MsprUFunction *get{},*set{};
    U getSize{},setSize{};

    bool resolve(MsprUClass* cls,const char* name,MsprUFunction*& fn,U& size,bool getter) {
        auto ue=sdk->ue;
        MsprFunctionInfo info{}; info.size=sizeof info;
        if(ue->findFunction(cls,name,&fn)!=MSPR_OK || !fn ||
           ue->functionInfo(fn,&info)!=MSPR_OK || info.numParms!=2 ||
           info.parmsSize<offsetof(Args,value)+sizeof(float) || info.parmsSize>sizeof(Args) ||
           (getter && info.returnValueOffset!=offsetof(Args,value))) return false;
        size=info.parmsSize;
        return true;
    }
    bool bind(MsprUObject* w) {
        auto ue=sdk->ue;
        MsprUClass* cls=nullptr;
        const bool ok=w && ue->weakMake(w,&world)==MSPR_OK && ue->ready()==MSPR_OK &&
            ue->findClass("/Script/Engine.GameplayStatics",&cls)==MSPR_OK && cls &&
            (defaults=ue->defaultObjectOf(cls)) &&
            resolve(cls,"GetGlobalTimeDilation",get,getSize,true) &&
            resolve(cls,"SetGlobalTimeDilation",set,setSize,false);
        if(!ok) defaults=nullptr;
        return ok;
    }
    bool read(float& value) const {
        Args args{sdk->ue->weakGet(&world),0};
        if(!args.world || sdk->ue->callFunction(defaults,get,&args,getSize)!=MSPR_OK) return false;
        value=args.value;
        return std::isfinite(value) && value>0;
    }
    bool write(float value) const {
        Args args{sdk->ue->weakGet(&world),value};
        return args.world && sdk->ue->callFunction(defaults,set,&args,setSize)==MSPR_OK;
    }
};

// Unreal thread only. The expiry callback exists only while this mod owns a slowdown.
Dilation speed;
MsprSubscription* frames;
Clock::time_point started;
Clock::time_point retryAt;
float previous;
bool playing=false;
bool warned=false;
bool near(float a,float b) { return std::abs(a-b)<0.0001f; }

void disarm() {
    playing=false;
    if(frames && sdk->unsubscribe(frames)==MSPR_OK) frames=nullptr;
}
void frame(void*,const MsprEvent*) {
    const auto now=Clock::now();
    Measure measurement{ueCost,"UE",now};
    if(!playing || now-started<duration || now<retryAt) return;
    float current{};
    if(speed.read(current)) {
        // Another mod may have taken over. Never undo its change.
        if(!near(current,slow)) {
            disarm();
            return;
        }
        if(speed.write(previous) && speed.read(current) && !near(current,slow)) {
            disarm();
            sdk->logf(owner,"restored=%.3f elapsed_ms=%.2f",current,
                std::chrono::duration<double,std::milli>(now-started).count());
            return;
        }
    }
    // A temporary read or write failure must not strand the player in slow motion.
    if(!warned) { warned=true; sdk->logf(owner,"restore pending, retrying on next frame"); }
    else retryAt=now+std::chrono::milliseconds(100);
}
void start(void* token) {
    Measure measurement{ueCost,"UE"};
    if(playing || !token || readyWorld.load()!=reinterpret_cast<uintptr_t>(token)) return;
    if(!speed.defaults && !speed.bind(sdk->ue->weakGet(&speed.world)))return;
    if(!speed.read(previous) || !near(previous,1.f)) return;
    if(!frames && sdk->subscribe(MSPR_EVENT_GAME_FRAME,frame,nullptr,&frames)!=MSPR_OK) return;
    if(!speed.write(slow)) { disarm(); return; }
    started=Clock::now(); playing=true; warned=false; retryAt={};
    float actual{};
    bool read=speed.read(actual);
    sdk->logf(owner,"speed=%.3f expected=0.100",read?actual:-1.f);
}
void world(void*,const MsprEvent* event) {
    const auto* change=static_cast<const MsprWorldChange*>(event->data);
    if(!change || change->size<sizeof(*change))return;
    if(change->phase!=MSPR_WORLD_READY) {
        readyWorld.store(0);
        disarm(); // LEFT supplies no valid old world, never restore its speed in the new one
        speed={};
    } else if(speed.bind(change->world)) {
        readyWorld.store(event->count);
        sdk->logf(owner,"world=%llu ready",static_cast<unsigned long long>(event->count));
    } else {
        speed.defaults=nullptr;
        if(sdk->ue->weakGet(&speed.world)) readyWorld.store(event->count);
        sdk->logf(owner,"GameplayStatics unavailable at world load, deferring until combat");
    }
}

// The API 39 header says 3. In 1.512.105 UE IsUnconscious matched 0 -> 6 on sheep
// and mudcrabs (KUMM bug 203, frost touch #4 and #5, through 60 TES samples).
constexpr U alive=0, unconscious=6;

// TES thread only. Unconscious actors never get AFTER. Check them once, after the game's
// own simulation update. Never infer a knockout from the damage amount or VFX.
struct Candidate { uintptr_t world; U victim; Id kill; };
std::vector<Candidate> pending;
MsprSubscription* settle;
std::array<Id,16> delivered{};
size_t cursor{};
uintptr_t historyWorld{};
bool deliver(Candidate c) {
    if(!c.world || c.world!=readyWorld.load() || !c.kill) return false;
    if(historyWorld!=c.world) { historyWorld=c.world; delivered.fill(0); }
    for(auto id:delivered) if(id==c.kill) return false;
    if(sdk->ue->runOnGameThread(start,reinterpret_cast<void*>(c.world))!=MSPR_OK) return false;
    delivered[cursor++ % delivered.size()]=c.kill;
    return true;
}
bool isState(U victim,U expected) {
    MsprSceneActor ref{}; ref.formId=victim;
    MsprActorValues values{}; values.size=sizeof values;
    return sdk->scene->actorValues(&ref,&values)==MSPR_OK && values.formId==victim &&
        values.lifeState==expected;
}
void finishTick(void*,const MsprEvent*) {
    Measure measurement{tesCost,"TES"};
    for(const auto& c:pending) {
        if(c.world!=readyWorld.load()) continue;
        if(isState(c.victim,unconscious) && deliver(c)) break;
    }
    pending.clear();
    if(settle && sdk->unsubscribe(settle)==MSPR_OK) settle=nullptr;
}
void onKill(void*,MsprRuleCall* call) {
    Measure measurement{tesCost,"TES"};
    if(!MSPR_RULE_HAS(call,MsprRuleDeed,killId) || !(call->who&MSPR_RULE_WHO_ACTOR) ||
       (call->who&MSPR_RULE_WHO_TARGET) || call->cancel) return;
    const auto& d=*reinterpret_cast<const MsprRuleDeed*>(call);
    const auto epoch=readyWorld.load();
    if(!epoch || !d.killId || !d.target || !d.actor || d.actor==d.target) return;
    if(call->phase==MSPR_RULE_AFTER) {
        deliver({epoch,0,d.killId});
    } else if(call->phase==MSPR_RULE_BEFORE) {
        MsprActorTraits traits{}; traits.size=sizeof traits;
        if(sdk->rules->actorTraits(d.target,&traits)==MSPR_OK && traits.formId &&
           (traits.flags&MSPR_TRAIT_ESSENTIAL) && !(traits.flags&MSPR_TRAIT_PLAYER) &&
           isState(traits.formId,alive)) {
            if(settle || sdk->subscribe(MSPR_EVENT_TES_TICK_END,finishTick,nullptr,&settle)==MSPR_OK)
                pending.push_back({epoch,traits.formId,d.killId});
        }
    }
}
} // namespace

MSPR_MOD_EXPORT int MsprSdkModInit(const MsprSdkApi* api,MsprMod* self) {
    if(!MSPR_API_COMPATIBLE(api) || !MSPR_RULES_HAS(api->rules,actorTraits) ||
       !MSPR_SCENE_HAS(api->scene,actorValues) || !api->rules->actorTraits || !api->scene->actorValues)
        return 1;
    sdk=api; owner=self;
    pending.reserve(8);
    if(api->subscribe(MSPR_EVENT_WORLD,world,nullptr,&worlds)!=MSPR_OK) return 1;
    const auto flags=MSPR_RULE_BEFORE|MSPR_RULE_AFTER|MSPR_RULE_PLAYER_ACTOR;
    if(api->rules->hook(MSPR_RULE_KILL,flags,onKill,nullptr,&kills)!=MSPR_OK) {
        api->unsubscribe(worlds);
        return 1;
    }
    api->logf(self,"KrinikOblivionSlowMotion 1.0.0 build %u %s API=%u",unsigned(KOMP_BUILD),KOMP_TIME,api->version);
    return 0;
}
