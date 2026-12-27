#pragma once
// Full, Steam 1.512.105.0. [NOT-TESTED] in game.
// The original Delete Spells by xConfused identified the TES message menu and
// RemoveSpell. This module owns the entire request, including the Unreal footer.
// Never run two handlers for the same shortcut.
#include <array>
#include <atomic>
#include <cstring>
#include <string>

namespace magic_delete {
using Byte = unsigned char;
using Callback = void (*)(void*, int);
using Dispatch = void (*)(void*, void*, void*, const char*, Callback, int);
using Dialog = bool (*)(const char*, void (*)(), int, const char*, ...);

struct Site { unsigned rva; std::array<Byte,8> bytes; };
constexpr Site sites[] = {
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
    static bool occupied() { return tile(1016) != nullptr; }
    static bool ordinary(void* page, int index) {
        auto* list = fieldAt<void*>(page,0x58);
        if (!list || !fieldAt<void*>(list,0x70)) return false;
        auto* cell = game<void*(*)(void*,int)>(0x6774a40)(page,index);
        const auto read = game<float(*)(void*,int)>(0x66f1ee0);
        return cell && read(cell,4027)==static_cast<float>(index) &&
               read(cell,4021)==4.0f && read(cell,4008)>=1001.0f;
    }
    static bool ask(const char* question, void (*reply)()) {
        return game<Dialog>(0x6568d40)(question,reply,1,"LOC_HC_MenuGamesettings_sYes",
                                        "LOC_HC_MenuGamesettings_sNo",nullptr);
    }
    static bool yes() { return game<int64_t(*)()>(0x6569a70)()==1; }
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
    bool operator==(const Identity&) const = default;
};

template<class Native>
Identity resolve(void* pair, int index) {
    if (!pair || index <= 0 || index > 65535) return {};
    auto* page = Native::menu();
    auto* person = Native::actor();
    if (!page || !person || page != fieldAt<void*>(pair,0) || !fieldAt<Byte>(page,0xac) ||
        !Native::ordinary(page,index)) return {};
    // The list is one-based. A failed walk must not return its last valid element.
    auto* node = static_cast<Byte*>(page) + 0x70;
    for (int i=1; i<index && node; ++i) node = fieldAt<Byte*>(node,8);
    auto* spell = node ? fieldAt<void*>(node,0) : nullptr;
    if (!spell || fieldAt<Byte>(spell,8)!=0x10 || fieldAt<int>(spell,0x90)!=0) return {};
    const auto id = fieldAt<uint32_t>(spell,0x10);
    if (!id || id==UINT32_MAX || id==0x136 || id==0xa97df || id==0x47ae9) return {};
    return {page, person, spell, id};
}

// A stage has one writer. Each asynchronous hop must claim its expected stage.
// A menu exit invalidates the epoch even if the click is still queued.
enum class Stage { idle, preparing, queued, reading, asking, recheck, checking, confirmed, applying };
template<class Native> struct Request {
    static inline std::atomic<Stage> stage{Stage::idle};
    static inline std::atomic<unsigned> epoch{};
    static inline unsigned opened{};
    static inline int serial{}, index{};
    static inline std::string question;
    static inline Identity original{};
    static inline MsprWeak model{};
    static inline Costs uiCost{"Magic delete request"}, coreCost{"Magic delete TES"};

    static bool enter(Stage expected, Stage next) { return stage.compare_exchange_strong(expected,next); }
    static void finish() { stage.store(Stage::idle); }
    static bool active() { return epoch.load()==opened; }
    static void cancel() { ++epoch; }

    static void start(int number, const char* text) {
        if (!sdk->ue->isGameThread() || number<=0 || number>65535 || !text || !*text ||
            !enter(Stage::idle, Stage::preparing)) return;
        Measure timer{uiCost};
        auto* vm = currentMagicViewModel();
        const char* lang{};
        if (!vm || number!=currentSpellIndex() || sdk->ue->weakMake(vm,&model)!=MSPR_OK ||
            sdk->ue->gameLanguage(&lang)!=MSPR_OK || !lang) return finish();
        auto* pair = fieldAt<void*>(vm,0x70);
        if (!pair) return finish();
        const bool ru = std::strcmp(lang,"ru")==0;
        try {
            question = std::string(ru ? "Удалить заклинание «" : "Delete the spell “") + text + (ru ? "»?" : "”?");
        } catch (...) { return finish(); }
        opened = epoch.load();
        index = number;
        serial = serial==INT_MAX ? 1 : serial+1;
        stage.store(Stage::queued);
        if (!Native::post(pair,show,serial)) finish();
    }

    static void show(void* pair, int token) {
        if (stage.load()!=Stage::queued || token!=serial || !enter(Stage::queued,Stage::reading)) return;
        Measure timer{coreCost};
        if (!active() || Native::occupied()) return finish();
        original = resolve<Native>(pair,index);
        if (!original.form || !active()) return finish();
        stage.store(Stage::asking);
        if (!Native::ask(question.c_str(),answer)) finish();
    }

    static void answer() {
        if (!enter(Stage::asking,Stage::recheck)) return;
        if (!Native::yes() || !active() ||
            sdk->ue->runOnGameThread(check,nullptr)!=MSPR_OK) finish();
    }

    static void check(void*) {
        if (!enter(Stage::recheck,Stage::checking)) return;
        Measure timer{uiCost};
        auto* vm = currentMagicViewModel();
        if (!active() || !vm || vm!=sdk->ue->weakGet(&model) || currentSpellIndex()!=index) return finish();
        auto* pair = fieldAt<void*>(vm,0x70);
        if (!pair) return finish();
        stage.store(Stage::confirmed);
        if (!Native::post(pair,apply,serial)) finish();
    }

    static void apply(void* pair, int token) {
        if (stage.load()!=Stage::confirmed || token!=serial || !enter(Stage::confirmed,Stage::applying)) return;
        Measure timer{coreCost};
        if (active() && !Native::occupied() && resolve<Native>(pair,index)==original && active()) {
            const bool removed = Native::remove(original.person,original.spell);
            if (removed) Native::refresh();
            sdk->logf(owner,"Magic delete %08X index=%d removed=%d",original.form,index,int(removed));
        }
        finish();
    }
};
using Delete = Request<Engine>;
} // namespace magic_delete

bool initDelete() {
    if (!sdk->gameBase || sdk->gameTimeDateStamp!=GAME_BUILD || sdk->gameSizeOfImage!=0x9e1e000 ||
        !sdk->ue->runOnGameThread || GetModuleHandleW(L"DeleteSpells.dll")) return false;
    for (const auto& place:magic_delete::sites) {
        if (std::memcmp(magic_delete::game<const void*>(place.rva),place.bytes.data(),place.bytes.size())!=0)
            return false;
    }
    return true;
}

void cancelSpell() { magic_delete::Delete::cancel(); }
void requestSpell(int index, const char* localizedName) {
    magic_delete::Delete::start(index,localizedName);
}
