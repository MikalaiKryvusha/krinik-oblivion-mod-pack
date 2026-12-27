// KrinikOblivionSlowMotion. The world slows to a tenth for 0.7 s after a kill of the player and as long as the shortcut wheel is open.
// Player credit comes from TES, time dilation belongs to Unreal, speed_owner.hpp decides who holds the speed.
// The kill: seen in the game, KUMM testcases/reports/2026-12-20_komp_slow_motion.md. [NOT-TESTED] The wheel: KUMM testcases/TC_komp_wheel_slow.md
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <vector>
#include "msprsdk_ue.h"
#include "msprsdk_rules.h"
#include "msprsdk_scene.h"
#include "msprsdk_save.h"
#include "build_info.h"
#include "speed_owner.hpp"

#include "krinik_manifest.hpp"
KRINIK_MANIFEST("krinik.oblivion.slowmotion", "KrinikOblivionSlowMotion", 1, 1, 0, Gameplay,
    "Time slows to 10% while the shortcut wheel is open, and for 0.7 seconds when you kill a target or knock it unconscious.",
    "", "ue4ss:KillSlowMotion,ue4ss:SlowMotionShortcutWheel",
    "Время замедляется в десять раз, пока открыто колесо быстрого доступа, и на 0,7 секунды, когда вы убиваете цель или лишаете её сознания.");

namespace {
using U = uint32_t;
using Id = uint64_t;
using namespace slowmotion;
constexpr float slow = 0.1f;
const MsprSdkApi* sdk;
MsprMod* owner;
MsprRuleHook* kills;
MsprSubscription *worlds, *loads;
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
Costs tesCost,ueCost,regenCost; // regenCost is of the TES thread as well, a count of its own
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

// Unreal thread only, down to world().
Dilation speed;
float previous;
bool near(float a,float b) { return std::abs(a-b)<0.0001f; }
void frame(void*,const MsprEvent*);
struct GameWorld {
    MsprSubscription* frames{};

    void unwatch() {
        if(!frames) return;
        const auto status=sdk->unsubscribe(frames);
        if(status==MSPR_OK || status==MSPR_E_STATE) frames=nullptr;
    }

    bool watch() {
        // A retained handle may have faulted or outlived its registration.
        if(frames) {
            uint32_t state{};
            const auto status=sdk->handlerState(frames,&state);
            if(status==MSPR_OK && state==MSPR_HANDLER_RUNNING) return true;
            if(status==MSPR_E_STATE) frames=nullptr;
            else if(status==MSPR_OK) unwatch();
            if(frames) return false;
        }
        MsprSubscription* next=nullptr;
        const auto status=sdk->subscribe(MSPR_EVENT_GAME_FRAME,frame,nullptr,&next);
        if(status!=MSPR_OK || !next) {
            sdk->logf(owner,"slow motion refused: frame subscription status=%d",int(status));
            return false;
        }
        frames=next;
        return true;
    }

    // Only a world at its normal speed is slowed. Another mod's speed stays as it is.
    bool take() {
        float now{};
        if(!speed.defaults && !speed.bind(sdk->ue->weakGet(&speed.world))) return false;
        if(!speed.read(now) || !near(now,1.f) || !speed.write(slow)) return false;
        previous=now;
        return true;
    }
    // Another mod may have taken over. Never undo its change.
    bool giveBack() {
        float now{};
        if(!speed.read(now)) return false;
        if(!near(now,slow)) return true;
        return speed.write(previous) && speed.read(now) && !near(now,slow);
    }
} gameWorld;
SpeedOwner<GameWorld> owned{gameWorld};
Clock::time_point retryAt;

// The game counts regeneration by its own clock: with the wheel open health, magicka and fatigue would come back ten times faster than the world moves.
// The rule gives every gain as seconds since the last one, a tenth of them is a tenth of the gain. No number of the game is written, so none can stay behind.
// Hooked while the wheel is open, the game asks it three times a frame for every actor near.
MsprRuleHook* regeneration;
std::atomic<float> regained{0}; // seconds the hero's health was given, the measure of how the game counts them
void onRegen(void*,MsprRuleCall* call) { // TES thread
    Measure measurement{regenCost,"regeneration"};
    if(!MSPR_RULE_HAS(call,MsprRuleValue,valueFlags)) return;
    auto& gain=*reinterpret_cast<MsprRuleValue*>(call);
    if(!(gain.valueFlags&MSPR_REGEN_FRAME)) return;
    if((call->who&MSPR_RULE_WHO_ACTOR) && (gain.valueFlags&MSPR_REGEN_KIND)==MSPR_AV_HEALTH) regained.fetch_add(gain.value);
    gain.value*=slow;
}

// Only the wheel changes regeneration.
void follow() {
    const bool open=owned.causes&Wheel;
    if(open && !regeneration) {
        regained.store(0);
        if(sdk->rules->hook(MSPR_RULE_REGEN,MSPR_RULE_AFTER,onRegen,nullptr,&regeneration)!=MSPR_OK) {
            regeneration=nullptr;
            sdk->logf(owner,"the regeneration keeps its pace while the wheel is open");
        }
    } else if(!open && regeneration && sdk->rules->unhook(regeneration)==MSPR_OK) regeneration=nullptr;
}
void frame(void*,const MsprEvent*) {
    if(!owned.held) { gameWorld.unwatch(); return; }
    if(!owned.needsFrames()) return;
    const auto now=Clock::now();
    Measure measurement{ueCost,"UE",now};
    if(now<retryAt) return;
    owned.tick(now);
    // A temporary read or write failure must not strand the player in slow motion.
    if(owned.held && !owned.causes) retryAt=now+std::chrono::milliseconds(100);
    follow();
}
void onKillSeen(void* token) {
    Measure measurement{ueCost,"UE"};
    if(!token || readyWorld.load()!=reinterpret_cast<uintptr_t>(token)) return;
    if(owned.begin(Kill,Clock::now())) follow();
}

// The key of the wheel, as the game itself hears it, whatever key the player has given it.
Clock::time_point opened;
MsprCallHandle *press, *release;
void onPress(void*,const MsprCall*) {
    Measure measurement{ueCost,"UE"};
    if(!readyWorld.load() || !owned.begin(Wheel,measurement.begin)) return;
    opened=measurement.begin;
    follow();
}
void onRelease(void*,const MsprCall*) {
    const bool closing=(owned.causes&Wheel)!=0;
    // A duplicate release can finish a failed return without waiting for another frame.
    if(!closing && (!owned.held || owned.causes)) return;
    Measure measurement{ueCost,"UE"};
    owned.end(Wheel);
    follow();
    if(!closing) return;
    float now{};
    const bool known=speed.read(now);
    sdk->logf(owner,"wheel open %.2f s, health of the hero counted %.2f s, speed after it %.3f",
        std::chrono::duration<double>(measurement.begin-opened).count(),regained.load(),known?now:-1.f);
}
void listen() {
    if(press && release) return;
    auto ue=sdk->ue;
    MsprUClass* cls=nullptr;
    MsprUFunction *down=nullptr,*up=nullptr;
    const bool ok=ue->findClass("/Script/Altar.VEnhancedAltarPlayerController",&cls)==MSPR_OK && cls &&
        ue->findFunction(cls,"QuickMenuInput_Pressed",&down)==MSPR_OK && down &&
        ue->findFunction(cls,"QuickMenuInput_Released",&up)==MSPR_OK && up &&
        // The release first: a wheel that opens must be heard closing.
        (release || ue->hookCall(up,MSPR_CALL_PRE,onRelease,nullptr,&release)==MSPR_OK) &&
        (press || ue->hookCall(down,MSPR_CALL_PRE,onPress,nullptr,&press)==MSPR_OK);
    sdk->logf(owner,ok?"the shortcut wheel is heard":"the shortcut wheel cannot be heard, it opens at the normal speed");
}

void world(void*,const MsprEvent* event) {
    const auto* change=static_cast<const MsprWorldChange*>(event->data);
    if(!change || change->size<sizeof(*change))return;
    if(change->phase!=MSPR_WORLD_READY) {
        readyWorld.store(0);
        owned.forget(); // LEFT supplies no valid old world, never restore its speed in the new one
        follow();
        speed={};
    } else if(speed.bind(change->world)) {
        readyWorld.store(event->count);
        sdk->logf(owner,"world=%llu ready",static_cast<unsigned long long>(event->count));
        listen();
    } else {
        speed.defaults=nullptr;
        if(sdk->ue->weakGet(&speed.world)) readyWorld.store(event->count);
        sdk->logf(owner,"GameplayStatics unavailable at world load, deferring until combat");
        listen();
    }
}
// A save of the world the hero died in brings no new world, and the key he held is not heard again (KUMM bug 296).
void loaded(void*,const MsprEvent* event) {
    const auto* save=static_cast<const MsprSaveEvent*>(event->data);
    if(!save || save->phase!=MSPR_SAVE_LOADED || !owned.held) return;
    owned.stop();
    follow();
    sdk->logf(owner,owned.held?"load in slow motion, retrying speed restoration":"load in slow motion, speed released");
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
    if(sdk->ue->runOnGameThread(onKillSeen,reinterpret_cast<void*>(c.world))!=MSPR_OK) return false;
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
    if(!MSPR_API_COMPATIBLE(api) || !api->handlerState || !MSPR_RULES_HAS(api->rules,actorTraits) ||
       !MSPR_SCENE_HAS(api->scene,actorValues) || !api->rules->actorTraits || !api->scene->actorValues)
        return 1;
    sdk=api; owner=self;
    pending.reserve(8);
    if(api->subscribe(MSPR_EVENT_WORLD,world,nullptr,&worlds)!=MSPR_OK) return 1;
    if(api->subscribe(MSPR_EVENT_SAVE,loaded,nullptr,&loads)!=MSPR_OK) {
        api->unsubscribe(worlds);
        return 1;
    }
    const auto flags=MSPR_RULE_BEFORE|MSPR_RULE_AFTER|MSPR_RULE_PLAYER_ACTOR;
    if(api->rules->hook(MSPR_RULE_KILL,flags,onKill,nullptr,&kills)!=MSPR_OK) {
        api->unsubscribe(loads);
        api->unsubscribe(worlds);
        return 1;
    }
    api->logf(self,"KrinikOblivionSlowMotion 1.1.0 build %u %s API=%u",unsigned(KOMP_BUILD),KOMP_TIME,api->version);
    return 0;
}
