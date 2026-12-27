// KrinikOblivionHeroLeveling. OBSE64, Steam 1.512.105.0 only. [NOT-TESTED]
//
// Skills of the hero that never stop being useful. Alchemy is the first one, the rules are Nikolai's, 24 and 25 December 2026:
// - A potion is worth its value at 100 times log2(1 + Alchemy / 100), in strength and in duration, at every skill.
// - The first bottle always comes. From Alchemy 25 on bottle n comes with the chance Alchemy / n, the first failure ends the chain.
// - Every bottle brings 5, 10, 20 or 40 points for one, two, three or four herbs.
// - Rings, signs and enchanted things count in every number of a brew, point for point.
// - A level above 99 asks for the points of that level. Rings make no level dearer.
//
// How it is done. Seventeen calls of the game get another target and 26 bytes in front of the bottles are written anew, so the menu hands us
// its herbs. Nothing runs outside of weapon calculations, the alchemy menu, the pages that list the effects of a herb and the price of a level: no tick, no hook of
// a shared function, no setting is written, the save knows nothing of it. When one of the places is not the known code, nothing is changed at all.
// Where the numbers and addresses come from: researches/201_skills_beyond_100.md and plans/185_epic176_alchemy.md of the pack.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <iterator>

#define NAME "KrinikOblivionHeroLeveling"
#define VERSION "0.2.0"

namespace {
using U = std::uint32_t;
using Byte = unsigned char;
constexpr U retail = 0x12000690, obse022 = 0x12000660;
struct VersionData {
    U format, version;
    char name[256], author[256];
    U addresses, structures, games[16], minimum, nonBreaking, breaking;
    Byte reserved[512];
};
static_assert(sizeof(VersionData) == 0x45c);
struct Runtime { U extender, game, editor, isEditor; };

Byte* game{};
HANDLE logFile{};
template <class T> T& at(U rva) { return *reinterpret_cast<T*>(game + rva); }
template <class T> T& in(Byte* object, U offset) { return *reinterpret_cast<T*>(object + offset); }
template <class F> F function(U rva) { return reinterpret_cast<F>(game + rva); }
template <class F> F slot(Byte* object, U offset) { return *reinterpret_cast<F*>(*reinterpret_cast<Byte**>(object) + offset); }

void line(const char* format, ...) {
    if (!logFile) return;
    char text[400];
    SYSTEMTIME now{};
    GetLocalTime(&now);
    int size = snprintf(text, sizeof text, "%02d:%02d:%02d ", now.wHour, now.wMinute, now.wSecond);
    va_list arguments;
    va_start(arguments, format);
    size += std::max(vsnprintf(text + size, sizeof text - size - 2, format, arguments), 0);
    va_end(arguments);
    size = std::min<int>(size, sizeof text - 3);
    text[size++] = '\r';
    text[size++] = '\n';
    DWORD written{};
    WriteFile(logFile, text, static_cast<DWORD>(size), &written, nullptr);
}

// ---- the rules ---------------------------------------------------------------------------------------------------
constexpr int perk = 25, whole = 100, last = 99;   // last: the highest own skill SimpleUncappedSkills.esp leaves in the record of the hero
constexpr float points[]{0, 5, 10, 20, 40};        // for a bottle, by the number of herbs

// The law of the pack, the same as worth() of KrinikOblivionStealth: 0 at 0, 1 at 100, no ceiling.
float law(float skill) { return std::log2(1.0f + std::max(0.0f, skill) / whole); }

// dice gives a number from 0 to 32767. The comparison and the whole per cent are those of the game.
template <class Dice> int chain(int skill, Dice dice) {
    int bottles = 1;
    while (skill >= perk && std::ceil(static_cast<double>(skill) / (bottles + 1)) / 100 >= dice() / 32767.0) ++bottles;
    return bottles;
}

// ---- the game ----------------------------------------------------------------------------------------------------
constexpr int alchemy = 0x13, luck = 7, alchemyOfRecord = 7;         // the number of the skill, its place among the 21 records
constexpr U hero = 0x941f708, records = 0x9480018;                   // the pointer to the player, the records of the skills
constexpr U luckMult = 0x8fb49d8, luckBase = 0x8fb49c8;              // fActorLuckSkillMult, iActorLuckSkillBase
constexpr U ownSkill = 0x65aef60, rankOf = 0x687ea20, recordOf = 0x662c1f0, roll = 0x681b570, countNeed = 0x65f21d0;
constexpr U bothRoutine = 0x68a2050, timeRoutine = 0x68a1f10, strengthRoutine = 0x68a22e0;
constexpr U living = 0x578, form = 0x310, base = 0x278, setBase = 0x290, addBeyond = 0x5b0, practise = 0x7b8;
constexpr U beyond = 0x594, useValue = 0x64, herbs = 0x170;

struct Brew { float skill; int bottles = 1; } brew;                  // one menu, one thread

int own(Byte* actor, int skill) { return function<int (*)(Byte*, int)>(ownSkill)(actor, skill); }
// With rings, signs and enchanted things. An illness may take it below the trained skill.
int livingSkill(Byte* actor, int skill) { return std::max(slot<int (*)(Byte*, int)>(actor, living)(actor, skill), 0); }
// Without them: what stands in the record and what the uncapped part holds.
int trained(Byte* actor) { return own(actor, alchemy) + static_cast<int>(in<float>(actor, beyond + 4 * alchemy)); }

// Stands in for the skill of the menu, which stops at 100. Luck counts as the game counts it. The price in gold follows from the answer.
float skillOfMenu(Byte* actor, int) {
    const auto record = slot<Byte* (*)(Byte*)>(actor, form)(actor);
    const int lucky = slot<int (*)(Byte*, int)>(record, base)(record, luck);
    brew.skill = std::max(0.0f, livingSkill(actor, alchemy) + (lucky * at<float>(luckMult) + at<int>(luckBase)));
    return brew.skill;
}

// The routines of the game with the skill at 100, their results times the law. x is skill and mortar together.
using Both = void (*)(float*, float*, float, float, int, bool, float, float, float, bool);
using Alone = void (*)(float*, float, float, int, bool, float, float, float, bool);
void bothByLaw(float* strength, float* seconds, float cost, float x, int a, bool b, float c, float d, float e, bool f) {
    function<Both>(bothRoutine)(strength, seconds, cost, x - brew.skill + whole, a, b, c, d, e, f);
    *strength *= law(brew.skill);
    *seconds *= law(brew.skill);
}
template <U routine> void oneByLaw(float* result, float cost, float x, int a, bool b, float c, float d, float e, bool f) {
    function<Alone>(routine)(result, cost, x - brew.skill + whole, a, b, c, d, e, f);
    *result *= law(brew.skill);
}

// What the script of the uncapped skills does twice a second, and the need of the next level behind it. A brew that finds the own skill at 100
// gets no point from the game. And the script itself leaves the need one level behind: the game counts it when the own skill goes back to 99,
// before the rest has come to the part beyond.
void settle(Byte* actor) {
    if (const int over = own(actor, alchemy) - last; over > 0) {
        const auto record = slot<Byte* (*)(Byte*)>(actor, form)(actor);
        slot<void (*)(Byte*, int, int)>(record, setBase)(record, alchemy, last);
        slot<void (*)(Byte*, int, int, void*)>(actor, addBeyond)(actor, alchemy, over, nullptr);
    }
    function<void (*)(Byte*, int)>(countNeed)(actor, alchemy);
}

// «Create» has been pressed. The game gives the experience first and asks for the bottles behind it, so the dice are thrown here, once.
void brewed(Byte* menu) {
    const auto actor = at<Byte*>(hero);
    settle(actor);
    int used = 0;
    for (U i = 0; i < 4; ++i) used += in<Byte*>(menu, herbs + 8 * i) != nullptr;
    const int skill = livingSkill(actor, alchemy);
    brew.bottles = chain(skill, [] { return function<int (*)(int)>(roll)(0); });
    // The game multiplies the points of the record by the last argument.
    const auto record = function<Byte* (*)(Byte*, int)>(recordOf)(at<Byte*>(records), alchemyOfRecord);
    const float unit = record ? in<float>(record, useValue) : 0;
    const float scale = unit > 0 ? points[used] * brew.bottles / unit : 0;
    slot<void (*)(Byte*, int, int, float)>(actor, practise)(actor, alchemy, 0, scale);
    settle(actor);
    line("brew: Alchemy %d, trained %d, herbs %d, bottles %d, points %.0f", skill, trained(actor), used, brew.bottles, points[used] * brew.bottles);
}
int bottlesOfBrew(int) { return brew.bottles; }

// The need of a level asks for the skill of its number, the 20 other skills get the answer of the game.
int pricedSkill(Byte* actor, int skill) { return skill == alchemy ? trained(actor) : own(actor, skill); }
// The rank Master lets one herb brew alone.
int livingRank(Byte* actor, int skill) { return function<int (*)(int)>(rankOf)(livingSkill(actor, skill)); }

// ---- the places --------------------------------------------------------------------------------------------------
struct Call { U at, stock; void* target; };
// Interview 072. The game still applies the weapon base, slope, attribute and attack factors.
constexpr U luckRoutine = 0x68a2bd0;
float weaponSkill(int skill, int fortune) {
    return whole * law(function<float (*)(int, int)>(luckRoutine)(skill, fortune));
}

// 1846 may load before or after this plugin. Only its four-byte selection differs.
U weaponConflict(const Byte* image) {
    constexpr Byte original[]{
        0x48, 0x83, 0xec, 0x18, 0x66, 0x0f, 0x6e, 0x05, 0xec, 0x1d, 0x71, 0x02,
        0x48, 0x8d, 0x04, 0x24, 0x0f, 0x5b, 0xc0, 0xc7, 0x04, 0x24, 0x00, 0x00,
        0xc8, 0x42, 0x66, 0x0f, 0x6e, 0xc9, 0x48, 0x8d, 0x4c, 0x24, 0x20, 0x0f,
        0x5b, 0xc9, 0x66, 0x0f, 0x6e, 0xd2, 0x0f, 0x5b, 0xd2, 0xf3, 0x0f, 0x59,
        0x15, 0xd3, 0x1d, 0x71, 0x02, 0xf3, 0x0f, 0x58, 0xd0, 0x0f, 0x57, 0xc0,
        0xf3, 0x0f, 0x58, 0xd1, 0x0f, 0x2f, 0x15, 0x0d, 0xd2, 0xe6, 0x01, 0xf3,
        0x0f, 0x11, 0x54, 0x24, 0x20, 0x48, 0x0f, 0x46, 0xc1, 0xf3, 0x0f, 0x10,
        0x08, 0x0f, 0x2f, 0xc1, 0x77, 0x03, 0x0f, 0x28, 0xc1, 0x48, 0x83, 0xc4,
        0x18, 0xc3
    };
    constexpr Byte uncapped[]{0x48, 0x89, 0xc8, 0x90};
    constexpr U limit = 0x68a2c1d - luckRoutine;
    const auto code = image + luckRoutine;
    if (std::memcmp(code, original, limit)) return luckRoutine;
    if (std::memcmp(code + limit, original + limit, 4) && std::memcmp(code + limit, uncapped, 4)) return luckRoutine + limit;
    if (std::memcmp(code + limit + 4, original + limit + 4, sizeof original - limit - 4)) return luckRoutine + limit + 4;
    return 0;
}

const Call calls[]{
    {0x6823489, luckRoutine, reinterpret_cast<void*>(&weaponSkill)},
    {0x6823632, luckRoutine, reinterpret_cast<void*>(&weaponSkill)},
    {0x67a453a, 0x65b17e0, reinterpret_cast<void*>(&skillOfMenu)},
    {0x67a468d, bothRoutine, reinterpret_cast<void*>(&bothByLaw)},
    {0x67a46c7, timeRoutine, reinterpret_cast<void*>(&oneByLaw<timeRoutine>)},
    {0x67a46fb, strengthRoutine, reinterpret_cast<void*>(&oneByLaw<strengthRoutine>)},
    {0x67a0aa4, 0x68a1ea0, reinterpret_cast<void*>(&bottlesOfBrew)},
    // The need of a level: after a raise, and for all 21 at once
    {0x65f222e, ownSkill, reinterpret_cast<void*>(&pricedSkill)},
    {0x65f2358, ownSkill, reinterpret_cast<void*>(&pricedSkill)},
    // How many effects of a herb the hero knows: the menu of alchemy three times, then four pages that describe a herb
    {0x67a397e, ownSkill, reinterpret_cast<void*>(&livingSkill)},
    {0x67a3aed, ownSkill, reinterpret_cast<void*>(&livingSkill)},
    {0x67a1ef6, ownSkill, reinterpret_cast<void*>(&livingSkill)},
    {0x675b419, ownSkill, reinterpret_cast<void*>(&livingSkill)},
    {0x676dfa9, ownSkill, reinterpret_cast<void*>(&livingSkill)},
    {0x677b60f, ownSkill, reinterpret_cast<void*>(&livingSkill)},
    {0x67bad3e, ownSkill, reinterpret_cast<void*>(&livingSkill)},
    {0x67a3b0c, 0x65b3590, reinterpret_cast<void*>(&livingRank)},
};
// The experience of a brew: hero into rcx, its table, scale 0, use 0, skill 13h, call [table + 7B8h]. New: mov rcx, r15; call; nops. r15 is the menu.
constexpr U practice = 0x67a0a6a;
constexpr Byte practiceStock[]{0x48, 0x8b, 0x0d, 0x97, 0xec, 0xc7, 0x02, 0x48, 0x8b, 0x01, 0x0f, 0x57, 0xdb,
                               0x45, 0x33, 0xc0, 0x41, 0x8d, 0x50, 0x13, 0xff, 0x90, 0xb8, 0x07, 0x00, 0x00};
constexpr std::size_t jumpSize = 16, callSize = 5;
static_assert((std::size(calls) + 1) * jumpSize <= 4096);

void callTo(Byte* out, U from, U to) {
    const U distance = to - (from + callSize);
    out[0] = 0xe8;
    std::memcpy(out + 1, &distance, sizeof distance);
}
bool put(Byte* place, const Byte* bytes, std::size_t size) {
    DWORD before{}, ignored{};
    if (!VirtualProtect(place, size, PAGE_EXECUTE_READWRITE, &before)) return false;
    std::memcpy(place, bytes, size);
    FlushInstructionCache(GetCurrentProcess(), place, size);
    VirtualProtect(place, size, before, &ignored);
    return true;
}

// 0 when connected, otherwise the first address that is not the known game, or the step that failed. Then nothing has changed.
U install(Byte* image, std::size_t size) {
    if (const U conflict = weaponConflict(image)) return conflict;
    Byte code[sizeof practiceStock];
    for (const auto& call : calls) {
        callTo(code, call.at, call.stock);
        if (std::memcmp(image + call.at, code, callSize)) return call.at;
    }
    if (std::memcmp(image + practice, practiceStock, sizeof practiceStock)) return practice;
    // A page for the jumps, near enough for a call of the game.
    Byte* board = nullptr;
    for (std::size_t step = 1; step < 4096 && !board; ++step)
        board = static_cast<Byte*>(VirtualAlloc(image + ((size + 0xffff) & ~std::size_t{0xffff}) + step * 0x10000, 4096,
                                                MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
    if (!board) return 1;
    std::memset(board, 0xcc, 4096);
    const auto jump = [&](std::size_t i, void* target) {
        constexpr Byte head[]{0xff, 0x25, 0, 0, 0, 0};                      // jmp [rip]
        std::memcpy(board + i * jumpSize, head, sizeof head);
        std::memcpy(board + i * jumpSize + sizeof head, &target, sizeof target);
        return static_cast<U>(board + i * jumpSize - image);
    };
    U jumps[std::size(calls)];
    for (std::size_t i = 0; i < std::size(calls); ++i) jumps[i] = jump(i, calls[i].target);
    const U toBrewed = jump(std::size(calls), reinterpret_cast<void*>(&brewed));
    DWORD ignored{};
    if (!VirtualProtect(board, 4096, PAGE_EXECUTE_READ, &ignored)) { VirtualFree(board, 0, MEM_RELEASE); return 2; }
    FlushInstructionCache(GetCurrentProcess(), board, 4096);
    game = image;
    std::memset(code, 0x90, sizeof code);
    constexpr Byte menuFirst[]{0x49, 0x8b, 0xcf};                           // mov rcx, r15
    std::memcpy(code, menuFirst, sizeof menuFirst);
    callTo(code + sizeof menuFirst, practice + sizeof menuFirst, toBrewed);
    U failed = put(image + practice, code, sizeof code) ? 0 : practice;
    std::size_t done = 0;
    for (; !failed && done < std::size(calls); ++done) {
        callTo(code, calls[done].at, jumps[done]);
        if (!put(image + calls[done].at, code, callSize)) { failed = calls[done].at; break; }
    }
    if (!failed) return 0;
    while (done--) {
        callTo(code, calls[done].at, calls[done].stock);
        put(image + calls[done].at, code, callSize);
    }
    put(image + practice, practiceStock, sizeof practiceStock);
    VirtualFree(board, 0, MEM_RELEASE);
    return failed;
}

void openLog() {
    HMODULE self{};
    wchar_t path[1024];
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            reinterpret_cast<const wchar_t*>(&openLog), &self)) return;
    const DWORD size = GetModuleFileNameW(self, path, static_cast<DWORD>(std::size(path)));
    if (size < 4 || size >= std::size(path)) return;
    std::memcpy(path + size - 3, L"log", 3 * sizeof(wchar_t));
    const auto file = CreateFileW(path, GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file != INVALID_HANDLE_VALUE) logFile = file;
}
}

#ifdef KOMP_FIXTURE
// The fixture accepts a private copy of the game image only. Its logarithm keeps to SSE2, the emulator of the stand knows no more.
extern "C" __declspec(dllexport) U testCopy(Byte* image, std::size_t size) { _set_FMA3_enable(0); return install(image, size); }
extern "C" __declspec(dllexport) float testLaw(float skill) { return law(skill); }
#endif

extern "C" __declspec(dllexport) const VersionData OBSEPlugin_Version{
    1, 1, NAME, "Krinik", 1, 0, {retail, obse022}, 0, 0, 0, {}
};
extern "C" __declspec(dllexport) bool OBSEPlugin_Load(const Runtime* runtime) {
    if (!runtime || runtime->isEditor || (runtime->game != retail && runtime->game != obse022)) return false;
    const auto image = reinterpret_cast<Byte*>(GetModuleHandleW(nullptr));
    if (!image) return false;
    const auto nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(image + reinterpret_cast<const IMAGE_DOS_HEADER*>(image)->e_lfanew);
    if (nt->FileHeader.TimeDateStamp != 0xf19077a4 || nt->OptionalHeader.SizeOfImage != 0x9e1e000) return false;
    openLog();
    const U failed = install(image, nt->OptionalHeader.SizeOfImage);
    line(failed ? NAME " " VERSION " off, unknown code at exe+%X" : NAME " " VERSION " on", failed);
    return !failed;
}
