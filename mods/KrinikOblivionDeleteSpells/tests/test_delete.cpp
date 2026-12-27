// Run the actual request and confirmation state machine on an isolated pair and spell list.
#include "krinik_mspr.hpp"
#include <cassert>
#include <vector>
#include <iostream>
#include <cstdlib>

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
std::string title;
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
        title=question;
        ++asks;
        reply=response;
        return !failed;
    }
    static bool yes() { return approve; }
    static bool remove(void* who, void* spell) {
        assert(who==&player && spell==second.data());
        ++attempts;
        return !failed;
    }
    static void refresh() { ++refreshes; }
};
using Job=Request<Sim>;
void logMessage(MsprMod*,const char*,...) {}
void start() {
    Job::start(2, "Огонь");
    assert(Job::stage == Stage::queued);
    queued(pairData.data(),ticket);
}
void idle(int n=0) { assert(Job::stage == Stage::idle && attempts==n); }
void noPrompt() {
    int before=asks;
    start();
    idle();
    assert(asks==before);
}
void answerYes() {
    reply();
    assert(Job::stage==Stage::confirmed);
    queued(pairData.data(),ticket);
}

void guards(MsprSdkApi& api) {
    std::vector<unsigned char> image(0x6776000);
    api.gameBase=reinterpret_cast<uintptr_t>(image.data());
    api.gameTimeDateStamp=GAME_BUILD;
    api.gameSizeOfImage=0x9e1e000;
    for (auto& site:sites) std::memcpy(image.data()+site.rva,site.bytes.data(),8);
    assert(initDelete());
    for (auto& site:sites) {
        image[site.rva]^=1;
        assert(!initDelete());
        image[site.rva]^=1;
    }
    ++api.gameTimeDateStamp;
    assert(!initDelete());
    api.gameBase=0;
}

void cases() {
    MsprSdkApi api{};
    MsprUeApi ue{};
    api.ue=&ue;
    api.logf=logMessage;
    sdk=&api;
    ue.isGameThread=[] { return 1; };
    ue.gameLanguage=[](const char** s) -> MsprStatus { *s=language; return MSPR_OK; };
    ue.weakMake=[](const MsprUObject*,MsprWeak*) -> MsprStatus {return MSPR_OK;};
    ue.weakGet=[](const MsprWeak*) -> MsprUObject* {return &fixtureModel;};
    ue.runOnGameThread=[](MsprGameThreadTask callback,void* context) -> MsprStatus {
        if (!available) return MSPR_E_STATE;
        callback(context); return MSPR_OK;
    };
    guards(api);
    put(pairData,0,page.data());
    fixtureModel.pairing=pairData.data();
    page[0xac]=1;
    put(page,0x70,first.data());
    put(page,0x78,tail.data());
    put(tail,0,second.data());
    first[8]=second[8]=third[8]=0x10;
    put(first,0x10,0x111u);
    put(third,0x10,0x222u);
    for (unsigned id: {0u,0x136u,0xa97dfu,0x47ae9u,UINT32_MAX}) {put(second,0x10,id);noPrompt();}
    put(second,0x10,0x222u);
    for (int kind=1; kind<=9; ++kind) { put(second,0x90,kind); noPrompt(); }
    put(second,0x90,0);
    second[8]=0x15; noPrompt(); second[8]=0x10;
    allow=false; noPrompt(); allow=true;
    page[0xac]=0; noPrompt(); page[0xac]=1;
    available=false; noPrompt(); available=true;
    assert(!resolve<Sim>(pairData.data(),0).form && !resolve<Sim>(pairData.data(),3).form);
    selection=3; Job::start(2,"wrong index"); idle(); selection=2;
    rejectPost=true; Job::start(2,"refused"); idle(); rejectPost=false;
    failed=true; start(); idle(); failed=false;
    start(); assert(title=="Удалить заклинание «Огонь»?");
    approve=false; reply(); idle(); approve=true;
    language="en"; start(); assert(title=="Delete the spell “Огонь”?");
    Job::cancel(); reply(); idle();
    start(); selection=1; reply(); idle(); selection=2;
    start(); available=false; reply(); idle(); available=true;
    start(); rejectPost=true; reply(); idle(); rejectPost=false;
    start(); put(second,0x10,0x333u); answerYes(); idle(); put(second,0x10,0x222u);
    start(); put(tail,0,third.data()); answerYes(); idle(); put(tail,0,second.data());
    start(); person=&otherPlayer; answerYes(); idle(); person=&player;
    start(); reply(); available=false; queued(pairData.data(),ticket); idle(); available=true;
    start(); failed=true; answerYes(); idle(1); assert(!refreshes); failed=false;
    start(); int originalTicket=ticket; Job::start(1,"duplicate"); assert(originalTicket==ticket);
    reply(); reply(); queued(pairData.data(),ticket-1); assert(attempts==1);
    queued(pairData.data(),ticket); queued(pairData.data(),ticket); idle(2);
    assert(refreshes==1);
    std::cout<<"protected items, refusals, cancellation, stale selection, identity, retry and duplicate callbacks passed\n";
}
}
int main() { spell_fixture::cases(); }
