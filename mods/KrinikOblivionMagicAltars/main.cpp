// KrinikOblivionMagicAltars. OBSE64, Steam 1.512.105.0 only. [TESTED: 2026-12-24 · runs t1 to t3 · KUMM testcases/reports/2026-12-23_komp045_t2.md]
//
// The Intelligence of the hero decides what the two altars can do and what they cost.
// - Spells: strength, area and duration of an effect go as far as the settings of the game say for a hero of 50. Up to 100
//   the limits follow the Intelligence in a straight line, 60 at 30, 100 at 50, 200 at 100. Above 100 they grow slower and
//   slower and never stop.
// - The fee of both altars falls from 50 to 100 and stays at 10 gold from there on. Below 50 it is the fee of the game, but
//   never less than 10.
// The limit of an enchantment belongs to KrinikOblivionSmartSoulGems, which owns the two places that read it. The shop that
// sells finished spells reads the same setting as the altar of spells, its prices stay as they are.
//
// How it is done. The page of an effect loads each of the three limits once, and every fee of both altars is worked out by
// one instruction, cost times setting. These 16 instructions become calls. A small body saves every register the called
// function may change and gives the answer in the register the game expects, so page, check and purchase see one number.
// Nothing runs outside the two menus: no tick, no hook of a function, no setting of the game is written, the save knows
// nothing of it. When one of the places is not the known code, nothing is changed at all.
//
// - Staves, 0.2.0, [TESTED: 2026-12-24 · run t3 · KUMM testcases/reports/2026-12-24_komp045_t3.md]. The game knows how to enchant one: the page of an effect offers every range for a thing of its
//   kind, the words follow, a cast works as with the staves of the game. One line spoils it. The altar notes every weapon as «struck with»,
//   and the game takes such an enchantment off a staff at the next load. The altar and the sigil stone now note what the thing itself says.
//   The range starts at the target, as on every staff of the game, and the button for it is shown. A staff takes what can be cast at
//   somebody, from the list for spells too: 12 effects of the game's own staves are not in the list for weapons.
// - Constant effects, 0.3.0, [TESTED: 2026-12-23 · run t2, E11]. Armour and jewellery have a price of their own: points times the price of a point, a
//   number of the effect. Seen on 23 December 2026, Fortify Attribute on a ring asked for 6100 gold at 100. The page of the effect and the
//   sum of the altar now go through the same rule as every other work.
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

#define NAME "KrinikOblivionMagicAltars"
#define VERSION "0.3.0"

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
constexpr double from = 50, whole = 100;  // Intelligence: where the numbers of the game stand, where the agreed ones stand
constexpr double leastFee = 10;

// How much of the Intelligence counts for the limits of a spell. 50 gives the limits of the game, 100 twice as much, less than
// 50 less than the game. At 0 it counts as 1, a slider needs an end.
double counted(int intelligence) {
    const double i = std::max<double>(intelligence, 1);
    return i <= whole ? i : whole + from * std::log(1 + (i - whole) / from);
}
float limitAt(float setting, int intelligence) {
    return static_cast<float>(std::floor(setting * counted(intelligence) / from + 0.5));
}
// `stock` is the fee of the game, cut to whole gold as the game does it. The part above 10 shrinks with the square.
float feeAt(float stock, int intelligence) {
    const double full = std::max(0.0, std::floor(static_cast<double>(stock)) - leastFee);
    const double lack = std::clamp((whole - intelligence) / (whole - from), 0.0, 1.0);
    return static_cast<float>(leastFee + std::floor(full * lack * lack + 0.5));
}

// ---- the game ----------------------------------------------------------------------------------------------------
constexpr U hero = 0x941f708;                                       // the pointer to the player
constexpr U currentValue = 0x578, intelligenceNumber = 1;           // virtual int Actor::GetActorValue(int), with potions and rings
constexpr U strengthLimit = 0x9485380, areaLimit = 0x9485410, durationLimit = 0x94853c8;  // fMaxCreatedMag, Area, Dur
constexpr U spellFee = 0x8fb5b08, enchantmentFee = 0x8fb5b18;       // fSpellmakingGoldMult, fEnchantmentGoldMult

// -1 without a hero. The menus of the altars are never open then, the game keeps its own numbers.
int intelligence() {
    const auto player = at<Byte*>(hero);
    if (!player) return -1;
    return std::max((*reinterpret_cast<int (***)(void*, int)>(player))[currentValue / 8](player, intelligenceNumber), 0);
}
float limitOf(U setting) {
    const float stock = at<float>(setting);
    const int mind = intelligence();
    if (mind < 0) return stock;
    static int known = -1;
    if (known != mind) {
        known = mind;
        line("intelligence %d: strength %.0f, area %.0f, duration %.0f s, a fee of 1000 becomes %.0f", mind,
             limitAt(at<float>(strengthLimit), mind), limitAt(at<float>(areaLimit), mind), limitAt(at<float>(durationLimit), mind), feeAt(1000, mind));
    }
    return limitAt(stock, mind);
}
// An altar without an effect asks for nothing.
float feeOf(float cost, U setting) {
    const float stock = cost * at<float>(setting);
    const int mind = intelligence();
    return mind < 0 || !(cost > 0) ? stock : feeAt(stock, mind);
}

// Constant effects of armour and jewellery. The effect names the gold for one point at +10C. The page of an effect shows this one,
float feeOfPoints(Byte* effect, int points);
// the altar has added up all of them at +70 of its menu, the sum the purchase takes away.
void feeOfSum(Byte* menu);

// ---- staves ------------------------------------------------------------------------------------------------------
constexpr Byte weapon = 0x21, staffType = 4;                        // the kind of a form at +8, the type of a weapon at +118
constexpr int ofStaff = 1, ofWeapon = 2, ofClothing = 3, target = 2;
constexpr U touches = 0x20, targets = 0x40, forSpells = 0x800, forThings = 0x1000;  // flags of a magic effect at +B0
template <class T> T& in(Byte* object, U offset) { return *reinterpret_cast<T*>(object + offset); }

int kindOf(const Byte* form) {
    if (form[8] != weapon) return ofClothing;
    return form[0x118] == staffType ? ofStaff : ofWeapon;
}
// The game's own function, it refuses a range the effect does not know.
bool setRange(Byte* effect, int range) { return reinterpret_cast<bool (*)(Byte*, int)>(game + 0x68810a0)(effect, range); }

float feeOfPoints(Byte* effect, int points) {
    const float stock = static_cast<float>(points) * in<float>(effect, 0x10c);
    const int mind = intelligence();
    return mind < 0 || !(stock > 0) ? stock : feeAt(stock, mind);
}
void feeOfSum(Byte* menu) {
    int& sum = in<int>(menu, 0x70);
    const int mind = intelligence();
    if (mind >= 0 && sum > 0) sum = static_cast<int>(feeAt(static_cast<float>(sum), mind));
}

// The altar: a thing has been chosen. item: its row in the hero's pockets, the form at +10.
void noteKind(Byte* enchantment, Byte* item) { in<int>(enchantment, 0x90) = kindOf(in<Byte*>(item, 0x10)); }
// The sigil stone: the enchantment is ready, thing is the new form. The effects of the stone for weapons work by touch.
void noteKindOfStone(Byte* enchantment, Byte* thing) {
    const int kind = in<int>(enchantment, 0x90) = kindOf(thing);
    if (kind != ofStaff) return;
    struct Node { Byte* effect; Node* next; };
    for (auto node = &in<Node>(enchantment, 0x50); node; node = node->next)
        if (node->effect) setRange(node->effect, target);
}

// The page of an effect. It belongs to the altar of enchanting when the menu at +F0 is there, the chosen thing is that menu's +60.
bool forStaff(Byte* page) {
    const auto altar = in<Byte*>(page, 0xf0);
    const auto item = altar ? in<Byte*>(altar, 0x60) : nullptr;
    return item && kindOf(in<Byte*>(item, 0x10)) == ofStaff;
}
// Stands in for the lines that note the range the page opened with.
void openRange(Byte* page, bool fresh) {
    const auto effect = in<Byte*>(page, 0x110);
    if (fresh && forStaff(page)) setRange(effect, target);
    in<int>(page, 0x104) = in<int>(effect, 0x18);
}
// The button of the range is hidden when the effect knows no more ranges than this. The altar of spells: one, as in the game.
int rangesToHide(Byte* page) { return in<Byte*>(page, 0xe8) || forStaff(page) ? 1 : 3; }

// Which effects the altar offers for the chosen thing.
bool fits(Byte* item, Byte* effect, bool asked) {
    if (item && effect && kindOf(in<Byte*>(item, 0x10)) == ofStaff) {
        const U flags = in<U>(effect, 0xb0), name = in<U>(effect, 0x110);
        const bool lock = name == 0x4b434f4c || name == 0x4e45504f;  // LOCK, OPEN: left out for weapons by the game
        return flags & (forSpells | forThings) && flags & (touches | targets) && !lock;
    }
    return reinterpret_cast<bool (*)(Byte*, Byte*, bool)>(game + 0x69372d0)(item, effect, asked);
}

// ---- the places --------------------------------------------------------------------------------------------------
// answer: the number of the xmm register. A fee multiplies it by the setting, a limit loads the setting into it.
struct Place { U at; Byte answer; U setting; };
constexpr Byte limitRegister = 14;
constexpr Place places[]{
    // The page of an effect, for both altars: its sliders
    {0x67bfe01, limitRegister, areaLimit}, {0x67c00c1, limitRegister, strengthLimit}, {0x67c03f3, limitRegister, durationLimit},
    // The page of an effect: the sum of the effect. Spells
    {0x67c15d8, 1, spellFee}, {0x67c1669, 6, spellFee},
    // Enchantments
    {0x67c18a2, 0, enchantmentFee}, {0x67c1967, 6, enchantmentFee}, {0x67c1a3b, 0, enchantmentFee},
    // The altar of spells: the purchase, the sum and whether it can be paid
    {0x67bcbd8, 0, spellFee}, {0x67be59a, 0, spellFee}, {0x67be5e7, 0, spellFee},
    // The altar of enchanting: the sum in three states of the menu. 67A8818 fills +70 of the menu, the sum 67A6CEE takes away
    {0x67a6630, 0, enchantmentFee}, {0x67a66ce, 0, enchantmentFee}, {0x67a8818, 0, enchantmentFee},
    {0x67a9682, 0, enchantmentFee}, {0x67a9701, 0, enchantmentFee},
};
constexpr std::size_t longest = 9, room = 160;  // bytes of an instruction, bytes of a body

// Whole blocks for the staves. The registers a function may change carry nothing across them, so a plain call is enough. The call stands
// at `call` of the new code, what is left of the block becomes nops. leave: the block is a jump of the game to that place, then `code` and
// the call go into the body and the body jumps on.
struct Block { U at; Byte size, call, length; Byte stock[25], code[15]; void* function; U leave = 0; };
const Block blocks[]{
    // mov rcx, [rbx+50h]; mov rdx, rdi; call. The altar notes the kind of the enchantment
    {0x67a6301, 25, 7, 7, {0x48, 0x8b, 0x47, 0x10, 0x80, 0x78, 0x08, 0x21, 0x48, 0x8b, 0x43, 0x50, 0x40, 0x0f, 0x95, 0xc6, 0x83, 0xc6, 0x02,
                           0x89, 0xb0, 0x90, 0x00, 0x00, 0x00}, {0x48, 0x8b, 0x4b, 0x50, 0x48, 0x8b, 0xd7}, reinterpret_cast<void*>(&noteKind)},
    // mov rcx, r15; mov rdx, rsi; call. The sigil stone does the same
    {0x678ce50, 14, 6, 6, {0x41, 0x0f, 0xb6, 0xc4, 0x83, 0xc0, 0x02, 0x41, 0x89, 0x87, 0x90, 0x00, 0x00, 0x00},
     {0x49, 0x8b, 0xcf, 0x48, 0x8b, 0xd6}, reinterpret_cast<void*>(&noteKindOfStone)},
    // mov rcx, r15; movzx edx, byte ptr [rsp+30h]; call. The page opens
    {0x67bfb55, 13, 8, 8, {0x48, 0x8b, 0x06, 0x8b, 0x48, 0x18, 0x41, 0x89, 0x8f, 0x04, 0x01, 0x00, 0x00},
     {0x49, 0x8b, 0xcf, 0x0f, 0xb6, 0x54, 0x24, 0x30}, reinterpret_cast<void*>(&openRange)},
    // mov rcx, r15; call; cmp r13d, eax; jle to the branch that hides the button
    {0x67bfb69, 16, 3, 11, {0x49, 0x83, 0xbf, 0xe8, 0x00, 0x00, 0x00, 0x00, 0x74, 0x49, 0x41, 0x83, 0xfd, 0x01, 0x7e, 0x43},
     {0x49, 0x8b, 0xcf, 0, 0, 0, 0, 0, 0x44, 0x3b, 0xe8}, reinterpret_cast<void*>(&rangesToHide)},
    // the call of the test for an effect, its three arguments stay
    {0x67a952f, 5, 0, 0, {0xe8, 0x9c, 0xdd, 0x18, 0x00}, {}, reinterpret_cast<void*>(&fits)},
    // mov rcx, [rax+28h]; mov edx, r15d; call; movaps xmm6, xmm0. The page of an effect: points times the gold for a point
    {0x67c170b, 20, 7, 15, {0x48, 0x8b, 0x48, 0x28, 0x66, 0x41, 0x0f, 0x6e, 0xf7, 0x0f, 0x5b, 0xf6, 0xf3, 0x0f, 0x59, 0xb1, 0x0c, 0x01, 0x00, 0x00},
     {0x48, 0x8b, 0x48, 0x28, 0x41, 0x8b, 0xd7, 0, 0, 0, 0, 0, 0x0f, 0x28, 0xf0}, reinterpret_cast<void*>(&feeOfPoints)},
    // mov rcx, r13; call; jmp. The altar has added up the last constant effect
    {0x67a82c9, 5, 0, 3, {0xe9, 0x5b, 0x05, 0x00, 0x00}, {0x49, 0x8b, 0xcd}, reinterpret_cast<void*>(&feeOfSum), 0x67a8829},
};
constexpr std::size_t jumpSize = 24;
static_assert(std::size(places) * room + std::size(blocks) * jumpSize <= 4096);

void newBlock(const Block& block, U jump, Byte* out) {
    std::memset(out, 0x90, block.size);
    if (!block.leave) std::memcpy(out, block.code, block.length);
    const U distance = jump - (block.at + block.call + 5);
    out[block.call] = block.leave ? 0xe9 : 0xe8;
    std::memcpy(out + block.call + 1, &distance, sizeof distance);
    if (block.size == 16) { out[11] = 0x7e; out[12] = static_cast<Byte>(0x67bfbbc - (block.at + 13)); }  // jle
}

// The instruction the game has at a place. Returns its length.
std::size_t known(const Place& place, Byte* out) {
    const bool limit = place.answer == limitRegister;
    const Byte load[]{0xf3, 0x44, 0x0f, 0x10, 0x35}, multiply[]{0xf3, 0x0f, 0x59, static_cast<Byte>(0x05 | place.answer << 3)};
    const std::size_t head = limit ? sizeof load : sizeof multiply;
    std::memcpy(out, limit ? load : multiply, head);
    const U distance = place.setting - (place.at + static_cast<U>(head) + 4);
    std::memcpy(out + head, &distance, sizeof distance);
    return head + sizeof distance;
}

// The body of a call. It stands in for one instruction, so every other register and the flags come back untouched.
struct Code {
    Byte* next;
    template <std::size_t N> void add(const Byte (&bytes)[N]) { std::memcpy(next, bytes, N); next += N; }
    template <class T> void value(T x) { std::memcpy(next, &x, sizeof x); next += sizeof x; }
};
void body(Byte* out, const Place& place) {
    Code c{out};
    const bool limit = place.answer == limitRegister;
    c.add({0x9c, 0x50, 0x51, 0x52, 0x41, 0x50, 0x41, 0x51, 0x41, 0x52, 0x41, 0x53});  // pushfq; push rax, rcx, rdx, r8 to r11
    c.add({0x48, 0x81, 0xec}); c.value<U>(0x88);                                      // sub rsp, 88h: 16 bytes even again
    for (Byte i = 0; i < 6; ++i) c.add({0x0f, 0x11, static_cast<Byte>(0x44 | i << 3), 0x24, static_cast<Byte>(0x20 + 16 * i)});  // movups [rsp+..], xmm0 to 5
    if (limit) {
        c.add({0xb9}); c.value(place.setting);                                        // mov ecx, setting
    } else {
        c.add({0x0f, 0x28, static_cast<Byte>(0xc0 | place.answer)});                  // movaps xmm0, answer
        c.add({0xba}); c.value(place.setting);                                        // mov edx, setting
    }
    c.add({0x48, 0xb8});                                                              // mov rax, function; call rax
    c.value(limit ? reinterpret_cast<std::uint64_t>(&limitOf) : reinterpret_cast<std::uint64_t>(&feeOf));
    c.add({0xff, 0xd0});
    if (limit) c.add({0x45, 0x0f, 0x57, 0xf6, 0xf3, 0x44, 0x0f, 0x10, 0xf0});         // xorps xmm14, xmm14; movss xmm14, xmm0
    else if (place.answer < 6) c.add({0xf3, 0x0f, 0x11, 0x44, 0x24, static_cast<Byte>(0x20 + 16 * place.answer)});  // movss [saved answer], xmm0
    else c.add({0xf3, 0x0f, 0x10, static_cast<Byte>(0xc0 | place.answer << 3)});      // movss answer, xmm0
    for (Byte i = 0; i < 6; ++i) c.add({0x0f, 0x10, static_cast<Byte>(0x44 | i << 3), 0x24, static_cast<Byte>(0x20 + 16 * i)});
    c.add({0x48, 0x81, 0xc4}); c.value<U>(0x88);
    c.add({0x41, 0x5b, 0x41, 0x5a, 0x41, 0x59, 0x41, 0x58, 0x5a, 0x59, 0x58, 0x9d, 0xc3});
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
    Byte stock[std::size(places)][longest];
    std::size_t length[std::size(places)];
    for (std::size_t i = 0; i < std::size(places); ++i) {
        length[i] = known(places[i], stock[i]);
        if (std::memcmp(image + places[i].at, stock[i], length[i])) return places[i].at;
    }
    for (const auto& block : blocks) if (std::memcmp(image + block.at, block.stock, block.size)) return block.at;
    // A page for the bodies, near enough for a call of the game.
    Byte* board = nullptr;
    for (std::size_t step = 1; step < 4096 && !board; ++step)
        board = static_cast<Byte*>(VirtualAlloc(image + ((size + 0xffff) & ~std::size_t{0xffff}) + step * 0x10000, 4096,
                                                MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
    if (!board) return 1;
    std::memset(board, 0xcc, 4096);
    for (std::size_t i = 0; i < std::size(places); ++i) body(board + i * room, places[i]);
    Byte* const jumps = board + std::size(places) * room;
    for (std::size_t i = 0; i < std::size(blocks); ++i) {
        Code jump{jumps + i * jumpSize};
        if (!blocks[i].leave) {
            jump.add({0xff, 0x25, 0, 0, 0, 0});                             // jmp [rip]
            jump.value(blocks[i].function);
            continue;
        }
        for (std::size_t b = 0; b < blocks[i].length; ++b) jump.value(blocks[i].code[b]);
        jump.add({0x48, 0xb8});                                             // mov rax, function; call rax; jmp
        jump.value(blocks[i].function);
        jump.add({0xff, 0xd0, 0xe9});
        jump.value(static_cast<std::int32_t>(image + blocks[i].leave - (jump.next + 4)));
    }
    DWORD ignored{};
    if (!VirtualProtect(board, 4096, PAGE_EXECUTE_READ, &ignored)) { VirtualFree(board, 0, MEM_RELEASE); return 2; }
    FlushInstructionCache(GetCurrentProcess(), board, 4096);
    game = image;
    std::size_t built = 0;
    U failed{};
    for (; built < std::size(blocks); ++built) {
        Byte code[std::size(blocks[0].stock)];
        newBlock(blocks[built], static_cast<U>(jumps + built * jumpSize - image), code);
        if (!put(image + blocks[built].at, code, blocks[built].size)) { failed = blocks[built].at; break; }
    }
    const auto undo = [&] { while (built--) put(image + blocks[built].at, blocks[built].stock, blocks[built].size); };
    if (failed) { undo(); VirtualFree(board, 0, MEM_RELEASE); return failed; }
    for (std::size_t i = 0; i < std::size(places); ++i) {
        Byte code[longest]{0xe8, 0, 0, 0, 0, 0x0f, 0x1f, 0x00};             // call; nop of three bytes
        if (length[i] == longest) { code[7] = 0x40; code[8] = 0x00; }       // nop of four bytes
        const auto distance = static_cast<std::int32_t>(board + i * room - (image + places[i].at + 5));
        std::memcpy(code + 1, &distance, sizeof distance);
        if (put(image + places[i].at, code, length[i])) continue;
        failed = places[i].at;
        while (i--) put(image + places[i].at, stock[i], length[i]);
        undo();
        VirtualFree(board, 0, MEM_RELEASE);
        return failed;
    }
    return 0;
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
extern "C" __declspec(dllexport) float testLimit(float setting, int mind) { return limitAt(setting, mind); }
extern "C" __declspec(dllexport) float testFee(float stock, int mind) { return feeAt(stock, mind); }
#endif

extern "C" __declspec(dllexport) const VersionData OBSEPlugin_Version{
    1, 1, NAME, "Krinik", 2, 0, {retail, obse022}, 0, 0, 0, {}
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
