// KrinikOblivionSmartSoulGems. OBSE64, Steam 1.512.105.0 only. The strength by the charge, 0.4.0, and by the Intelligence, 0.5.0,
// is [TESTED: 2026-12-23 · run t2, E10 to E12 · KUMM testcases/reports/2026-12-23_komp045_t2.md]
//
// A trapped soul first tops up partly filled soul gems of its catcher, the rest goes into empty ones. The altar, the
// enchanting page and the recharge window then see the charge that really lies in the gem.
//
// What is taken out of a gem wears it. A weapon takes only the charge it lacks, the altar takes all of it. The gem
// loses as much of its capacity as it gave: 450 of 1600 minus 329 leaves 121 of 1271. A gem without capacity is gone.
// Azura's Star never wears. The menus show both numbers, "121/1271", in place of the word for the size of the soul.
//
// The altar goes by the charge in one straight line, the five sizes of a soul decide nothing there. What the grand soul
// gives, times the charge of the gem, by the charge of a grand soul: 1600 is twice as strong as 800. The line holds for
// the largest cost an enchantment of a weapon may have and for the constant effects of armour and jewellery. The largest
// cost also grows with the Intelligence of the hero, the constant effects do not.
//
// Where the charge lives. The game keeps one byte per filled gem, the size of its soul from 1 to 5, in the gem's own
// data list. That byte stays an ordinary size, because without this plugin the altar uses it as an index. The exact charge lies
// beside it in ExtraTimeLeft, the burning time of a torch, which the game copies, compares, saves and loads for any
// item. It is counted in the game's own numbers for the five sizes, 150, 300, 800, 1200 and 1600: two petty souls are
// one lesser soul, pouring neither makes nor loses charge. A gem without that field holds exactly the charge of its
// size, so every gem of an old save is valid, and without this plugin a topped-up gem is an ordinary filled gem of the
// size below its charge.
//
// The wear stands in the same field: wear * 4096 + charge. Both stay below 4096, so a float holds them exactly.
//
// How it is connected. The function that returns the charge of an item is replaced, its old body holds the jumps to
// this plugin. One call of the soul trap and the pairs of calls "size of the soul, then its charge" or "then its word"
// get new targets. Two blocks that remove the used gem, of the recharge window and of the altar, call this plugin, and
// two that look up the largest cost, of the altar and of the page of an effect.
// No tick or polling. A worn empty from an earlier version needs one native ExtraSoul on first count.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <iterator>

#define NAME "KrinikOblivionSmartSoulGems"
#define VERSION "0.5.1"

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
void removeSoul(void* list) { at<void (*)(void*)>(0x661d6f0)(list); }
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
const char* wordOf(int size) { return at<const char* (*)(int)>(0x6930350)(size); }
Byte* player() { return *at<Byte**>(0x941f708); }
Inventory* bagOf(Byte* person) { return at<Inventory* (*)(void*)>(0x6617250)(person + 0x88); }
// The game's table of all forms by number.
Form* formOf(U id) {
    struct Entry { Entry* next; U id; Form* form; };
    const auto table = game + 0x8fab540;
    const auto index = (*reinterpret_cast<U (***)(void*, U)>(table))[1](table, id);
    auto entry = (*reinterpret_cast<Entry***>(table + 0x10))[index];
    while (entry && entry->id != id) entry = entry->next;
    return entry ? entry->form : nullptr;
}

constexpr int step = 4096;  // one float holds wear * step + charge

// What the five sizes of a soul give, 150 to 1600 in the game. Read each time, the pack may change these settings.
struct Scale {
    int of[6]{};
    Scale() { for (int size = 1; size < 6; ++size) of[size] = settingOf(size); }
    bool usable() const {
        for (int size = 1; size < 6; ++size) if (of[size] <= of[size - 1]) return false;
        return of[5] < step;
    }
    int sizeFor(int charge) const {
        int size = 1;
        while (size < 5 && of[size + 1] <= charge) ++size;
        return size;
    }
};

// The five sizes, empty or sold with a soul in them, and Azura's Star. Quest gems and gems of other mods stay with the
// game's own rules.
constexpr U blackGem = 0x192, star = 0x193, firstFilled = 0x382d1, filledBlack = 0x382e0;
constexpr U emptyGems[]{0x23d67, 0x23d69, 0x15b8b, 0x15b8c, 0x15b8e, blackGem, star};
struct Gem { int born{}, capacity{}; bool black{}; };  // capacity 0: not ours
Gem gemOf(const Item* item) {
    if (!item || item->count < 1 || !item->object) return {};
    const U id = item->object->id;
    if ((id < firstFilled || id > filledBlack) && std::find(std::begin(emptyGems), std::end(emptyGems), id) == std::end(emptyGems)) return {};
    const auto base = reinterpret_cast<const Byte*>(item->object);
    if (base[baseSoul] > 5 || base[baseCapacity] > 5) return {};
    return {base[baseSoul], base[baseCapacity], id == blackGem || id == filledBlack};
}

struct Load { int charge{}, wear{}; };

// The field counts only while it agrees with the size and the capacity. Anything else wrote the soul after us: trust
// the size. list: null or the own data of a gem, born and capacity: sizes of its base form.
Load loadOf(const Scale& scale, void* list, int born, int capacity) {
    const int own = list ? soulOf(list) : 0;
    if (own < 0 || own > 5) return {};
    const auto time = list ? timeOf(list) : 0.0f;
    if (time > 0 && time < static_cast<float>(step) * step) {
        const int both = static_cast<int>(time + 0.5f);
        const Load load{both % step, both / step};
        if (load.charge + load.wear <= scale.of[capacity] && (load.charge ? scale.sizeFor(load.charge) : 0) == own) return load;
    }
    return {scale.of[own ? own : born], 0};
}

// Replaces exe+0x66401D0 with the same answers for everything we did not write.
int charge(Item* item) {
    if (item->lists && item->lists->data) {
        const auto list = item->lists->data;
        if (soulOf(list)) return loadOf(Scale{}, list, 0, std::min<int>(reinterpret_cast<Byte*>(item->object)[baseCapacity], 5)).charge;
    }
    const auto gem = static_cast<Byte*>(cast(item->object, soulGemType));
    return gem && gem[baseSoul] ? settingOf(gem[baseSoul]) : -1;
}

// What the grand soul gives, times the charge, by the charge of a grand soul. In double, and divided last: a whole number
// stays whole, and a full grand gem gives exactly what it gives in the game.
float partOf(float whole, int held) {
    const int grand = settingOf(5);
    return grand > 0 ? static_cast<float>(static_cast<double>(whole) * std::clamp(held, 0, grand) / grand) : 0.0f;
}
// The Intelligence of the hero, with potions and rings: virtual int Actor::GetActorValue(int), attribute 1.
int intelligence() {
    const auto hero = player();
    return hero ? std::max((*reinterpret_cast<int (***)(void*, int)>(hero))[0x578 / 8](hero, 1), 0) : 0;
}
// What a full grand gem allows. The setting of the pack stands for 50, at 100 it is twice as much, 800 with Better Enchanting.
// Away from 100 the natural logarithm flattens the curve on both sides. This curve has no end, the charge of
// the gem is the end: limitOf() below never gives more than 1600 for a grand one, reached at an Intelligence of about 420.
float grandLimit(float setting, int mind) {
    const double away = 50 * std::log(1 + std::abs(mind - 100) / 50.0);
    return static_cast<float>(std::floor(setting * (mind < 100 ? 100 - away : 100 + away) / 50 + 0.5));
}
// The largest cost of an enchantment this gem allows. The game takes one of five limits by the size of the soul, here the
// limit of the grand soul counts for all. Never more than the charge, as in the game.
int limitOf(Item* item) {
    const int held = std::max(charge(item), 0);
    const auto grand = *at<const float**>(0x9481ca8);  // fEnchantGrandLimit, the last of the game's five
    return grand ? std::min(held, static_cast<int>(partOf(grandLimit(*grand, intelligence()), held))) : 0;
}
// Replaces exe+0x68A9C40, the strength of a constant effect: cost * factor * size of the soul + offset, rounded. `held` is
// the charge, the callers of this plugin hand it over in place of the size. The weakest effect is 1, an effect of 0 would
// use the gem up for nothing.
float strengthOf(float cost, float factor, int held) {
    const float grand = cost * factor * 5.0f + *at<const float*>(0x8fb6158);  // fMagicCEEnchantMagOffset
    return std::max(std::floor(partOf(grand, held) + 0.5f), 1.0f);
}

// What the menus show. They ask for the charge of an item, then for the full charge of its size, then for the word.
// One thread and one row at a time, so the row's gem is remembered between these calls.
struct Row { Load load; int full{}; } row;
Row rowOf(Item* item) {
    const auto gem = gemOf(item);
    if (!gem.capacity) return {};
    const Scale scale;
    if (!scale.usable()) return {};
    const auto load = loadOf(scale, item->lists ? item->lists->data : nullptr, gem.born, gem.capacity);
    return {load, scale.of[gem.capacity] - load.wear};
}
int chargeOrNone(Item* item) {
    row = rowOf(item);
    return std::max(charge(item), 0);
}
int fullOf(int size) { return row.full ? row.full : settingOf(size); }
// Two calls in a row: the first gets the item, the second the answer of the first.
char words[8][16];
int nextWord{};
int wordOfItem(Item* item) {
    const auto now = rowOf(item);
    if (!now.full) return at<int (*)(Item*)>(0x6640140)(item);
    nextWord = (nextWord + 1) % static_cast<int>(std::size(words));
    snprintf(words[nextWord], sizeof words[0], "%d/%d", now.load.charge, now.full);
    return 8 + nextWord;
}
const char* wordFor(int size) { return size < 8 ? wordOf(size) : words[size - 8]; }

// 676F54C supplies the name copied into the inventory vector, before the hover panel
// is ever asked for a gem. The native formatter resolves the two localization keys.
const char* inventoryName(Item* item) {
    const auto name = at<const char* (*)(Item*)>(0x663d360)(item);
    if (!name || std::strncmp(name, "LOC_FN_", 7) != 0) return name;
    const auto now = rowOf(item);
    if (!now.full || !name[7]) return name;
    // The formatter splits on whitespace. Leave literals, oversized keys and
    // preformatted arguments alone. Bound the scan even for a foreign override.
    // The caller copies the bytes immediately, in the same TES menu invocation.
    static char label[256];
    constexpr char prefix[] = "LOC_AS_KrinikGemCharge ";
    constexpr auto offset = sizeof prefix - 1;
    std::size_t length = 7;
    while (name[length]) {
        if (length >= sizeof label - offset - 16 || static_cast<unsigned char>(name[length]) <= ' ') return name;
        ++length;
    }
    std::memcpy(label, prefix, offset);
    std::memcpy(label + offset, name, length);
    const int n = snprintf(label + offset + length, 16, " %d/%d", now.load.charge, now.full);
    return n > 0 && n < 16 ? label : name;
}

// A 0.5.0 empty may have only ExtraTimeLeft. The native count and row lookup ignore
// that type but both give ExtraSoul its own row, including a soul of size zero.
// TEMP_MIGRATION 2026-12-28 | pack 0.6.0 | from 0.5.0 worn empties with only ExtraTimeLeft | add zero ExtraSoul on count, preserving wear | remove when no supported save needs this repair and both count redirects retire
int countGemRows(Item* item) {
    if (item && item->lists && item->object && item->object->id != star) {
        const auto gem = gemOf(item);
        if (gem.capacity && !gem.born) {
            for (auto node = item->lists; node && node->data; node = node->next) {
                void* list = node->data;
                if (at<void* (*)(void*, Byte)>(0x6617370)(list, 0x2f)) continue;
                const float packed = timeOf(list);
                if (!(packed >= step && packed < step * step)) continue;
                const int wear = static_cast<int>(packed) / step;
                if (packed != static_cast<float>(wear * step)) continue;
                const Scale scale;
                if (scale.usable() && wear < scale.of[gem.capacity]) setSoul(list, 0);
            }
        }
    }
    return at<int (*)(Item*)>(0x6639ef0)(item);
}

void write(const Scale& scale, void* list, Load load) {
    const int size = load.charge ? scale.sizeFor(load.charge) : 0;
    if (size || load.wear) setSoul(list, size);
    else removeSoul(list);
    if (load.wear || load.charge != scale.of[size]) setTime(list, static_cast<float>(load.wear * step + load.charge));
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
    int charge{}, room{}, wear{};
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
            const auto load = loadOf(scale, list, gem.born, gem.capacity);
            plain -= countOf(list);
            offer({item, list, load.charge, capacity - load.wear - load.charge, load.wear, gem.black});
        }
        if (plain > 0) offer({item, nullptr, born, capacity - born, 0, gem.black});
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
        write(scale, shared ? attach(place.item, place.list) : place.list, {place.charge + poured, place.wear});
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

// The game's own way to use a gem up, with the arguments of its two callers. The second call forgets its quick key.
void useUp(Form* object, void* list) {
    const auto person = player();
    (*reinterpret_cast<void* (***)(void*, void*, void*, int, bool, bool, void*, void*, void*, bool, bool)>(person))[0x230 / 8](
        person, object, list, 1, false, false, nullptr, nullptr, nullptr, true, false);
    at<void (*)()>(0x6724b90)();
}
Item* itemOf(const Form* object) {
    const auto bag = bagOf(player());
    for (auto node = bag ? bag->items : nullptr; node; node = node->next) {
        const auto item = static_cast<Item*>(node->data);
        if (item && item->object == object) return item;
    }
    return nullptr;
}

// Takes charge out of the gem a menu shows. seen: the menu's own copy of the item, its data list is the real one.
// Returns what is left in the gem.
int spend(Item* seen, int wanted, const char* where) {
    Report report;
    const Scale scale;
    const auto gem = gemOf(seen);
    const auto object = seen->object;
    const auto list = seen->lists ? seen->lists->data : nullptr;
    if (!gem.capacity || !scale.usable()) {
        useUp(object, list);
        return 0;
    }
    auto load = loadOf(scale, list, gem.born, gem.capacity);
    const int full = scale.of[gem.capacity], before = load.charge, capacity = full - load.wear;
    const int taken = std::clamp(wanted, 0, load.charge);
    load.charge -= taken;
    if (object->id != star) load.wear += taken;
    report.add("%s, wants %d: %06X %d/%d > %d/%d", where, wanted, object->id, before, capacity, load.charge, full - load.wear);
    if (load.wear >= full) {
        useUp(object, list);
        report.finish("used up");
        return 0;
    }
    if (!taken) {
        report.finish("nothing taken");
        return load.charge;
    }
    if (!load.charge && gem.born) {
        // This form is born with a soul and cannot be empty. The empty gem of the same size takes its place.
        const auto empty = formOf(gem.black ? blackGem : emptyGems[gem.capacity - 1]);
        useUp(object, list);
        if (empty) {
            const auto person = player();
            (*reinterpret_cast<void (***)(void*, void*, void*, int)>(person))[0x228 / 8](person, empty, nullptr, 1);
            if (const auto item = itemOf(empty)) write(scale, attach(item, nullptr), load);
        }
        report.finish(empty ? "empty gem of the same size" : "no empty form");
        return 0;
    }
    if (list && countOf(list) == 1) write(scale, list, load);
    else if (const auto item = itemOf(object)) write(scale, attach(item, list), load);  // one gem out of a stack
    report.finish("worn");
    return load.charge;
}

// The recharge window reads the charge of the weapon, adds the whole charge of the gem and then removes the gem.
struct { float have, full; } weapon;
float weaponCharge(Item* item) {
    weapon = {at<float (*)(Item*)>(0x663dd80)(item), at<float (*)(Item*)>(0x663df60)(item)};
    return weapon.have;
}
void afterRecharge(Byte* menu) {
    const float lacks = std::clamp(weapon.full - weapon.have, 0.0f, 65535.0f);
    int whole = static_cast<int>(lacks);
    if (static_cast<float>(whole) < lacks) ++whole;
    const auto charge = reinterpret_cast<int*>(menu + 0x98);
    *charge = spend(*reinterpret_cast<Item**>(menu + 0x88), std::min(whole, *charge), "recharge");
}
// The altar turns the whole charge into the charge of the new weapon.
void afterEnchanting(Byte* menu) { spend(*reinterpret_cast<Item**>(menu + 0x58), step, "altar"); }

// The body of the replaced function becomes the board for the jumps.
constexpr U board = 0x66401d0, boardEnd = 0x6640272, boardPrint = 0xcb8c3fd4;
constexpr U jumpSize = 12;
constexpr U slot(U number) { return board + number * jumpSize; }
constexpr U toCharge = slot(0), toZero = slot(1), toCapture = slot(2), toFull = slot(3), toWordOfItem = slot(4), toWord = slot(5),
    toWeapon = slot(6), toRecharge = slot(7), toAltar = slot(8), toLimit = slot(9), toStrength = slot(10),
    toName = slot(11), toCount = slot(12), same = slot(13);
constexpr Byte echo[]{0x89, 0xc8, 0xc3};  // mov eax, ecx; ret
static_assert(toCharge == board && same + sizeof echo <= boardEnd);
struct Call { U place, before, after; };
constexpr U sizeOfItem = 0x6640140, setting = 0x69303d0, word = 0x6930350, strength = 0x68a9c40;
constexpr Call calls[]{
    {0x676f54c, 0x663d360, toName},
    // TEMP_MIGRATION 2026-12-28 | pack 0.6.0 | from 0.5.0 worn empties without ExtraSoul | route both row counts through the repair | remove when countGemRows retires and both original calls remain intact
    {0x663cd8c, 0x6639ef0, toCount}, {0x663cebb, 0x6639ef0, toCount},
    {0x69ab633, 0x66486c0, toCapture},
    {0x675d9ee, sizeOfItem, toZero}, {0x675d9f5, setting, same},  // a gem's row at the altar
    {0x67702b0, sizeOfItem, toZero}, {0x67702b7, setting, same},  // a gem's row in the inventory
    {0x67b40f6, sizeOfItem, toZero}, {0x67b40fd, setting, same},  // the charge a recharge gives
    {0x67b41b1, sizeOfItem, toZero}, {0x67b41b8, setting, same},  // the number on the recharge page
    {0x675da2a, setting, toFull}, {0x67702ec, setting, toFull},  // the capacity in the two rows
    {0x675da35, sizeOfItem, toWordOfItem}, {0x675da3c, word, toWord},  // the word of a row the game of 2006 drew at the altar
    {0x67a9287, sizeOfItem, toWordOfItem}, {0x67a928e, word, toWord},  // the word in the list of the altar the player sees
    {0x67702fe, sizeOfItem, toWordOfItem}, {0x6770305, word, toWord},  // the word in the inventory
    {0x67b418a, sizeOfItem, toWordOfItem}, {0x67b4191, word, toWord},  // the word on the recharge page
    {0x677a5d5, word, toWord},                                         // the word in the details of an item
    {0x67b49ac, 0x663dd80, toWeapon},
    // A constant effect of armour and jewellery: when a gem is put in, for the price, on the page of the effect
    {0x67a7d88, sizeOfItem, toCharge}, {0x67a7d99, strength, toStrength},
    {0x67a8269, sizeOfItem, toCharge}, {0x67a827a, strength, toStrength},
    {0x67c11fc, sizeOfItem, toCharge}, {0x67c120d, strength, toStrength},
};
// Blocks that get other code: `code`, a call of `target`, `answer`, a jump to `end`. The old bytes are held against the print.
struct Block { U first, end, print; Byte code[8]; U size, target; Byte answer[4]; U answerSize; };
constexpr Block blocks[]{
    // mov rcx, r13; call; jmp
    {0x67b4b5e, 0x67b4bd3, 0xe6efd5b7, {0x49, 0x8b, 0xcd}, 3, toRecharge, {}, 0},
    // mov rcx, rdi; call; jmp
    {0x67a6c71, 0x67a6cd8, 0xa0d4d538, {0x48, 0x8b, 0xcf}, 3, toAltar, {}, 0},
    // mov rcx, [rsp+48h]; call; mov ecx, eax; jmp. The details of a gem, `end` loads the label of the line
    {0x677a5bc, 0x677a5ce, 0x7018def4, {0x48, 0x8b, 0x4c, 0x24, 0x48}, 5, toWordOfItem, {0x89, 0xc1}, 2},
    // call; mov r12d, eax; jmp. The largest cost on the page of an effect. The game has put the gem into rcx
    {0x67c1839, 0x67c1871, 0xde93e0fb, {}, 0, toLimit, {0x41, 0x89, 0xc4}, 3},
    // call; mov r15d, eax; jmp. The same at the altar
    {0x67a833b, 0x67a837e, 0xfd287e9d, {}, 0, toLimit, {0x41, 0x89, 0xc7}, 3},
};

U fingerprint(const Byte* first, const Byte* last) {
    U value = 2166136261u;
    while (first != last) value = (value ^ *first++) * 16777619u;
    return value;
}

template <class F> void jump(Byte* place, F target) {
    // Keep all entries inside the original guarded body. RAX is volatile in the x64 ABI.
    const Byte code[jumpSize]{0x48, 0xb8, 0,0,0,0,0,0,0,0, 0xff, 0xe0};
    const auto address = reinterpret_cast<std::uint64_t>(target);
    std::memcpy(place, code, sizeof code);
    std::memcpy(place + 2, &address, sizeof address);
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
    for (const auto& block : blocks)
        if (fingerprint(image + block.first, image + block.end) != block.print) return block.first;
    game = image;
    Byte body[boardEnd - board], old[sizeof body];
    std::memcpy(old, image + board, sizeof old);
    std::memset(body, 0xcc, sizeof body);
    jump(body + (toCharge - board), charge);
    jump(body + (toZero - board), chargeOrNone);
    jump(body + (toCapture - board), capture);
    jump(body + (toFull - board), fullOf);
    jump(body + (toWordOfItem - board), wordOfItem);
    jump(body + (toWord - board), wordFor);
    jump(body + (toWeapon - board), weaponCharge);
    jump(body + (toRecharge - board), afterRecharge);
    jump(body + (toAltar - board), afterEnchanting);
    jump(body + (toLimit - board), limitOf);
    jump(body + (toStrength - board), strengthOf);
    jump(body + (toName - board), inventoryName);
    // TEMP_MIGRATION 2026-12-28 | pack 0.6.0 | from 0.5.0 worn empties without ExtraSoul | connect slot toCount to countGemRows | remove when both redirects retire, preserving other slots
    jump(body + (toCount - board), countGemRows);
    std::memcpy(body + (same - board), echo, sizeof echo);
    // The board first: a call must never point at the old code.
    if (!put(image + board, body, sizeof body)) return board;
    Byte was[std::size(blocks)][32];
    std::size_t built = 0, done = 0;
    U failed{};
    for (const auto& block : blocks) {
        Byte code[32];
        const U length = std::min<U>(block.end - block.first, sizeof code);
        std::memcpy(was[built], image + block.first, sizeof code);
        std::memcpy(code, was[built], sizeof code);
        std::memset(code, 0xcc, length);
        std::memcpy(code, block.code, block.size);
        Byte* next = code + block.size;
        const auto branch = [&](Byte operation, U target) {
            const U distance = target - (block.first + static_cast<U>(next - code) + 5);
            *next = operation;
            std::memcpy(next + 1, &distance, sizeof distance);
            next += 5;
        };
        branch(0xe8, block.target);
        next = std::copy_n(block.answer, block.answerSize, next);
        branch(0xe9, block.end);
        if (!put(image + block.first, code, length)) { failed = block.first; break; }
        ++built;
    }
    if (!failed) for (const auto& call : calls) {
        const U distance = call.after - (call.place + 5);
        if (!put(image + call.place + 1, reinterpret_cast<const Byte*>(&distance), sizeof distance)) { failed = call.place; break; }
        ++done;
    }
    if (!failed) return 0;
    while (built--) put(image + blocks[built].first, was[built], std::min<U>(blocks[built].end - blocks[built].first, sizeof was[0]));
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
// Its logarithm keeps to SSE2, the emulator of the stand knows no more.
extern "C" __declspec(dllexport) bool testCopy(Byte* image) { _set_FMA3_enable(0); return !install(image); }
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
