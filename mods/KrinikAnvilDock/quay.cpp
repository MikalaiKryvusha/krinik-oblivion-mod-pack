// Outer Suburbs AIO by Skullzy. Anvil return placement on 1.512.105.0.
// [NOT-TESTED] Integrated version. See KUMM case 327.
#include "krinik_mspr.hpp"
#include "msprsdk_scene.h"
#include "landing.hpp"
#include "krinik_manifest.hpp"

KRINIK_MANIFEST("krinik.oblivion.anvildock", "KrinikAnvilDock", 1, 0, 0, Gameplay,
    "Keeps supported exits from the Anvil inn on the pier in Outer Suburbs.", "", "",
    "При выходе из постоялого двора Анвила герой остаётся на настиле пристани в Outer Suburbs.");

namespace {
using namespace landing;
using Actor=MsprUObject;
using Solve=bool(*)(Actor*,const void*,Point*);
Solve solve{};
Costs cost{"quay probes"};

// Reflected calls only on a matching transition. Parameter blocks contain
// plain values and empty input arrays, never an owning UObject reference.
struct Call {
    alignas(16) unsigned char data[1024]{};
    MsprUFunction* fn{};
    Actor* instance{};
    MsprFunctionInfo info{};
    bool prepare(const char* type,const char* method) {
        auto u=sdk->ue;
        MsprUClass* cls{};
        info.size=sizeof info;
        return u->findClass(type,&cls)==MSPR_OK && cls &&
            (instance=u->defaultObjectOf(cls))!=nullptr &&
            u->findFunction(cls,method,&fn)==MSPR_OK && fn &&
            u->functionInfo(fn,&info)==MSPR_OK && info.parmsSize<=sizeof data;
    }
    void* field(const char* name,int bytes) {
        MsprFProperty* prop{};
        MsprPropertyInfo meta{};
        meta.size=sizeof meta;
        if (sdk->ue->findProperty(reinterpret_cast<const MsprUStruct*>(fn),name,&prop)!=MSPR_OK ||
            !prop || sdk->ue->propertyInfo(prop,&meta)!=MSPR_OK || meta.offset<0 ||
            meta.elementSize!=bytes || uint64_t(meta.offset)+uint64_t(bytes)>info.parmsSize) return nullptr;
        return data+meta.offset;
    }
    template<class T> bool set(const char* name,T value) {
        auto p=field(name,sizeof value);
        if (p) std::memcpy(p,&value,sizeof value);
        return p!=nullptr;
    }
    template<class T> bool get(const char* name,T& value) {
        auto p=field(name,sizeof value);
        if (p) std::memcpy(&value,p,sizeof value);
        return p!=nullptr;
    }
    bool invoke() {return sdk->ue->callFunction(instance,fn,data,info.parmsSize)==MSPR_OK;}
};

bool deck(Actor* hero,Point p,const Pier& pier) {
    const auto refuse=[](const char* reason) {
        sdk->logf(owner,"quay refused %s",reason);
        return false;
    };
    // Load order varies with voice, language and reload. Never cache the index.
    uint32_t index=MSPR_PLUGIN_NONE;
    if (sdk->pluginIndex("OuterSuburbs_AIO.esp",&index)!=MSPR_OK || index>=MSPR_PLUGIN_NONE)
        return refuse("Outer Suburbs not loaded");
    Call trace,split;
    if (!trace.prepare("/Script/Engine.KismetSystemLibrary","CapsuleTraceSingle")) return refuse("trace lookup");
    if (!split.prepare("/Script/Engine.GameplayStatics","BreakHitResult")) return refuse("split lookup");
    MsprFProperty* prop{};
    MsprPropertyInfo meta{};
    meta.size=sizeof meta;
    auto u=sdk->ue;
    if (u->findProperty(reinterpret_cast<const MsprUStruct*>(trace.fn),"OutHit",&prop)!=MSPR_OK ||
        !prop || u->propertyInfo(prop,&meta)!=MSPR_OK || meta.elementSize<=0 || meta.elementSize>512) return refuse("hit layout");
    auto out=trace.field("OutHit",meta.elementSize);
    auto in=split.field("Hit",meta.elementSize);
    unsigned char yes=1;
    if (!out || !in || !trace.set("WorldContextObject",hero) ||
        !trace.set("Start",p) || !trace.set("End",Point{p.x,p.y,p.z-40}) ||
        !trace.set("Radius",30.f) || !trace.set("HalfHeight",90.f) ||
        !trace.set("bIgnoreSelf",yes)) return refuse("trace parameters");
    if (!trace.invoke() || trace.info.returnValueOffset>=trace.info.parmsSize) return refuse("trace invocation");
    if (!(trace.data[trace.info.returnValueOffset]&1)) return refuse("sweep miss");
    std::memcpy(in,out,static_cast<size_t>(meta.elementSize));
    Actor* body{};
    Actor* dock{};
    float distance{};
    Point normal{},at{};
    MsprSceneObject object{};
    object.size=sizeof object;
    if (!split.invoke()) return refuse("split invocation");
    if (!split.get("HitComponent",body) || !body) return refuse("missing component");
    if (!split.get("HitActor",dock) || !dock) return refuse("missing actor");
    if (!split.get("Distance",distance) || !split.get("ImpactNormal",normal) ||
        !split.get("ImpactPoint",at)) return refuse("contact geometry");
    // MSPR scene API 19 accepts a TES actor or its TESRefComponent. A hit
    // mesh belongs to that actor but is not itself a TESRefComponent.
    const auto status=sdk->scene->objectOf(dock,&object);
    if (status!=MSPR_OK || object.actor!=dock) {
        sdk->logf(owner,"quay actor status %d gap %.3f nz %.4f Z %.3f",int(status),distance,normal.z,at.z);
        return false;
    }
    sdk->logf(owner,"quay support %08X base %08X gap %.3f nz %.4f Z %.3f",
              object.formId,object.baseFormId,distance,normal.z,at.z);
    return supported(pier,index,object.formId,object.baseFormId,distance,normal,at);
}

bool project(Actor* actor,const void* rotation,Point* point) {
    // The game owns the calculation. Intervene before the caller applies
    // the answer, only for the paired player with a clear, supported capsule.
    const Point input=point ? *point : Point{};
    const bool ok=solve(actor,rotation,point);
    if (!ok || !actor || !point) return ok;
    auto pier=candidate(input,*point);
    if (!pier || !sdk->ue->isGameThread()) return ok;
    Measure measurement{cost};
    MsprSceneObject player{};
    player.size=sizeof player;
    if (sdk->scene->objectOf(actor,&player)!=MSPR_OK || player.actor!=actor ||
        player.formId!=0x14 || player.refType!=0x32 || (player.flags&7)!=7) return ok;
    const auto proposed=*point;
    bool accepted=deck(actor,input,*pier);
    if (accepted) *point=input;
    sdk->logf(owner,"quay %.3f %.3f %.3f proposed %.3f %.3f %.3f retained=%d",
              input.x,input.y,input.z,proposed.x,proposed.y,proposed.z,int(accepted));
    return ok;
}
}

MSPR_MOD_EXPORT int MsprSdkModInit(const MsprSdkApi* api,MsprMod* self) {
    if (!MSPR_API_COMPATIBLE(api) || !MSPR_SCENE_HAS(api->scene,objectOf) ||
        !api->ue || !api->pluginIndex || api->gameTimeDateStamp!=GAME_BUILD || api->gameSizeOfImage!=0x9e1e000) return 1;
    sdk=api;
    owner=self;
    static constexpr uint8_t bytes[]={0x48,0x89,0x5c,0x24,0x20,0x55,0x56,0x57,0x41,0x54,0x41,0x55,0x41,0x56,
                                    0x41,0x57,0x48,0x8d,0xac,0x24,0x20,0xfa,0xff,0xff};
    static constexpr uint8_t lengths[]={5,1,1,1,2,2,2,2,8};
    auto spec=place("Outer Suburbs dock support",0x497e050,reinterpret_cast<void*>(project),&solve,bytes,lengths);
    MsprHook* hook{};
    auto status=api->hookCreate(&spec,&hook);
    if (status==MSPR_OK) status=api->hookInstall(&hook,1);
    if (status!=MSPR_OK && hook) api->hookRelease(hook);
    api->logf(self,"Outer Suburbs dock support %s build %u %s",api->statusName(status),unsigned(KOMP_BUILD),KOMP_TIME);
    return status==MSPR_OK ? 0 : 1;
}
