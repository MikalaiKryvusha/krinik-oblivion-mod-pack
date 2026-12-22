// KrinikOblivionSmartSoulGems. OBSE64, Steam 1.512.105.0 only. [NOT-TESTED in the game]
//
// A trapped soul first tops up partly filled soul gems of its catcher, the rest goes into empty ones. The altar, the
// enchanting page and the recharge window then see the charge that really lies in the gem.
//
// Where the charge lives. The game keeps one byte per filled gem, the size of its soul from 1 to 5, in the gem's own
// data list. That byte stays an ordinary size, because the enchanting page uses it as an index. The exact charge lies
// beside it in ExtraTimeLeft, the burning time of a torch, which the game copies, compares, saves and loads for any
// item. It is counted in the game's own numbers for the five sizes, 150, 300, 800, 1200 and 1600: two petty souls are
// one lesser soul, pouring neither makes nor loses charge. A gem without that field holds exactly the charge of its
// size, so every gem of an old save is valid, and without this plugin a topped-up gem is an ordinary filled gem of the
// size below its charge.
//
// How it is connected. The function that returns the charge of an item is replaced, its old body holds the jumps to
// this plugin. One call of the soul trap and four pairs of calls "size of the soul, then its charge" get new targets.
// No tick, no polling, no allocation outside a capture.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <iterator>

#define NAME "KrinikOblivionSmartSoulGems"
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

// The game's own objects, as far as they are needed here (CommonLibOB64 3e5ee4f).
struct Node { void* data; Node* next; };
struct Form { Byte head[0x10]; U id; };
struct Item { Node* lists; std::int32_t count; std::int32_t unused; Form* object; };
struct Inventory { Node* items; void* owner; };
static_assert(offsetof(Form, id) == 0x10 && offsetof(Item, object) == 0x10);
constexpr std::size_t baseSoul = 0xe0, baseCapacity = 0xe1;  // TESSoulGem: the soul it is made with, the largest it holds

Byte* game{};
template <class F> F at(U rva) { return reinterpret_cast<F>(game + rva); }

// Data lists.
int soulOf(void* list) { return at<int (*)(void*)>(0x6618290)(list); }
void setSoul(void* list, int size) { at<void (*)(void*, int)>(0x6621e80)(list, size); }
float timeOf(void* list) { return at<float (*)(void*)>(0x6618470)(list); }
void setTime(void* list, float value) { at<void (*)(void*, float)>(0x6622340)(list, value); }
void removeTime(void* list) { at<void (*)(void*)>(0x661d720)(list); }
int countOf(void* list) { return at<std::int16_t (*)(void*)>(0x6617270)(list); }
void setCount(void* list, int count) { at<void (*)(void*, std::uint16_t)>(0x66204c0)(list, static_cast<std::uint16_t>(count)); }
void copyList(void* to, void* from) { at<void (*)(void*, void*)>(0x66166e0)(to, from); }
void addFront(Node* head, void* list) { at<void (*)(Node*, void*)>(0x6579740)(head, list); }
void* allocate(std::size_t size) { return at<void* (*)(std::size_t)>(0x4702cb0)(size); }
// Forms and actors.
void* cast(void* object, U type) {
    if (!object) return nullptr;
    return at<void* (*)(void*, long, void*, void*, int)>(0x6bfc4d6)(object, 0, game + 0x8fe4ac8, game + type, 0);
}
constexpr U soulGemType = 0x8fe60f0, creatureType = 0x8fe5280, personType = 0x8fe4be8;
int settingOf(int size) { return at<int (*)(int)>(0x69303d0)(size); }

// What the five sizes of a soul give, 150 to 1600 in the game. Read each time, the pack may change these settings.
struct Scale {
    int of[6]{};
    Scale() { for (int size = 1; size < 6; ++size) of[size] = settingOf(size); }
    bool usable() const {
        for (int size = 1; size < 6; ++size) if (of[size] <= of[size - 1]) return false;
        return true;
    }
    int sizeFor(int charge) const {
        int size = 1;
        while (size < 5 && of[size + 1] <= charge) ++size;
        return size;
    }
};

// The five sizes, empty or sold with a soul in them, and Azura's Star. Quest gems and gems of other mods stay with the
// game's own rules.
constexpr U blackGem = 0x192, star = 0x193, firstFilled = 0x382d1, lastFilled = 0x382df;
constexpr U emptyGems[]{0x23d67, 0x23d69, 0x15b8b, 0x15b8c, 0x15b8e, blackGem, star};
struct Gem { int born{}, capacity{}; bool black{}; };  // capacity 0: not ours
Gem gemOf(const Item* item) {
    if (!item || item->count < 1 || !item->object) return {};
    const U id = item->object->id;
    if ((id < firstFilled || id > lastFilled) && std::find(std::begin(emptyGems), std::end(emptyGems), id) == std::end(emptyGems)) return {};
    const auto base = reinterpret_cast<const Byte*>(item->object);
    if (base[baseSoul] > 5 || base[baseCapacity] > 5) return {};
    return {base[baseSoul], base[baseCapacity], id == blackGem};
}

// The field counts only while it agrees with the size. Anything else wrote the soul after us: trust the size.
int chargeOf(const Scale& scale, void* list, int size) {
    if (size < 1 || size > 5) return 0;
    const auto time = timeOf(list);
    if (time > 0 && time <= scale.of[5]) {
        const auto charge = static_cast<int>(time + 0.5f);
        if (scale.sizeFor(charge) == size) return charge;
    }
    return scale.of[size];
}

// Replaces exe+0x66401D0 with the same answers for everything we did not write.
int charge(Item* item) {
    if (item->lists && item->lists->data) {
        const auto list = item->lists->data;
        if (const int size = soulOf(list)) return chargeOf(Scale{}, list, size);
    }
    const auto gem = static_cast<Byte*>(cast(item->object, soulGemType));
    return gem && gem[baseSoul] ? settingOf(gem[baseSoul]) : -1;
}
int chargeOrNone(Item* item) { return std::max(charge(item), 0); }

void write(const Scale& scale, void* list, int charge) {
    const int size = scale.sizeFor(charge);
    setSoul(list, size);
    if (charge != scale.of[size]) setTime(list, static_cast<float>(charge));
    else if (timeOf(list) > 0) removeTime(list);
}

void* attach(Item* item, void* source) {
    const auto list = allocate(0x20);
    at<void* (*)(void*)>(0x6614fc0)(list);
    if (source) {
        // One list can stand for several equal gems. Take one of them out.
        copyList(list, source);
        setCount(source, countOf(source) - 1);
        setCount(list, 1);
    }
    if (!item->lists) {
        item->lists = static_cast<Node*>(allocate(sizeof(Node)));
        *item->lists = {};
    }
    addFront(item->lists, list);
    return list;
}

struct Place {
    Item* item{};
    void* list{};     // null: a gem without a data list
    int charge{}, room{};
    bool black{};
    bool betterThan(const Place& other, int soul) const {
        if (!other.item) return true;
        if ((charge > 0) != (other.charge > 0)) return charge > 0;  // top up first
        if (black != other.black) return !black;                 // keep black gems for people
        if (!charge && (room >= soul) != (other.room >= soul)) return room >= soul;
        return room < other.room;
    }
};

Place findPlace(const Scale& scale, Inventory* inventory, int soul, bool person) {
    Place best;
    const auto offer = [&](Place place) { if (place.room > 0 && place.betterThan(best, soul)) best = place; };
    for (auto node = inventory->items; node; node = node->next) {
        const auto item = static_cast<Item*>(node->data);
        const auto gem = gemOf(item);
        if (!gem.capacity || (person && !gem.black)) continue;
        const int capacity = scale.of[gem.capacity], born = scale.of[gem.born];
        int plain = item->count;
        for (auto entry = item->lists; entry && entry->data; entry = entry->next) {
            const auto list = entry->data;
            const int own = soulOf(list), charge = own ? chargeOf(scale, list, own) : born;
            plain -= countOf(list);
            offer({item, list, charge, capacity - charge, gem.black});
        }
        if (plain > 0) offer({item, nullptr, born, capacity - born, gem.black});
    }
    return best;
}

// One line per capture in KrinikOblivionSmartSoulGems.log beside the plugin, started anew with the game.
HANDLE logFile{};
void putLine(const char* text, int size) {
    DWORD done{};
    if (logFile && size > 0) WriteFile(logFile, text, static_cast<DWORD>(size), &done, nullptr);
}

struct Report {
    char text[600];
    int size{};
    LARGE_INTEGER start{};
    Report() { text[0] = 0; if (logFile) QueryPerformanceCounter(&start); }
    template <class... T> void add(const char* format, T... values) {
        if (!logFile) return;
        const int room = static_cast<int>(sizeof text) - size;
        size += std::clamp(snprintf(text + size, room, format, values...), 0, room - 1);  // too long: the end is lost
    }
    // The time is that of the capture, without writing this line.
    void finish(const char* result) {
        if (!logFile) return;
        LARGE_INTEGER end{}, second{};
        QueryPerformanceCounter(&end);
        QueryPerformanceFrequency(&second);
        SYSTEMTIME now{};
        GetLocalTime(&now);
        char line[760];
        const int length = snprintf(line, sizeof line, "%02d:%02d:%02d.%03d %s | %s | %.1f us\r\n", now.wHour, now.wMinute,
            now.wSecond, now.wMilliseconds, text, result,
            static_cast<double>(end.QuadPart - start.QuadPart) * 1e6 / static_cast<double>(second.QuadPart));
        putLine(line, std::min(length, static_cast<int>(sizeof line) - 1));
    }
};

void openLog(U failed) {
    HMODULE self{};
    wchar_t path[1024];
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            reinterpret_cast<const wchar_t*>(&openLog), &self)) return;
    const DWORD size = GetModuleFileNameW(self, path, static_cast<DWORD>(std::size(path)));
    if (size < 4 || size >= std::size(path)) return;
    std::memcpy(path + size - 3, L"log", 3 * sizeof(wchar_t));
    const auto file = CreateFileW(path, GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return;
    logFile = file;
    char line[160];
    putLine(line, failed ? snprintf(line, sizeof line, NAME " " VERSION " off, unknown code at exe+%X\r\n", failed)
                         : snprintf(line, sizeof line, NAME " " VERSION " on\r\n"));
}

bool stock(Inventory* inventory, void* dead) { return at<bool (*)(Inventory*, void*)>(0x66486c0)(inventory, dead); }

// Stands in for the soul trap's call of exe+0x66486C0. True: at least one gem took something.
bool capture(Inventory* inventory, void* dead) {
    const auto base = (*reinterpret_cast<void* (***)(void*)>(dead))[0x310 / 8](dead);
    const auto creature = cast(base, creatureType);
    const bool person = cast(base, personType) != nullptr;
    const int size = creature ? at<int (*)(void*)>(0x68419f0)(creature) : 5;
    Report report;
    const Scale scale;
    report.add("%s soul %d:", person ? "person," : "creature,", size);
    const bool ours = size > 0 && size < 6 && scale.usable();
    const int soul = ours ? scale.of[size] : 0;
    int rest = soul;
    // Every pass fills one gem to the brim or ends, so the number of gems bounds the loop.
    while (rest > 0) {
        const auto place = findPlace(scale, inventory, soul, person);
        if (!place.item) break;
        const int poured = std::min(rest, place.room);
        const bool shared = !place.list || countOf(place.list) > 1;
        write(scale, shared ? attach(place.item, place.list) : place.list, place.charge + poured);
        rest -= poured;
        report.add(" %06X %d>%d", place.item->object->id, place.charge, place.charge + poured);
    }
    if (rest < soul) {
        report.add(", lost %d of %d", rest, soul);
        report.finish("poured");
        return true;
    }
    // Nothing of ours could take it: other gems, or the message that no gem is large enough.
    const bool done = stock(inventory, dead);
    report.finish(!ours ? "unknown size or settings, left to the game" : done ? "taken by the game" : "no gem");
    return done;
}

// The body of the replaced function becomes the board for the jumps.
constexpr U board = 0x66401d0, boardEnd = 0x6640272, boardPrint = 0xcb8c3fd4;
constexpr U toZero = board + 0x10, toCapture = board + 0x20, same = board + 0x30;
struct Call { U place, before, after; };
constexpr U sizeOfItem = 0x6640140, setting = 0x69303d0;
constexpr Call calls[]{
    {0x69ab633, 0x66486c0, toCapture},
    {0x675d9ee, sizeOfItem, toZero}, {0x675d9f5, setting, same},  // a gem's row at the altar
    {0x67702b0, sizeOfItem, toZero}, {0x67702b7, setting, same},  // a gem's row in the inventory
    {0x67b40f6, sizeOfItem, toZero}, {0x67b40fd, setting, same},  // the charge a recharge gives
    {0x67b41b1, sizeOfItem, toZero}, {0x67b41b8, setting, same},  // the number on the recharge page
};

U fingerprint(const Byte* first, const Byte* last) {
    U value = 2166136261u;
    while (first != last) value = (value ^ *first++) * 16777619u;
    return value;
}

template <class F> void jump(Byte* place, F target) {
    const Byte code[6]{0xff, 0x25};
    const auto address = reinterpret_cast<std::uint64_t>(target);
    std::memcpy(place, code, sizeof code);
    std::memcpy(place + sizeof code, &address, sizeof address);
}

bool put(Byte* place, const Byte* bytes, std::size_t size) {
    DWORD before{}, ignored{};
    if (!VirtualProtect(place, size, PAGE_EXECUTE_READWRITE, &before)) return false;
    std::memcpy(place, bytes, size);
    FlushInstructionCache(GetCurrentProcess(), place, size);
    VirtualProtect(place, size, before, &ignored);
    return true;
}

// 0 when connected, otherwise the first address that is not the known game. Then nothing has changed.
U install(Byte* image) {
    if (fingerprint(image + board, image + boardEnd) != boardPrint) return board;
    for (const auto& call : calls) {
        U distance{};
        std::memcpy(&distance, image + call.place + 1, sizeof distance);
        if (image[call.place] != 0xe8 || distance != call.before - (call.place + 5)) return call.place;
    }
    game = image;
    Byte body[boardEnd - board], old[sizeof body];
    std::memcpy(old, image + board, sizeof old);
    std::memset(body, 0xcc, sizeof body);
    jump(body, charge);
    jump(body + (toZero - board), chargeOrNone);
    jump(body + (toCapture - board), capture);
    const Byte echo[]{0x89, 0xc8, 0xc3};  // mov eax, ecx; ret
    std::memcpy(body + (same - board), echo, sizeof echo);
    // The board first: a call must never point at the old code.
    if (!put(image + board, body, sizeof body)) return board;
    std::size_t done = 0;
    for (const auto& call : calls) {
        const U distance = call.after - (call.place + 5);
        if (!put(image + call.place + 1, reinterpret_cast<const Byte*>(&distance), sizeof distance)) break;
        ++done;
    }
    if (done == std::size(calls)) return 0;
    const U failed = calls[done].place;
    while (done--) {
        const U distance = calls[done].before - (calls[done].place + 5);
        put(image + calls[done].place + 1, reinterpret_cast<const Byte*>(&distance), sizeof distance);
    }
    put(image + board, old, sizeof old);
    return failed;
}
}

#ifdef KOMP_FIXTURE
// The fixture accepts a private copy of the game image only.
extern "C" __declspec(dllexport) bool testCopy(Byte* image) { return !install(image); }
// Writes the line of a capture into the given file without a game.
extern "C" __declspec(dllexport) void testLog(HANDLE file, int count) {
    logFile = file;
    Report report;
    report.add("%s soul %d:", "creature,", 5);
    for (int i = 0; i < count; ++i) report.add(" %06X %d>%d", 0x23d67, 0, 150);
    report.add(", lost %d of %d", 100, 1600);
    report.finish("poured");
    logFile = nullptr;
}
#endif

extern "C" __declspec(dllexport) const VersionData OBSEPlugin_Version{
    1, 2, NAME, "Krinik", 2, 0, {retail, obse022}, 0, 0, 0, {}
};
extern "C" __declspec(dllexport) bool OBSEPlugin_Load(const Runtime* runtime) {
    if (!runtime || runtime->isEditor ||
        (runtime->game != retail && runtime->game != obse022)) return false;
    auto image = reinterpret_cast<Byte*>(GetModuleHandleW(nullptr));
    if (!image) return false;
    const auto nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(image +
        reinterpret_cast<const IMAGE_DOS_HEADER*>(image)->e_lfanew);
    if (nt->FileHeader.TimeDateStamp != 0xf19077a4 ||
        nt->OptionalHeader.SizeOfImage != 0x9e1e000) return false;
    const U failed = install(image);
    openLog(failed);
    return !failed;
}
