// Run the actual request and confirmation state machine on an isolated pair and spell list.
#include "krinik_mspr.hpp"
#include <cassert>
#include <vector>
#include <iostream>
#include <cstdlib>
#include <cstdarg>

// Keep a broken variant visible to the runner without opening an assertion dialog.
#undef assert
#define assert(condition) do { if (!(condition)) { std::cerr << "FAIL " #condition << '\n'; std::exit(2); } } while(false)

struct MsprUObject { char data[0x70]; void* pairing; };
MsprUObject fixtureModel;
int selection = 2;
int currentSpellIndex() { return selection; }
MsprUObject* currentMagicViewModel() { return &fixtureModel; }
#include "delete.hpp"

namespace spell_fixture {
using namespace magic_delete;
using Block = std::array<unsigned char, 0x100>;
Block page{}, pairData{}, first{}, second{}, third{}, tail{};
int player, otherPlayer;
void* person = &player;
const char* language = "ru";
bool allow = true, available = true, failed = false, approve = true, rejectPost = false;
std::string title, wire;
bool renderOK=true, allowDisplay=true;
int freed{};
bool lingering{}, foreignWindow{}, foreignTile{}, foreignMarker{}, refuseFrame{};
MsprEventHandler nextFrame{};
void* nextUser{};
int subscription{};
int asks{}, attempts{}, refreshes{};
void (*reply)();
Callback queued{};
int ticket{};
template<class T> void put(Block& data, unsigned at, T v) { std::memcpy(data.data()+at,&v,sizeof v); }
struct Sim {
    static void* actor() { return person; }
    static bool occupied() { return !available; }
    static void* menu() { return page.data(); }
    static bool ordinary(void*, int) { return allow; }
    static bool post(void* pair, Callback next, int id) {
        assert(pair == pairData.data());
        if (rejectPost) return false;
        queued=next;
        ticket=id;
        return true;
    }
    static bool ask(const char* question, void (*response)()) {
        wire=question;
        assert(wire.starts_with("KrinikSpellPrompt"));
        assert(wire.find_first_not_of("0123456789",17)==std::string::npos);
        ++asks;
        reply=response;
        return !failed;
    }
    static void* message() { return foreignWindow ? static_cast<void*>(&otherPlayer) : &title; }
    static void* messageTile();
    static bool owns(void* dialog, void (*marker)()) {
        return !foreignMarker && dialog==&title && marker==reply;
    }
    static bool remove(void* who, void* spell) {
        assert(who==&player && spell==second.data());
        ++attempts;
        return !failed;
    }
    static void refresh() { ++refreshes; }
};
using Job=Request<Sim>;
void* Sim::messageTile() {
    if (!available || foreignTile) return &otherPlayer;
    const auto now=Job::stage.load();
    return now==Stage::reading || now==Stage::asking || lingering ? &wire : nullptr;
}
std::string logLines;
void logMessage(MsprMod*,const char* format,...) {
    char message[512]{};
    va_list args;
    va_start(args,format);
    vsnprintf(message,sizeof message,format,args);
    va_end(args);
    logLines+=message;
    logLines+='\n';
}

void failedHooks(MsprSdkApi& api) {
    static int created, released, failAt;
    static int handles[2]{};
    api.hookCreate=[](const MsprHookSpec*,MsprHook** out) -> MsprStatus {
        if (created==failAt) return MSPR_E_PROLOGUE_MISMATCH;
        *out=reinterpret_cast<MsprHook*>(&handles[created++]);
        return MSPR_OK;
    };
    api.hookInstall=[](MsprHook* const*,uint32_t count) -> MsprStatus {
        assert(count==2 && created==2);
        return MSPR_E_FREEZE;
    };
    api.hookRelease=[](MsprHook* h) -> MsprStatus {
        assert(h==reinterpret_cast<MsprHook*>(&handles[created-1-released]));
        ++released;
        return MSPR_OK;
    };
    for (failAt=0;failAt<=2;++failAt) {
        created=released=0;
        assert(!attach() && created==failAt && released==created);
        assert(!hooks[0] && !hooks[1]);
    }
    assert(logLines.find("hookCreate Magic inventory focus status=4")!=std::string::npos);
    assert(logLines.find("hookCreate Explicit message choice status=4")!=std::string::npos);
    assert(logLines.find("hookInstall status=14")!=std::string::npos);
    std::cout<<"native failure paths returned 0/1/2 created handles\n";
}

bool refusedRelease(MsprSdkApi& api) {
    static int ids[6]{}, allocations{}, live{};
    static bool refusing=true;
    api.hookCreate=[](const MsprHookSpec*, MsprHook** out)->MsprStatus {
        *out=reinterpret_cast<MsprHook*>(&ids[allocations++]);
        ++live;
        return MSPR_OK;
    };
    api.hookRelease=[](MsprHook*)->MsprStatus {
        if (refusing) return MSPR_E_FREEZE;
        --live;
        return MSPR_OK;
    };
    api.hookInstall=[](MsprHook* const*,uint32_t)->MsprStatus { return MSPR_E_FREEZE; };
    assert(!attach());
    const auto firstHandle=hooks[0], secondHandle=hooks[1];
    assert(!attach());
    const bool retained=allocations==2 && hooks[0]==firstHandle && hooks[1]==secondHandle;
    refusing=false;
    assert(!attach());
    std::cout<<"refused release retained="<<retained<<" live after retry="<<live<<'\n';
    return retained && !live && !hooks[0] && !hooks[1];
}
void display() {
    MsprFText result{};
    assert(Job::displayed.load()==0);
    const auto count=freed;
    const bool shown=Job::render(wire+" ",result);
    assert(shown==renderOK && freed==count+int(shown));
    assert(!Job::displayed.load());
    if (shown) assert(Job::authorize(ticket,title));
}
void start() {
    Job::hover(page.data(),1);
    Job::hover(page.data(),2);
    Job::start(2, "Огонь");
    if (Job::stage==Stage::queued) queued(pairData.data(),ticket);
    if (allowDisplay && Job::stage==Stage::asking) display();
}
void closeMessage(bool yes) { Job::closed(Job::closing(Sim::message(),yes)); }
void idle(int n=0) { assert(Job::stage == Stage::idle && attempts==n); }
void noPrompt() {
    int before=asks;
    start();
    idle();
    assert(asks==before);
}
void answerYes() {
    closeMessage(true);
    if (Job::stage==Stage::confirmed) queued(pairData.data(),ticket);
}

void tick() {
    assert(nextFrame);
    nextFrame(nextUser,nullptr);
    if (Job::stage==Stage::confirmed) queued(pairData.data(),ticket);
}

void delayedCases(MsprSdkApi& api) {
    api.subscribe=[](uint32_t kind,MsprEventHandler fn,void* arg,MsprSubscription** out)->MsprStatus {
        assert(kind==MSPR_EVENT_GAME_FRAME && !nextFrame);
        if (refuseFrame) return MSPR_E_LIMIT;
        nextFrame=fn;
        nextUser=arg;
        *out=reinterpret_cast<MsprSubscription*>(&subscription);
        return MSPR_OK;
    };
    api.unsubscribe=[](MsprSubscription* handle)->MsprStatus {
        assert(handle==reinterpret_cast<MsprSubscription*>(&subscription));
        nextFrame=nullptr;
        return MSPR_OK;
    };
    for (auto lang: {"ru","en"}) {
        language=lang;
        for (int frames:{0,1,3,Job::maxFrames}) {
            allowDisplay=false;
            start();
            MsprFText temp{};
            assert(!Job::render("",temp));
            assert(Job::stage==Stage::asking && !Job::displayed);
            display();
            lingering=frames>0;
            answerYes();
            for (int i=0;i<frames;++i) {
                assert(Job::stage==Stage::waiting && !attempts);
                lingering=i+1<frames;
                tick();
            }
            idle(1);
            assert(!nextFrame && refreshes==1 && Job::waits==frames);
            assert(logLines.find("wait_frames="+std::to_string(frames))!=std::string::npos);
            attempts=refreshes=0;
        }
    }
    language="ru";
    allowDisplay=true;
    start(); MsprFText temp{};
    assert(!Job::render("",temp)); answerYes(); idle();
    start(); lingering=true; answerYes();
    for (int i=0;i<Job::maxFrames;++i) tick();
    idle(); assert(!nextFrame && logLines.find("closing dialog timeout")!=std::string::npos);
    for (auto* flag:{&foreignTile,&foreignWindow,&foreignMarker}) {
        start(); answerYes(); assert(nextFrame);
        *flag=true; tick(); *flag=false; idle(); assert(!nextFrame);
    }
    start(); answerYes(); selection=1; tick(); selection=2; idle();
    start(); answerYes(); Job::hover(page.data(),1); tick(); idle();
    start(); answerYes(); Job::cancel(); tick(); idle();
    start(); refuseFrame=true; answerYes(); refuseFrame=false; idle();
    lingering=false;
    assert(!attempts && !refreshes && !nextFrame);
    std::cout<<"d425first: cold blank, 0/1/3/24 frames, timeout, foreign modal, selection, cancellation and retry passed\n";
}

void guards(MsprSdkApi& api) {
    std::size_t extent=0;
    for (const auto& site:sites) extent=std::max(extent,site.rva+site.bytes.size());
    std::vector<unsigned char> image(extent);
    api.gameBase=reinterpret_cast<uintptr_t>(image.data());
    api.gameTimeDateStamp=GAME_BUILD;
    api.gameSizeOfImage=0x9e1e000;
    for (auto& site:sites) std::memcpy(image.data()+site.rva,site.bytes.data(),8);
    assert(checkDeleteBuild());
    for (auto& site:sites) {
        image[site.rva]^=1;
        assert(!checkDeleteBuild());
        image[site.rva]^=1;
    }
    ++api.gameTimeDateStamp;
    assert(!checkDeleteBuild());
    api.gameBase=0;
}

void cases() {
    MsprSdkApi api{};
    MsprUeApi ue{};
    api.ue=&ue;
    api.logf=logMessage;
    sdk=&api;
    ue.isGameThread=[] { return 1; };
    ue.textFromUtf8=[](const char* text,MsprFText* out)->MsprStatus {
        if (!renderOK) return MSPR_E_STATE;
        title=text;
        out->data=&title;
        return MSPR_OK;
    };
    ue.textRelease=[](MsprFText*) { ++freed; };
    ue.gameLanguage=[](const char** s) -> MsprStatus { *s=language; return MSPR_OK; };
    ue.weakMake=[](const MsprUObject*,MsprWeak*) -> MsprStatus {return MSPR_OK;};
    ue.weakGet=[](const MsprWeak*) -> MsprUObject* {return &fixtureModel;};
    ue.runOnGameThread=[](MsprGameThreadTask callback,void* context) -> MsprStatus {
        if (!available) return MSPR_E_STATE;
        callback(context); return MSPR_OK;
    };
    guards(api);
    // Only the explicit second button of this exact modal, before stock Close.
    const uintptr_t click=0x677dfcd;
    assert(Engine::verifyChoice(click,0,true,true,1));
    assert(!Engine::verifyChoice(click-1,0,true,true,1));
    assert(!Engine::verifyChoice(click,1,true,true,1));
    assert(!Engine::verifyChoice(click,0,false,true,1));
    assert(!Engine::verifyChoice(click,0,true,false,1));
    for (int value:{0,2,255}) assert(!Engine::verifyChoice(click,0,true,true,value));
    failedHooks(api);
    const bool cleanNative=refusedRelease(api);
    put(pairData,0,page.data());
    fixtureModel.pairing=pairData.data();
    page[0xac]=1;
    put(page,0x70,first.data());
    put(page,0x78,tail.data());
    put(tail,0,second.data());
    first[8]=second[8]=third[8]=0x10;
    put(first,0x10,0x111u);
    put(third,0x10,0x222u);
    for (auto* form:{&first,&second,&third}) put(*form,0x38,"Огонь");
    for (unsigned id: {0u,0x136u,0xa97dfu,0x47ae9u,UINT32_MAX}) {put(second,0x10,id);noPrompt();}
    put(second,0x10,0x222u);
    // Drop a posted show on window replacement. Deliver it late only after
    // the new request owns the same stage, then exercise the other two hops.
    Job::hover(page.data(),2);
    Job::start(2,"Огонь");
    const int firstToken=ticket;
    Job::cancel();
    Job::hover(page.data(),2);
    Job::start(2,"Огонь");
    std::cout<<"replacement ticket changed="<<(firstToken!=ticket)<<'\n';
    assert(firstToken!=ticket && Job::stage==Stage::queued);
    Job::show(pairData.data(),firstToken);
    assert(Job::stage==Stage::queued && !asks);
    Job::show(pairData.data(),ticket);
    display();
    int oldCheck=Job::closing(Sim::message(),true);
    assert(oldCheck && Job::stage==Stage::recheck);
    Job::cancel();
    start();
    int newCheck=Job::closing(Sim::message(),true);
    Job::closed(oldCheck);
    Job::check(reinterpret_cast<void*>(static_cast<uintptr_t>(oldCheck)));
    assert(Job::stage==Stage::recheck && newCheck!=oldCheck);
    Job::closed(newCheck);
    assert(Job::stage==Stage::confirmed);
    const int oldApply=ticket;
    Job::cancel();
    start();
    closeMessage(true);
    assert(Job::stage==Stage::confirmed && ticket!=oldApply);
    Job::apply(pairData.data(),oldApply);
    assert(Job::stage==Stage::confirmed && !attempts);
    Job::cancel(); idle();
    assert(cleanNative);
    // A read from an external driver is never proof of a visible question.
    allowDisplay=false;
    MsprFText getter{};
    bool safe=true;
    for (const char* changed:{"?", "another message", ""}) {
        start();
        assert(Job::render(wire,getter));
        if (*changed) assert(!Job::render(changed,getter));
        answerYes();
        std::cout<<"getter then ["<<changed<<"] removals="<<attempts<<" refreshes="<<refreshes<<'\n';
        safe = safe && attempts==0 && refreshes==0;
        attempts=refreshes=0;
        Job::cancel();
    }
    allowDisplay=true;
    start();
    const int prior=ticket;
    Job::closing(&otherPlayer,true);
    const bool reset=Job::stage==Stage::idle;
    Job::hover(page.data(),2);
    Job::start(2,"Огонь");
    std::cout<<"other dialog closed idle="<<reset<<" retry="<<(prior!=ticket)<<'\n';
    assert(safe && reset && prior!=ticket && Job::stage==Stage::queued);
    assert(attempts==0 && refreshes==0);
    Job::cancel();
    delayedCases(api);
    allowDisplay=true;
    asks=0;
    for (int kind=1; kind<=9; ++kind) { put(second,0x90,kind); noPrompt(); }
    put(second,0x90,0);
    second[8]=0x15; noPrompt(); second[8]=0x10;
    allow=false; noPrompt(); allow=true;
    page[0xac]=0; noPrompt(); page[0xac]=1;
    available=false; noPrompt(); available=true;
    assert(!resolve<Sim>(page.data(),0).form && !resolve<Sim>(page.data(),3).form);
    put(tail,0,third.data()); put(third,0x10,0x333u);
    Job::hover(page.data(),1);
    Job::hover(page.data(),2);
    Job::start(2,"Огонь");
    assert(Job::stage==Stage::queued);
    put(tail,0,second.data());
    queued(pairData.data(),ticket);
    idle();
    assert(asks==0);
    Job::hover(page.data(),2);
    Job::start(2,"Огонь"); idle(); // same slot and label, but a different form
    Job::hover(page.data(),1); Job::hover(page.data(),2);
    Job::start(2,"wrong cached name"); idle();
    selection=3; Job::start(2,"wrong index"); idle(); selection=2;
    rejectPost=true; Job::start(2,"Огонь"); idle(); rejectPost=false;
    failed=true; start(); idle(); failed=false;
    allowDisplay=false; start(); const auto oldWire=wire; answerYes(); idle();
    assert(logLines.find("no verified visible question at click")!=std::string::npos);
    start();
    MsprFText other{};
    assert(!Job::render(oldWire,other));
    answerYes(); idle();
    allowDisplay=true;
    renderOK=false; start(); answerYes(); idle(); renderOK=true;
    language="xx"; noPrompt(); language="ru";
    start(); assert(title=="Удалить заклинание «Огонь»?");
    auto oldReply=reply;
    const int oldNumber=ticket;
    closeMessage(false); idle();
    language="en"; start(); assert(title=="Delete the spell “Огонь”?");
    oldReply(); Job::closed(oldNumber);
    assert(Job::stage==Stage::asking && !attempts);
    assert(!Job::closing(&otherPlayer,true)); idle();
    assert(!Job::displayed);
    start(); assert(Job::stage==Stage::asking);
    assert(!Job::authorize(ticket,"?")); answerYes(); idle();
    start(); assert(!Job::render("?",other)); assert(!Job::displayed); answerYes(); idle();
    start(); assert(!Job::render("foreign",other)); answerYes(); idle();
    start(); renderOK=false; assert(!Job::render(wire,other)); renderOK=true; answerYes(); idle();
    start(); assert(!Job::closing(nullptr,true)); idle();
    start(); assert(Job::stage==Stage::asking); Job::cancel(); idle();
    start(); Job::hover(page.data(),1); Job::hover(page.data(),2); answerYes(); idle();
    start(); closeMessage(false); idle(); // no global callback arrives
    start(); selection=1; closeMessage(true); idle(); selection=2;
    start(); available=false; closeMessage(true); idle(); available=true;
    start(); rejectPost=true; closeMessage(true); idle(); rejectPost=false;
    start(); put(second,0x10,0x333u); answerYes(); idle(); put(second,0x10,0x222u);
    start(); put(tail,0,third.data()); answerYes(); idle(); put(tail,0,second.data());
    start(); closeMessage(true); put(second,0x10,0x333u);
    queued(pairData.data(),ticket); idle(); put(second,0x10,0x222u);
    put(second,0x38,"LOC_FN_Probe");
    noPrompt(); // Missing lookup is never permission to trust a cached name.
    ue.textFromKey=[](const char* key,char* dest,uint32_t cap,uint32_t*) -> MsprStatus {
        if (std::strcmp(key,"LOC_FN_Probe")!=0) return MSPR_E_NOT_FOUND;
        strcpy_s(dest,cap,"Огонь"); return MSPR_OK;
    };
    start(); assert(Job::stage==Stage::asking); closeMessage(false); idle();
    put(second,0x38,"Огонь");
    start(); person=&otherPlayer; answerYes(); idle(); person=&player;
    start(); closeMessage(true); available=false; queued(pairData.data(),ticket); idle(); available=true;
    start(); failed=true; answerYes(); idle(1); assert(!refreshes); failed=false;
    start(); int originalTicket=ticket; Job::start(1,"duplicate"); assert(originalTicket==ticket);
    reply(); reply(); closeMessage(true); Job::closed(ticket); queued(pairData.data(),ticket-1); assert(attempts==1);
    queued(pairData.data(),ticket); queued(pairData.data(),ticket); idle(2);
    assert(refreshes==1);
    // Only one remaining row: there is no other selection to move to.
    // A replacement with the same spelling stays blocked until a fresh menu.
    Job::cancel();
    put(page,0x78,static_cast<void*>(nullptr));
    selection=1;
    Job::hover(page.data(),1);
    put(page,0x70,second.data());
    Job::hover(page.data(),1);
    Job::start(1,"Огонь"); idle(2);
    Job::hover(page.data(),1);
    Job::start(1,"Огонь"); idle(2);
    Job::cancel();
    Job::hover(page.data(),1);
    Job::start(1,"Огонь");
    assert(Job::stage==Stage::queued);
    queued(pairData.data(),ticket);
    assert(Job::stage==Stage::asking);
    display();
    answerYes(); idle(3);
    assert(refreshes==2);
    std::cout<<"single row: replacement refused, re-entry and explicit confirmation passed\n";
    std::cout<<"protected items, refusals, cancellation, stale selection, identity, retry and duplicate callbacks passed\n";
}
}
int main() { spell_fixture::cases(); }
