// KOMP creature manager. Lua owns identity and growth. Only the TES thread
// places references and reads or changes actor values. No engine pointer is queued.
#define NOMINMAX
#include <windows.h>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <shared_mutex>
#include <unordered_map>
#include <LuaMadeSimple/LuaMadeSimple.hpp>
#include "msprsdk_rules.h"
#include "msprsdk_scene.h"
#include "msprsdk_save.h"

MSPR_MOD_MANIFEST("krinik.population", "Krinik Oblivion NPC Manager", "Krinik", 0, 4, 0);

namespace {
using U = uint32_t;
const MsprSdkApi* sdk;
MsprSubscription *ticks, *loads, *saves;
MsprMod* owner;
MsprHook* hook;

// The SDK has no setter for GetLevel. These fields and this function are
// specific to the supported Win64 build. Check the image and the SDK signature.
struct Form { void* table; uint8_t kind; uint8_t pad[7]; U id; };
static_assert(offsetof(Form,id)==0x10);
Form* species(Form* actor) {
    return *reinterpret_cast<Form**>(reinterpret_cast<char*>(actor)+0x50);
}
struct Binding { U base; short level; };
std::unordered_map<U,Binding> levels;
std::shared_mutex gate;
using Level=short(*)(Form*);
Level original,gameLevel;
short levelOf(Form* actor) {
    if (actor && actor->kind==0x33 && actor->id>>24==0xff) {
        std::shared_lock lock(gate);
        auto it=levels.find(actor->id);
        if (it!=levels.end()) {
            auto base=species(actor);
            if (base && base->id==it->second.base) return it->second.level;
        }
    }
    return original(actor);
}

bool install(const MsprSdkApi* api) {
    auto game=reinterpret_cast<char*>(GetModuleHandleW(nullptr));
    auto nt=reinterpret_cast<IMAGE_NT_HEADERS64*>(game+reinterpret_cast<IMAGE_DOS_HEADER*>(game)->e_lfanew);
    if (nt->FileHeader.TimeDateStamp!=4052776868u || nt->OptionalHeader.SizeOfImage!=165797888u) return false;
    static constexpr uint8_t signature[]={0x48,0x89,0x5c,0x24,0x08,0x48,0x89,0x74,0x24,0x10,0x57,0x48,0x83,0xec,0x20,0x48};
    gameLevel=reinterpret_cast<Level>(game+106632752);
    MsprHookSpec spec{sizeof(MsprHookSpec),0,"KOMP Actor::GetLevel",reinterpret_cast<void*>(gameLevel),
        reinterpret_cast<void*>(levelOf),reinterpret_cast<void**>(&original),
        signature,sizeof signature,0,nullptr};
    if (api->hookCreate(&spec,&hook)!=MSPR_OK) return false;
    if (api->hookInstall(&hook,1)==MSPR_OK) return true;
    api->hookRelease(hook);
    return false;
}

// id=0 places a new creature. A nonzero id can ONLY restore a level or
// observe the reference. Never infer a missing bonus from current health.
struct Job { U id,base,level,initial,desired; int distance; };
enum Stage {Idle,Writing,Waiting,Executing,Complete,Reading};
std::atomic<Stage> stage{Idle};
std::atomic<U> generation{0};
U submitted;
Job job;
char reply[256];
char birth[256];
std::atomic<bool> applied{false};
std::atomic<U> saving{0};

// One job is in flight. A TES save can include the creature before the
// game-thread callback has attached it. Complete the same record on that
// save's writing edge. Never manufacture a second creature on recovery.
bool remember() {
    char name[48],row[288],prior[288];
    sprintf_s(name,"KOMP:actor:%08x",job.id);
    auto split=std::strchr(birth,'@');
    if (!split) return false;
    sprintf_s(row,"%.*s%u%s",int(split-birth),birth,job.id,split+1);
    auto status=sdk->save->get(owner,name,prior,sizeof prior,nullptr);
    if (status==MSPR_OK) return std::strcmp(prior,row)==0;
    if (status!=MSPR_E_NOT_FOUND) return false;
    return sdk->save->set(owner,name,row)==MSPR_OK;
}

const char* perform(Job& j) {
    const auto rules=sdk->rules;
    void* made=nullptr;
    if (!j.id) {
        if (rules->placeAtMe(j.base,nullptr,float(j.distance),&made)!=MSPR_OK || !made) return "placement";
        MsprActorTraits traits{};
        traits.size=sizeof traits;
        if (rules->actorTraits(made,&traits)!=MSPR_OK) return "traits";
        j.id=traits.formId;
    }
    if (j.id>>24!=0xff) return "reference";
    MsprSceneActor ref{};
    ref.formId=j.id;
    MsprActorValues values{};
    values.size=sizeof values;
    if (sdk->scene->actorValues(&ref,&values)!=MSPR_OK || values.formId!=j.id ||
        !values.tesRef || (made && made!=values.tesRef) || !(values.flags&MSPR_VALUES_CREATURE) ||
        (values.flags&(MSPR_VALUES_PLAYER|MSPR_VALUES_DEAD))) return "actor";
    auto actor=static_cast<Form*>(values.tesRef);
    if (actor->kind!=0x33 || actor->id!=j.id) return "identity";
    auto base=species(actor);
    if (!base || base->kind!=0x24 || base->id!=j.base) return "species";
    MsprActorValue hp{};
    hp.size=sizeof hp;
    if (rules->actorValue(actor,MSPR_AV_HEALTH,&hp)!=MSPR_OK) return "health";
    if (made && (hp.maximum!=float(j.initial) || hp.current!=hp.maximum || hp.scripts!=0)) return "original";
    if (j.level) {
        std::unique_lock lock(gate);
        auto [it,added]=levels.try_emplace(j.id,Binding{j.base,short(j.level)});
        if (!added && (made || it->second.base!=j.base || it->second.level!=short(j.level))) return "occupied";
    }
    float changed=0;
    if (made && j.desired!=j.initial) {
        auto delta=float(j.desired)-hp.maximum;
        if (rules->changeActorValue(actor,MSPR_AV_HEALTH,delta,MSPR_AV_KEEP,nullptr,&changed)!=MSPR_OK) {
            std::unique_lock lock(gate);
            levels.erase(j.id);
            return "change";
        }
    }
    applied=made!=nullptr;
    if (rules->actorValue(actor,MSPR_AV_HEALTH,&hp)!=MSPR_OK ||
        sdk->scene->actorValues(&ref,&values)!=MSPR_OK || values.tesRef!=actor ||
        hp.current!=values.health || hp.maximum!=values.healthMax) return "readback";
    // scene.level and Actor::GetLevel diverge on this build. Keep both readings.
    sprintf_s(reply,"%08x level=%d hp=%.9g/%.9g scripts=%.9g damage=%.9g changed=%.9g sceneLevel=%d mana=%.9g/%.9g fatigue=%.9g/%.9g",
        j.id,gameLevel(actor),hp.current,hp.maximum,hp.scripts,hp.damage,changed,values.level,
        values.magicka,values.magickaMax,values.fatigue,values.fatigueMax);
    return nullptr;
}

void tick(void*,const MsprEvent*) {
    if (stage.load()!=Waiting) return;
    stage=Executing;
    const char* error="load";
    try {
        if (submitted==generation.load()) error=perform(job);
    } catch (...) { error="allocation"; }
    if (error) sprintf_s(reply,"error %s %08x",error,job.id);
    stage=Complete;
}
void save(void*,const MsprEvent* event) {
    auto data=static_cast<const MsprSaveEvent*>(event->data);
    if (!data) return;
    if (data->phase==MSPR_SAVE_TES_WRITING) {
        // More than one TES part may be sent before the first map write.
        // All saves starting with the first one include this birth.
        const auto state=stage.load();
        if ((state==Complete || state==Reading) && applied && !saving.load()) saving=data->save;
        return;
    }
    if (data->phase==MSPR_SAVE_WRITING) {
        auto first=saving.load();
        if (first && data->save>=first && stage.load()==Complete &&
            submitted==generation.load() && applied && !remember()) {
            sdk->save->dropSave(owner,"KOMP: could not persist the newly placed creature");
            // A refused save does not undo placement. Leave the birth result
            // intact for collection and recheck the store on every attempt.
        }
        return;
    }
    if (data->phase!=MSPR_SAVE_TES_LOADING && data->phase!=MSPR_SAVE_NEW_GAME) return;
    ++generation;
    saving=0;
    std::unique_lock lock(gate);
    levels.clear();
}
}
extern "C" __declspec(dllexport) int MsprSdkModInit(const MsprSdkApi* api,MsprMod* self) {
    if (!MSPR_API_COMPATIBLE(api) || !api->scene || !api->rules ||
        !MSPR_SAVE_API_HAS(api->save,dropSave) ||
        !MSPR_RULES_HAS(api->rules,placeAtMe)) return 1;
    owner=self;
    if (api->subscribe(MSPR_EVENT_TES_SAVE,save,nullptr,&loads)!=MSPR_OK) return 1;
    if (api->subscribe(MSPR_EVENT_SAVE,save,nullptr,&saves)!=MSPR_OK ||
        api->subscribe(MSPR_EVENT_TES_TICK_END,tick,nullptr,&ticks)!=MSPR_OK || !install(api)) {
        if (ticks) api->unsubscribe(ticks);
        if (saves) api->unsubscribe(saves);
        api->unsubscribe(loads);
        return 1;
    }
    sdk=api;
    return 0;
}
// Keys and the UID counter share the SDK's per-save namespace. A load of a
// different character, including a save without any keys, clears that namespace.
extern "C" __declspec(dllexport) int storage(lua_State* state) {
    RC::LuaMadeSimple::Lua lua(state);
    if (!sdk || !lua.is_number()) return 0;
    const auto op=lua.get_number();
    if (!lua.is_string()) return 0;
    const auto key=lua.get_string();
    if (key.size()>MSPR_SAVE_KEY_MAX || !key.starts_with("KOMP:") ||
        key.find('\0')!=key.npos) return 0;
    char name[MSPR_SAVE_KEY_MAX+1]{};
    std::memcpy(name,key.data(),key.size());
    if (op==0) {
        char row[320];
        auto status=sdk->save->get(owner,name,row,sizeof row,nullptr);
        if (status==MSPR_OK) lua.set_string(row,std::strlen(row));
        else if (status==MSPR_E_NOT_FOUND) lua.set_string("absent",6);
        else return 0;
    } else if (op==1 && lua.is_string()) {
        const auto text=lua.get_string();
        char row[320]{};
        if (text.empty() || text.size()>=sizeof row || text.find('\0')!=text.npos) return 0;
        std::memcpy(row,text.data(),text.size());
        if (sdk->save->set(owner,name,row)!=MSPR_OK) return 0;
        lua.set_string("saved",5);
    } else if (op==2) {
        auto status=sdk->save->remove(owner,name);
        if (status!=MSPR_OK && status!=MSPR_E_NOT_FOUND) return 0;
        lua.set_string("removed",7);
    } else return 0;
    return 1;
}
extern "C" __declspec(dllexport) int submit(lua_State* state) {
    RC::LuaMadeSimple::Lua lua(state);
    if (!sdk) return 0;
    double v[6];
    for (int i=0;i<6;++i) {
        if (!lua.is_number()) return 0;
        auto n=v[i]=lua.get_number();
        if (!(n>=(i==5 ? -10000 : 0) && n<=UINT32_MAX && std::floor(n)==n)) return 0;
    }
    char row[sizeof birth]{};
    if (!v[1] || v[2]>SHRT_MAX || v[5]>10000) return 0;
    if (v[0]==0) {
        if (!v[2] || !v[3] || v[3]>65535 || !v[4] || std::abs(v[4]-v[3])>1000000) return 0;
        if (!lua.is_string()) return 0;
        auto text=lua.get_string();
        if (text.size()>=sizeof row || text.find("|@|")==text.npos ||
            text.find_first_not_of("0123456789|@e+.")!=text.npos) return 0;
        std::memcpy(row,text.data(),text.size());
    } else if (v[0]<0xff000000 || v[3] || v[4] || v[5]) return 0;
    Stage expected=Idle;
    if (!stage.compare_exchange_strong(expected,Writing)) return 0;
    submitted=generation.load();
    saving=0;
    applied=false;
    std::memcpy(birth,row,sizeof birth);
    job={U(v[0]),U(v[1]),U(v[2]),U(v[3]),U(v[4]),int(v[5])};
    stage=Waiting;
    lua.set_string("queued",6);
    return 1;
}
extern "C" __declspec(dllexport) int collect(lua_State* state) {
    RC::LuaMadeSimple::Lua lua(state);
    Stage expected=Complete;
    if (!stage.compare_exchange_strong(expected,Reading)) return 0;
    if (submitted!=generation.load()) strcpy_s(reply,"error load");
    else if (applied && !remember()) {
        stage=Complete;
        lua.set_string("blocked",7);
        return 1;
    }
    lua.set_string(reply,strlen(reply));
    stage=Idle;
    return 1;
}
extern "C" __declspec(dllexport) int release(lua_State* state) {
    RC::LuaMadeSimple::Lua lua(state);
    U args[3];
    for (auto& v:args) {
        if (!lua.is_number()) return 0;
        auto n=lua.get_number();
        if (!(n>0 && n<=UINT32_MAX && n==std::floor(n))) return 0;
        v=U(n);
    }
    if (stage.load()!=Idle || args[2]>SHRT_MAX) return 0;
    {
        std::unique_lock lock(gate);
        auto it=levels.find(args[0]);
        if (it==levels.end() || it->second.base!=args[1] || it->second.level!=short(args[2])) return 0;
        levels.erase(it);
    }
    lua.set_string("released",8);
    return 1;
}
