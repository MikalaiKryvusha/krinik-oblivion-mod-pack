// SDK 39 failure injection. Compile as a separate C++20 executable with the
// same include paths and build_info.h as the module. Never loads the game.
#include <cstdarg>
#include <cstdlib>
#include <iostream>
#include <set>
#include <string>
#include "../combat.cpp"

namespace fixture {
void require(bool ok, const char* message) {
    if (!ok) { std::cerr << "FAIL " << message << '\n'; std::exit(2); }
}
std::string logText;
void logLine(MsprMod*, const char* fmt, ...) {
    char text[512]{};
    va_list args;
    va_start(args, fmt);
    vsnprintf(text, sizeof text, fmt, args);
    va_end(args);
    logText += std::string(text) + "\n";
}

enum class Fail { none, worldEvent, pairEvent, tickEvent, firstArrow, secondArrow, arrows, firstKey, secondKey, keys };
Fail fail;
std::set<uint32_t> events;
std::set<MsprHook*> created, active;
int handles[4], subscriptions[3];
unsigned ruleCalls;
uint32_t eventIds[]{MSPR_EVENT_WORLD, MSPR_EVENT_REF_PAIRED, MSPR_EVENT_TES_TICK};
MsprStatus subscribe(uint32_t id, MsprEventHandler, void*, MsprSubscription** out) {
    for (unsigned i=0; i<3; ++i) if (eventIds[i]==id) {
        if ((i==0 && fail==Fail::worldEvent) || (i==1 && fail==Fail::pairEvent) ||
            (i==2 && fail==Fail::tickEvent)) return MSPR_E_LIMIT;
        require(events.insert(id).second, "duplicate subscription");
        *out=reinterpret_cast<MsprSubscription*>(&subscriptions[i]);
        return MSPR_OK;
    }
    return MSPR_E_ARGS;
}
MsprStatus unsubscribe(MsprSubscription* h) {
    for (unsigned i=0; i<3; ++i) if (h==reinterpret_cast<MsprSubscription*>(&subscriptions[i])) {
        require(events.erase(eventIds[i])==1, "wrong subscription");
        return MSPR_OK;
    }
    return MSPR_E_ARGS;
}
MsprStatus create(const MsprHookSpec* spec, MsprHook** out) {
    constexpr uint32_t sites[]{SEND_ARROW_HIT,COUNT_TOUCH,SAY_KEY,TAKE_OFF};
    constexpr Fail faults[]{Fail::firstArrow,Fail::secondArrow,Fail::firstKey,Fail::secondKey};
    for (unsigned i=0; i<4; ++i) if (reinterpret_cast<uintptr_t>(spec->target)==sdk->gameBase+sites[i]) {
        if (fail==faults[i]) return MSPR_E_PROLOGUE_MISMATCH;
        *out=reinterpret_cast<MsprHook*>(&handles[i]);
        require(created.insert(*out).second,"duplicate hook");
        return MSPR_OK;
    }
    return MSPR_E_ARGS;
}
MsprStatus install(MsprHook* const* h, uint32_t count) {
    require(count==2 && created.contains(h[0]) && created.contains(h[1]),"invalid batch");
    const bool arrows=h[0]==reinterpret_cast<MsprHook*>(&handles[0]);
    if (fail==(arrows ? Fail::arrows : Fail::keys)) return MSPR_E_FREEZE;
    active.insert(h,h+count);
    return MSPR_OK;
}
void run(Fail failure) {
    fail=failure;
    events.clear(); created.clear(); active.clear(); ruleCalls=0; logText.clear();
    MsprSdkApi api{};
    MsprUeApi ue{};
    MsprSceneApi scene{};
    MsprRulesApi rules{};
    api.size=sizeof api; api.version=MSPR_API_VERSION;
    api.ue=&ue; ue.size=sizeof ue; api.scene=&scene; scene.size=sizeof scene;
    api.rules=&rules; rules.size=sizeof rules;
    // A nonmatching optional duration site avoids any executable patch in the fixture.
    unsigned char site[32]{};
    api.gameBase=reinterpret_cast<uintptr_t>(site)-ARROW_TIME;
    api.gameTimeDateStamp=GAME_BUILD;
    api.logf=logLine;
    api.statusName=[](MsprStatus) {return "fixture";};
    api.subscribe=subscribe; api.unsubscribe=unsubscribe;
    api.hookCreate=create; api.hookInstall=install;
    api.hookRelease=[](MsprHook* h)->MsprStatus {
        require(!active.contains(h) && created.erase(h)==1,"release of installed or foreign hook");
        return MSPR_OK;
    };
    rules.hook=[](uint32_t, uint32_t, MsprRuleHandler, void*, MsprRuleHook**)->MsprStatus {
        ++ruleCalls; return MSPR_OK;
    };
    const int rc=MsprSdkModInit(&api,nullptr);
    if (fail==Fail::worldEvent) {
        require(rc==1 && created.empty() && events.empty() && ruleCalls==0,"WORLD refusal leaked state");
        require(logText.find("WORLD status=17")!=std::string::npos,"missing WORLD status");
        return;
    }
    bool arrows=fail==Fail::none || fail>=Fail::firstKey;
    bool keys=fail<Fail::firstKey;
    require(rc==0 && ruleCalls==1 && events.contains(MSPR_EVENT_WORLD),"required setup");
    require(events.size()==(arrows ? 3u:1u),"unreleased arrow subscription");
    require(created==active,"unreleased created hook");
    for (unsigned i=0;i<4;++i)
        require(active.contains(reinterpret_cast<MsprHook*>(&handles[i]))==(i<2 ? arrows:keys),"wrong hook pair");
}
}
int main() {
    using namespace fixture;
    for (auto f : {Fail::worldEvent,Fail::pairEvent,Fail::tickEvent,Fail::firstArrow,Fail::secondArrow,
                   Fail::arrows,Fail::firstKey,Fail::secondKey,Fail::keys,Fail::none}) run(f);
    std::cout<<"Combat: WORLD, both subscriptions, each create and install, clean start passed\n";
}
