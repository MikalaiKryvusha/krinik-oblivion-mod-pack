// SDK 39 failure injection. Compile as a separate C++20 executable with the
// same include paths and build_info.h as the module. Never loads the game.
#include <cstdarg>
#include <cstdlib>
#include <iostream>
#include <set>
#include <string>
#include "../four_rings.cpp"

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

enum class Fail { none, create, save, install, queue };
Fail fail;
int handles[9], token;
unsigned count, failedIndex, queued;
bool listening, installed;
std::set<MsprHook*> created;
void run(Fail failure, unsigned index=0) {
    fail=failure;
    failedIndex=index; created.clear(); count=queued=0; listening=installed=false; logText.clear();
    MsprSdkApi api{};
    MsprUeApi ue{};
    MsprSaveApi store{};
    api.size=sizeof api; api.version=MSPR_API_VERSION;
    api.ue=&ue; ue.size=sizeof ue; api.save=&store; store.size=sizeof store;
    api.gameTimeDateStamp=GAME_BUILD;
    api.logf=logLine;
    api.statusName=[](MsprStatus) {return "fixture";};
    api.subscribe=[](uint32_t id, MsprEventHandler, void*, MsprSubscription** out)->MsprStatus {
        require(id==MSPR_EVENT_SAVE && !listening,"unexpected subscription");
        if (fail==Fail::save) return MSPR_E_LIMIT;
        listening=true; *out=reinterpret_cast<MsprSubscription*>(&token);
        return MSPR_OK;
    };
    api.unsubscribe=[](MsprSubscription* h)->MsprStatus {
        require(listening && h==reinterpret_cast<MsprSubscription*>(&token),"wrong unsubscribe");
        listening=false; return MSPR_OK;
    };
    api.hookCreate=[](const MsprHookSpec*, MsprHook** out)->MsprStatus {
        if (fail==Fail::create && count==failedIndex) return MSPR_E_PROLOGUE_MISMATCH;
        require(count<9,"unexpected hook");
        *out=reinterpret_cast<MsprHook*>(&handles[count++]);
        require(created.insert(*out).second,"duplicate hook");
        return MSPR_OK;
    };
    api.hookInstall=[](MsprHook* const*,uint32_t n)->MsprStatus {
        require(n==9 && created.size()==9 && listening,"wrong hook batch");
        if (fail==Fail::install) return MSPR_E_FREEZE;
        installed=true; return MSPR_OK;
    };
    api.hookRelease=[](MsprHook* h)->MsprStatus {
        require(!installed && created.erase(h)==1,"release of installed or foreign hook");
        return MSPR_OK;
    };
    ue.runOnGameThread=[](MsprGameThreadTask task,void*)->MsprStatus {
        require(installed && task==start,"wrong game-thread task");
        ++queued;
        return fail==Fail::queue ? MSPR_E_NOT_READY : MSPR_OK;
    };
    const int rc=MsprSdkModInit(&api,nullptr);
    if (fail==Fail::none || fail==Fail::queue) {
        require(rc==0 && installed && listening && created.size()==9 && queued==1,"lost core");
        if (fail==Fail::queue) require(logText.find("runOnGameThread status=18")!=std::string::npos,"missing queue code");
    } else {
        require(rc==1 && !listening && !installed && !queued && created.empty(),"failed init leaked state");
    }
}
}
int main() {
    using namespace fixture;
    run(Fail::install);
    run(Fail::save);
    for (unsigned i=0;i<9;++i) run(Fail::create,i);
    run(Fail::queue);
    run(Fail::none);
    std::cout<<"FourRings: nine create refusals, SAVE, install, figure queue, clean start passed\n";
}
