#pragma once
// Full, Steam 1.512.105.0. [NOT-TESTED] in game.
// The original Delete Spells by xConfused identified the TES message menu and
// RemoveSpell. This module owns the entire request, including the Unreal footer.
// Never run two handlers for the same shortcut.
#include <array>
#include <atomic>
#include <cstring>
#include <string>
#include <string_view>
#include <mutex>

namespace magic_delete {
using Byte = unsigned char;
using Callback = void (*)(void*, int);
using Dispatch = void (*)(void*, void*, void*, const char*, Callback, int);
using Dialog = bool (*)(const char*, void (*)(), int, const char*, ...);

struct Site { unsigned rva; std::array<Byte,8> bytes; };
constexpr Site sites[] = {
    {0x677e230,{0xb8,0xe9,0x03,0x00,0x00,0xc3,0xcc,0xcc}},
    {0x677dfbc,{0x02,0x9f,0xc0,0x00,0x00,0x00,0x88,0x98}},
    {0x677dfc8,{0xe8,0x03,0xeb,0xff,0xff,0x48,0x8b,0x5c}},
    {0x65da4d0,{0x40,0x53,0x48,0x83,0xec,0x20,0x0f,0xb6}},
    {0x677db98,{0x8b,0x44,0x24,0x78,0x41,0x88,0x84,0x24}},
    {0x4593de0,{0x48,0x8b,0x05,0x51,0xa9,0xd3,0x04,0xc3}},
    {0x490aeb0,{0x48,0x89,0x5c,0x24,0x08,0x48,0x89,0x6c}},
    {0x4912341,{0x48,0x8b,0x52,0x70,0xe8,0x66,0x8b,0xff}},
    {0x656f3d9,{0x48,0x8b,0x0d,0x28,0x03,0xeb,0x02,0x48}},
    {0x66f1f80,{0x8d,0x81,0x17,0xfc,0xff,0xff,0x83,0xf8}},
    {0x66f1f30,{0x40,0x53,0x48,0x83,0xec,0x20,0x48,0x8b}},
    {0x6568d40,{0x4c,0x89,0x4c,0x24,0x20,0x53,0x56,0x57}},
    {0x6569a70,{0x40,0x53,0x48,0x83,0xec,0x20,0xb2,0x01}},
    {0x6775da0,{0x48,0x8b,0xc4,0x48,0x89,0x58,0x08,0x48}},
    {0x6774a40,{0x48,0x89,0x5c,0x24,0x08,0x48,0x89,0x74}},
    {0x66f1ee0,{0x4c,0x8b,0x41,0x30,0x4d,0x85,0xc0,0x74}}
};

template<class T> T fieldAt(const void* ptr, unsigned offset) {
    T value{};
    std::memcpy(&value, static_cast<const Byte*>(ptr) + offset, sizeof value);
    return value;
}

template<class T> T game(unsigned offset) { return reinterpret_cast<T>(sdk->gameBase + offset); }

// Only the TES callback resolves and dereferences the old game's objects.
// The pairing entry is retained and released by the same dispatcher as a normal click.
struct Engine {
    static void* tile(int id) { return game<void*(*)(int)>(0x66f1f80)(id); }
    static void* menu() {
        auto* root = tile(1022);
        return root ? game<void*(*)(void*)>(0x66f1f30)(root) : nullptr;
    }
    static void* actor() { return *game<void**>(0x941f708); }
    static void* messageTile() { return tile(1001); }
    static bool occupied() { return messageTile() != nullptr; }
    static void* message() {
        auto* root=tile(1001);
        return root ? game<void*(*)(void*)>(0x66f1f30)(root) : nullptr;
    }
    static bool ordinary(void* page, int index) {
        auto* list = fieldAt<void*>(page,0x58);
        if (!list || !fieldAt<void*>(list,0x70)) return false;
        auto* cell = game<void*(*)(void*,int)>(0x6774a40)(page,index);
        const auto read = game<float(*)(void*,int)>(0x66f1ee0);
        return cell && read(cell,4027)==static_cast<float>(index) &&
               read(cell,4021)==4.0f && read(cell,4008)>=1001.0f;
    }
    static bool ask(const char* question, void (*reply)()) {
        // A non-click close takes the first answer. The first is always No.
        return game<Dialog>(0x6568d40)(question,reply,0,"LOC_HC_MenuGamesettings_sNo",
                                        "LOC_HC_MenuGamesettings_sYes",nullptr);
    }
    static bool owns(void* current, void (*marker)()) {
        return current && fieldAt<void(*)()>(current,0xb8)==marker;
    }
    static bool explicitYes(void* caller, void* window, void (*marker)()) {
        // Only MessageMenu's button path sets result = button - 4 + base
        // and calls Close here. Read it BEFORE Close substitutes a default.
        const auto origin=reinterpret_cast<uintptr_t>(caller)-sdk->gameBase;
        if (!window) {
            sdk->logf(owner,"Magic close refused: no window caller=%llX",static_cast<unsigned long long>(origin));
            return false;
        }
        const int base=fieldAt<Byte>(window,0xc0);
        const bool ours=fieldAt<void(*)()>(window,0xb8)==marker;
        auto* manager=game<void*(*)(int,int)>(0x65da4d0)(0,1);
        const int choice=manager ? fieldAt<Byte>(manager,0x128) : -1;
        return verifyChoice(origin,base,ours,manager!=nullptr,choice);
    }
    static bool verifyChoice(uintptr_t origin, int base, bool ours, bool haveManager, int choice) {
        sdk->logf(owner,"Magic close caller=%llX base=%d marker=%d choice=%d",
                  static_cast<unsigned long long>(origin),base,int(ours),choice);
        if (origin!=0x677dfcd) return refuse("not a button click");
        if (base!=0) return refuse("unexpected button base");
        if (!ours) return refuse("callback mismatch");
        if (!haveManager) return refuse("missing manager");
        if (choice!=1) return refuse("not Yes");
        return true;
    }
    static bool refuse(const char* why) {
        sdk->logf(owner,"Magic close refused: %s",why);
        return false;
    }
    static bool remove(void* person, void* spell) {
        auto fn = fieldAt<bool(*)(void*,void*)>(fieldAt<void*>(person,0),0x640);
        return fn && fn(person,spell);
    }
    static void refresh() { game<void(*)()>(0x6775da0)(); }
    static bool post(void* pair, Callback callback, int token) {
        auto* dispatcher = game<void*(*)()>(0x4593de0)();
        if (!dispatcher) return false;
        game<Dispatch>(0x490aeb0)(dispatcher,pair,nullptr,"KrinikMagicDelete",callback,token);
        return true;
    }
};

struct Identity {
    void* page{};
    void* person{};
    void* spell{};
    uint32_t form{};
    // TESFullName::cFullName, the string read by the menu at 6776994.
    // Own the key across threads. Never borrow the form's buffer on Unreal.
    std::array<char,512> key{};
    bool operator==(const Identity&) const = default;
    bool names(const char* localized) const {
        if (!key[0] || !localized || !*localized) return false;
        if (std::strncmp(key.data(),"LOC_",4)!=0 && std::strncmp(key.data(),"UI_",3)!=0)
            return std::strcmp(key.data(),localized)==0;
        std::array<char,2048> value{};
        uint32_t needed{};
        return sdk->ue->textFromKey && sdk->ue->textFromKey(key.data(),value.data(),
            static_cast<uint32_t>(value.size()),&needed)==MSPR_OK && std::strcmp(value.data(),localized)==0;
    }
};

template<class Native>
Identity resolve(void* expectedPage, int index) {
    if (!expectedPage || index <= 0 || index > 65535) return {};
    auto* page = Native::menu();
    auto* person = Native::actor();
    if (!page || !person || page != expectedPage || !fieldAt<Byte>(page,0xac) ||
        !Native::ordinary(page,index)) return {};
    // The list is one-based. A failed walk must not return its last valid element.
    auto* node = static_cast<Byte*>(page) + 0x70;
    for (int i=1; i<index && node; ++i) node = fieldAt<Byte*>(node,8);
    auto* spell = node ? fieldAt<void*>(node,0) : nullptr;
    if (!spell || fieldAt<Byte>(spell,8)!=0x10 || fieldAt<int>(spell,0x90)!=0) return {};
    const auto id = fieldAt<uint32_t>(spell,0x10);
    if (!id || id==UINT32_MAX || id==0x136 || id==0xa97df || id==0x47ae9) return {};
    Identity row{page, person, spell, id};
    auto* label=fieldAt<const char*>(spell,0x38);
    if (!label) return {};
    const auto n=strnlen_s(label,row.key.size());
    if (!n || n==row.key.size()) return {};
    std::memcpy(row.key.data(),label,n);
    return row;
}

// A stage has one writer. Each asynchronous hop must claim its expected stage.
// A menu exit invalidates the epoch even if the click is still queued.
enum class Stage { idle, preparing, queued, reading, asking, closing, recheck, checking, confirmed, applying, waiting };
template<class Native> struct Request {
    static inline std::atomic<Stage> stage{Stage::idle};
    static inline std::atomic<unsigned> epoch{};
    static inline unsigned opened{};
    static inline int serial{}, index{};
    static inline void* window{};
    static inline void* ownTile{};
    static inline bool rendered{};
    static inline int waits{};
    static constexpr int maxFrames=24;
    static inline MsprSubscription* frameHandle{};
    static inline int frameTicket{};
    static inline std::mutex guard;
    static inline Identity focus{};
    static inline int focusIndex{};
    static inline unsigned focusEpoch{};
    static inline uint64_t revision{}, selectedRevision{};
    static inline bool replacedInPlace{};
    // Only the ASCII ticket crosses the legacy byte-to-wide boundary.
    // The full localized question stays on Unreal's game thread.
    static inline std::string question;
    static inline char marker[48]{};
    static inline std::atomic<int> displayed{};
    static inline Identity original{};
    static inline MsprWeak model{};
    static inline Costs uiCost{"Magic delete request"}, coreCost{"Magic delete TES"};

    static bool enter(Stage expected, Stage next) { return stage.compare_exchange_strong(expected,next); }
    static void finish() {
        displayed.store(0);
        stage.store(Stage::idle);
    }
    static void refused(const char* why) {
        sdk->logf(owner,"Magic refusal ticket=%d index=%d wait_frames=%d reason=%s",serial,index,waits,why);
        finish();
    }
    static bool rendering() {
        const auto current=stage.load();
        return current==Stage::reading || current==Stage::asking;
    }
    // Called only on Unreal's game thread, as is start(). Transfer ownership of
    // the new text to the return slot. The view model's own text remains intact.
    static bool render(std::string_view input, MsprFText& result) {
        if (!rendering()) return false;
        while (!input.empty() && (input.back()==' ' || input.back()=='\n' || input.back()=='\r')) input.remove_suffix(1);
        // d425first: the initial empty value precedes the real text by 1-2 ms.
        // Never allow an initial blank to substitute for a presented question.
        if (input.empty() && !rendered) return false;
        if (input!=marker) {
            revoke("marker mismatch");
            return false;
        }
        const int token=serial;
        MsprFText replacement{};
        const auto status=sdk->ue->textFromUtf8(question.c_str(),&replacement);
        if (status!=MSPR_OK || !replacement.data || !rendering() || serial!=token) {
            if (status==MSPR_OK) sdk->ue->textRelease(&replacement);
            revoke("text conversion failed");
            sdk->logf(owner,"Magic prompt refused ticket=%d status=%d",token,int(status));
            return false;
        }
        sdk->ue->textRelease(&result);
        result=replacement;
        if (!rendered) sdk->logf(owner,"Magic prompt rendered ticket=%d",token);
        rendered=true;
        return true;  // A getter can be called by diagnostics. It never authorizes a deletion.
    }
    static void revoke(const char* why) {
        displayed.store(0);
        if (!rendering()) return;
        sdk->logf(owner,"Magic revoked ticket=%d reason=%s",serial,why);
        cancel();
    }
    // Called by the button pre-handler only, after validating both weak UI
    // identities and reading the visible label of the active modal.
    static bool authorize(int token, std::string_view visible) {
        if (!token || token!=serial || !rendered || stage.load()!=Stage::asking) return false;
        while (!visible.empty() && (visible.back()==' ' || visible.back()=='\n' || visible.back()=='\r')) visible.remove_suffix(1);
        if (visible.empty() || visible!=question) {
            revoke("visible question mismatch");
            return false;
        }
        std::lock_guard lock(guard);
        if (stage.load()!=Stage::asking || !active() || token!=serial || !window) return false;
        displayed.store(token);
        return true;
    }
    static bool active() { return epoch.load()==opened; }
    static void cancel() {
        std::lock_guard lock(guard);
        ++epoch;
        // A pending dispatch can disappear with its world. An executing callback
        // retains exclusive access to the snapshot until it finishes or publishes.
        const auto now=stage.load();
        if (now==Stage::queued || now==Stage::asking || now==Stage::recheck || now==Stage::confirmed || now==Stage::waiting)
            refused("menu cancelled");
    }

    // Test the ticket and claim the stage under the same lock as cancellation.
    // Never hold it while posting work or calling either engine.
    static bool claim(int token, Stage expected, Stage next) {
        std::lock_guard lock(guard);
        if (stage.load()!=expected || serial!=token) {
            sdk->logf(owner,"Magic stale callback ticket=%d expected=%d stage=%d",token,int(expected),int(stage.load()));
            return false;
        }
        stage.store(next);
        return true;
    }
    static int publish(Stage waiting) {
        std::lock_guard lock(guard);
        if (!active()) { refused("expired before dispatch"); return 0; }
        stage.store(waiting);
        return serial;
    }

    // Inventories cross threads. Resolve on the core's hover event, then copy
    // only the identity under a short lock. Never dereference it from the UI.
    static void hover(void* page, int number) {
        const auto generation=epoch.load();
        const auto observed=resolve<Native>(page,number);
        std::lock_guard lock(guard);
        if (focusEpoch!=generation || focusIndex!=number) replacedInPlace=false;
        else if (focus.form && focus!=observed) replacedInPlace=true;
        if (focusEpoch!=generation || focusIndex!=number || focus!=observed) ++revision;
        focus=observed;
        focusIndex=number;
        focusEpoch=generation;
    }

    static bool same() {
        std::lock_guard lock(guard);
        const bool ok=active() && focusEpoch==opened && revision==selectedRevision && focusIndex==index && focus==original;
        if (!ok) sdk->logf(owner,"Magic focus ticket=%d epoch=%u/%u/%u revision=%llu/%llu index=%d/%d form=%08X/%08X identity=%d",
            serial,epoch.load(),focusEpoch,opened,static_cast<unsigned long long>(revision),
            static_cast<unsigned long long>(selectedRevision),focusIndex,index,focus.form,original.form,int(focus==original));
        return ok;
    }

    static void start(int number, const char* text) {
        if (!sdk->ue->isGameThread() || number<=0 || number>65535 || !text || !*text) {
            sdk->logf(owner,"Magic request refused index=%d invalid input or thread",number);
            return;
        }
        if (!enter(Stage::idle, Stage::preparing)) {
            sdk->logf(owner,"Magic busy index=%d stage=%d",number,int(stage.load()));
            return;
        }
        index=number;
        rendered=false;
        waits=0;
        serial=serial==INT_MAX ? 1 : serial+1;
        displayed.store(0);
        std::snprintf(marker,sizeof marker,"KrinikSpellPrompt%d",serial);
        Measure timer{uiCost};
        opened=epoch.load();
        {
            std::lock_guard lock(guard);
            if (focusEpoch!=opened) return refused("focus epoch");
            if (number!=focusIndex) return refused("focus index");
            if (!focus.form) return refused("no eligible focus");
            if (replacedInPlace) return refused("replaced row");
            original=focus;
            selectedRevision=revision;
        }
        if (!original.names(text)) return refused("name mismatch");
        auto* vm = currentMagicViewModel();
        const char* lang{};
        if (!vm) return refused("missing view model");
        if (number!=currentSpellIndex()) return refused("initial selection");
        if (sdk->ue->weakMake(vm,&model)!=MSPR_OK) return refused("weak view model");
        if (sdk->ue->gameLanguage(&lang)!=MSPR_OK || !lang ||
            (std::strcmp(lang,"ru") && std::strcmp(lang,"en"))) return refused("unsupported language");
        auto* pair = fieldAt<void*>(vm,0x70);
        if (!pair) return refused("no initial pairing");
        const bool ru = std::strcmp(lang,"ru")==0;
        try {
            question = std::string(ru ? "Удалить заклинание «" : "Delete the spell “") + text + (ru ? "»?" : "”?");
        } catch (...) { return refused("question allocation"); }
        const int token=publish(Stage::queued);
        if (token && !Native::post(pair,show,token)) {
            sdk->logf(owner,"Magic show dispatch refused ticket=%d",token);
            claim(token,Stage::queued,Stage::idle);
        }
    }

    static void show(void* pair, int token) {
        if (!claim(token,Stage::queued,Stage::reading)) return;
        Measure timer{coreCost};
        if (!pair) return refused("show missing pair");
        if (!same()) return refused("show stale focus");
        if (Native::occupied()) return refused("another dialog");
        if (resolve<Native>(fieldAt<void*>(pair,0),index)!=original) return refused("show spell identity");
        if (!Native::ask(marker,discard)) return refused("ask failed");
        ownTile=Native::messageTile();
        window=Native::message();
        if (!ownTile || !window) return refused("ask no window");
        sdk->logf(owner,"Magic asking ticket=%d form=%08X index=%d",token,original.form,index);
        publish(Stage::asking);
    }

    // The global response slot has no request number. Its callbacks, however
    // late or repeated, have no authority over a later window.
    static void discard() {}
    static int closing(void* dialog, bool yes) {
        {
            std::lock_guard lock(guard);
            if (stage.load()!=Stage::asking) {
                sdk->logf(owner,"Magic close refused stage=%d expired dialog",int(stage.load()));
                return 0;
            }
            if (!dialog || dialog!=window || Native::messageTile()!=ownTile) {
                window=nullptr;
                refused("different or missing dialog");
                return 0;
            }
            // Retain identities for comparison only. Never dereference a past modal.
            stage.store(Stage::closing);
        }
        if (!yes) { refused("no explicit confirmation"); return 0; }
        if (!same()) { refused("closing stale focus"); return 0; }
        if (resolve<Native>(original.page,index)!=original) { refused("closing spell identity"); return 0; }
        if (displayed.exchange(0)!=serial) {
            refused("no verified visible question at click");
            return 0;
        }
        return publish(Stage::recheck);
    }
    static void closed(int token) {
        if (!token || !claim(token,Stage::recheck,Stage::recheck)) return;
        const auto status=sdk->ue->runOnGameThread(check,reinterpret_cast<void*>(static_cast<uintptr_t>(token)));
        if (status!=MSPR_OK) {
            sdk->logf(owner,"Magic recheck dispatch refused ticket=%d status=%d",token,int(status));
            claim(token,Stage::recheck,Stage::idle);
        }
    }

    static void check(void* arg) {
        const int token=static_cast<int>(reinterpret_cast<uintptr_t>(arg));
        if (!claim(token,Stage::recheck,Stage::checking)) return;
        Measure timer{uiCost};
        auto* vm = currentMagicViewModel();
        if (!active()) return refused("recheck expired");
        if (!vm) return refused("recheck no active menu");
        if (vm!=sdk->ue->weakGet(&model)) return refused("recheck changed view model");
        if (currentSpellIndex()!=index) return refused("recheck changed selection");
        auto* pair = fieldAt<void*>(vm,0x70);
        if (!pair) return refused("recheck no pairing");
        if (publish(Stage::confirmed) && !Native::post(pair,apply,token)) {
            sdk->logf(owner,"Magic apply dispatch refused ticket=%d",token);
            claim(token,Stage::confirmed,Stage::idle);
        }
    }

    // Only the Unreal thread owns the one-shot frame subscription. No saved
    // pairing crosses a frame. Each retry reacquires the weak model, checks the
    // selection, and posts to TES through the current pairing.
    static bool disarm() {
        if (!frameHandle) return true;
        const auto status=sdk->unsubscribe(frameHandle);
        if (status!=MSPR_OK) {
            frameTicket=0; // Inert until a later request can retry cleanup.
            sdk->logf(owner,"Magic frame unsubscribe failed status=%d",int(status));
            return false;
        }
        frameHandle=nullptr;
        frameTicket=0;
        return true;
    }
    static void frame(void* user,const MsprEvent*) {
        const int token=static_cast<int>(reinterpret_cast<uintptr_t>(user));
        if (token!=frameTicket || !frameHandle) return;
        if (!disarm()) {
            claim(token,Stage::waiting,Stage::idle);
            return;
        }
        if (claim(token,Stage::waiting,Stage::recheck)) check(user);
    }
    static void arm(void* user) {
        const int token=static_cast<int>(reinterpret_cast<uintptr_t>(user));
        if (!claim(token,Stage::waiting,Stage::waiting)) return;
        if (frameHandle && frameTicket==token) return;
        if (!disarm() || !sdk->subscribe || !sdk->unsubscribe) {
            sdk->logf(owner,"Magic frame unavailable ticket=%d",token);
            claim(token,Stage::waiting,Stage::idle);
            return;
        }
        MsprSubscription* handle{};
        const auto status=sdk->subscribe(MSPR_EVENT_GAME_FRAME,frame,user,&handle);
        if (status!=MSPR_OK || !handle) {
            sdk->logf(owner,"Magic frame subscription failed ticket=%d status=%d",token,int(status));
            claim(token,Stage::waiting,Stage::idle);
            return;
        }
        frameHandle=handle;
        frameTicket=token;
    }
    static void afterFrame(int token) {
        ++waits;
        if (!publish(Stage::waiting)) return;
        const auto status=sdk->ue->runOnGameThread(arm,reinterpret_cast<void*>(static_cast<uintptr_t>(token)));
        if (status!=MSPR_OK) {
            sdk->logf(owner,"Magic frame dispatch refused ticket=%d status=%d",token,int(status));
            claim(token,Stage::waiting,Stage::idle);
        }
    }
    static void apply(void* pair, int token) {
        if (!claim(token,Stage::confirmed,Stage::applying)) return;
        Measure timer{coreCost};
        if (!pair) return refused("apply missing pair");
        if (!same()) return refused("apply stale focus");
        if (auto* tile=Native::messageTile()) {
            auto* dialog=Native::message();
            if (tile!=ownTile || dialog!=window || !Native::owns(dialog,discard))
                return refused("apply foreign dialog");
            if (waits>=maxFrames) return refused("closing dialog timeout");
            return afterFrame(token);
        }
        if (resolve<Native>(fieldAt<void*>(pair,0),index)!=original) return refused("apply spell identity");
        if (!active()) return refused("apply expired");
        const bool removed = Native::remove(original.person,original.spell);
        if (removed) Native::refresh();
        sdk->logf(owner,"Magic delete %08X index=%d removed=%d ticket=%d wait_frames=%d",
                  original.form,index,int(removed),token,waits);
        finish();
    }
};
using Delete = Request<Engine>;
inline void (*stockHover)(void*,int);
inline void (*stockClose)();
inline MsprHook* hooks[2]{};
void onHover(void* page, int number) {
    Measure timer{Delete::coreCost};
    Delete::hover(page,number);
    stockHover(page,number);
}
void onClose() {
    int number=0;
    if (Delete::stage.load()==Stage::asking) {
        auto* modal=Engine::message();
        number=Delete::closing(modal,Engine::explicitYes(_ReturnAddress(),modal,Delete::discard));
    }
    stockClose();
    Delete::closed(number);
}
// A failed release still owns its handle. Do not overwrite it on a later
// attempt. A stale handle is dead only if the SDK confirms that via query.
bool releaseCreated() {
    bool clean=true;
    for (unsigned i=2; i>0; --i) {
        auto& handle=hooks[i-1];
        if (!handle) continue;
        const auto status=sdk->hookRelease(handle);
        MsprHookInfo info{sizeof info};
        if (status==MSPR_OK || (status==MSPR_E_STATE && sdk->hookQuery &&
                               sdk->hookQuery(handle,&info)==MSPR_E_STATE)) handle=nullptr;
        else {
            sdk->logf(owner,"Magic hookRelease slot=%u status=%d",i-1,int(status));
            clean=false;
        }
    }
    return clean;
}
bool attach() {
    if (!releaseCreated()) return false;
    constexpr Byte hoverCode[]={0x40,0x53,0x48,0x83,0xec,0x20,0x80,0xb9,0xac,0,0,0,0,0x48,0x8b,0xd9};
    constexpr Byte closeCode[]={0x40,0x56,0x48,0x83,0xec,0x30,0xb9,0xe9,0x03,0,0,0xe8,0xa0,0x54,0xf7,0xff};
    constexpr Byte hoverLengths[]={2,4,7,3}, closeLengths[]={2,4,5,5};
    MsprHookSpec specs[]={
        place("Magic inventory focus",0x6774440,reinterpret_cast<void*>(&onHover),&stockHover,hoverCode,hoverLengths),
        place("Explicit message choice",0x677cad0,reinterpret_cast<void*>(&onClose),&stockClose,closeCode,closeLengths)
    };
    specs[1].flags=MSPR_HOOK_RELOCATE;
    // hookInstall is atomic. Only created, never installed, handles reach cleanup.
    unsigned made=0;
    for (; made<2; ++made) {
        MsprHook* handle{};
        const auto status=sdk->hookCreate(&specs[made],&handle);
        if (status!=MSPR_OK) {
            sdk->logf(owner,"Magic hookCreate %s status=%d",specs[made].name,int(status));
            break;
        }
        hooks[made]=handle;
    }
    if (made==2) {
        const auto status=sdk->hookInstall(hooks,2);
        if (status==MSPR_OK) return true;
        sdk->logf(owner,"Magic hookInstall status=%d",int(status));
    }
    releaseCreated();
    return false;
}
} // namespace magic_delete

bool checkDeleteBuild() {
    if (!sdk->gameBase || sdk->gameTimeDateStamp!=GAME_BUILD || sdk->gameSizeOfImage!=0x9e1e000 ||
        !sdk->ue->runOnGameThread) {
        sdk->logf(owner,"Magic game build status=%d",int(MSPR_E_GAME_BUILD));
        return false;
    }
    if (GetModuleHandleW(L"DeleteSpells.dll")) {
        sdk->logf(owner,"Magic legacy DeleteSpells.dll status=%d",int(MSPR_E_STATE));
        return false;
    }
    for (const auto& place:magic_delete::sites) {
        if (std::memcmp(magic_delete::game<const void*>(place.rva),place.bytes.data(),place.bytes.size())!=0) {
            sdk->logf(owner,"Magic guard exe+%X status=%d",place.rva,int(MSPR_E_PROLOGUE_MISMATCH));
            return false;
        }
    }
    return true;
}
bool initDelete() { return magic_delete::attach(); }

bool wantsQuestion() { return magic_delete::Delete::rendering(); }
int questionTicket() { return wantsQuestion() ? magic_delete::Delete::serial : 0; }
void revokeQuestion(const char* why) { magic_delete::Delete::revoke(why); }
bool authorizeQuestion(int token, const std::string& visible) {
    return magic_delete::Delete::authorize(token,visible);
}
bool renderQuestion(const std::string& value, MsprFText& result) {
    return magic_delete::Delete::render(value,result);
}
void cancelSpell() { magic_delete::Delete::cancel(); }
void requestSpell(int index, const char* localizedName) {
    magic_delete::Delete::start(index,localizedName);
}
