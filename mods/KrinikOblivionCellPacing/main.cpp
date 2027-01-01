// KrinikOblivionCellPacing. OBSE64, Steam 1.512.105.0 only. [TESTED: 2027-01-01 · 0.1.0 in trials d33 and d35 · KUMM testcases/TC_komp_cell_pacing.md]
//
// The things of a cell are made a few at a time while the hero travels, and not all of them in one frame.
//
// Why. The old engine hands the things of a cell to Unreal in a queue of that cell. Things of the game lie ready in the level, things a
// plugin has placed are made on the spot, half a millisecond and more each. The game has a time limit for such a queue, 3 ms a frame,
// and its runner turns the limit off for exactly these queues. A village of a mod then costs one frame of 50 to 200 ms.
// How it was found and measured: KUMM games/OblivionRemastered/GAME_ARCHITECTURE_INTERNAL_MAP.md, «The queue of a cell».
//
// How it is done. The runner says «limit off» before a queue and «limit on» after it, in two places. These four calls come here.
// - Before a queue it gets what is left of one allowance for all queues together, and the limit stays on. With nothing left the queue
//   waits for a later frame, as the game itself treats a queue that has used up its time. Order and contents of a queue never change.
// - The allowance grows with the time that passes and is taken by the work that was done. One long thing is paid back by the next frames.
// - Behind a loading screen everything stays as in the game. The game marks that time itself, it raises the limit of its level streaming.
// - Work that waits longer than two seconds gets a larger allowance, so nothing stays away for long on a fast horse.
// Nothing runs without a queue: no tick, no thread. The save knows nothing of it. When a place is not the known code, nothing is changed.
// LTSharpe's OblivionPerfFix paces people and creatures in the main queue and reads the same places at its own start, before this plugin.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <algorithm>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <iterator>

#define NAME "KrinikOblivionCellPacing"
#define VERSION "0.1.1"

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

// ---- the allowance -----------------------------------------------------------------------------------------------
// Milliseconds of work on the game thread. At 60 frames a second 0.18 of the time is 3 ms a frame, the limit the game was built with.
constexpr double share = 0.18, most = 4, debt = -12;
constexpr double patience = 2000, again = 250;                      // ms: work waits so long before it gets more, a gap that ends a wait

struct Allowance {
    double left = most, last = 0;                                   // ms to spend, the moment it was counted
    double since = 0, waited = 0;                                   // when the present wait began, when a queue was last left unfinished
    double work = 0, longest = 0;                                   // what this wait has cost, its longest single run
    U runs = 0;

    // A gap without unfinished work ends a wait. Without this the quiet time up to the next cell counted as waiting and gave it four times the
    // allowance, 18 ms in the first frame behind a pause of 12 s. Found by the reviewer of 0.6.0, test_pause.
    bool over(double now) const { return since > 0 && now - waited > again; }
    double hurry(double now) const { return since > 0 && now - since > patience ? std::min((now - since) / patience, 4.0) : 1; }
    // The whole milliseconds the next queue may take. 0: it waits, the step of the game looks at the clock before the first thing.
    U next(double now) {
        if (over(now)) since = 0;
        const double more = hurry(now);
        left = std::min(left + std::clamp(now - last, 0.0, 1000.0) * share * more, most * more);
        last = now;
        return left >= 1 ? static_cast<U>(left) : 0;
    }
    // took: ms of the run that just ended. unfinished: the queue has more.
    void ran(double now, double took, bool unfinished) {
        left = std::max(left - took, debt);
        if (unfinished) {
            if (since <= 0) { since = now; work = longest = 0; runs = 0; }
            waited = now;
        }
        work += took;
        longest = std::max(longest, took);
        ++runs;
    }
};
Allowance allowance;

// ---- the game ----------------------------------------------------------------------------------------------------
constexpr U streamingLimit = 0x8e41670;                             // s.LevelStreamingActorsUpdateTimeLimit, float, ms
constexpr float loadingLimit = 1000;                                // a few ms in play, 10 s behind a loading screen
constexpr U answer = 0x8f15fa9;                                     // what the last run of a queue said, the runner notes it there
constexpr Byte outOfTime = 3, closed = 4;                           // closed: the last command was the end, the game has deleted the queue
constexpr U table = 0x80, queueKey = 0x40, queueLimit = 0x80;       // of the manager, of an entry of the runner, of a queue
constexpr U findQueue = 0x4593930, steps = 0x7b026b0;               // Queue* (table, key), the virtual functions of a queue with a limit
constexpr U limitSwitch = 0x98;                                     // virtual void (bool) of the manager
constexpr U stockLimit = 3;

double clockNow() {
    static const double unit = [] { LARGE_INTEGER f; QueryPerformanceFrequency(&f); return 1000.0 / static_cast<double>(f.QuadPart); }();
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    return static_cast<double>(t.QuadPart) * unit;
}
void limit(Byte* manager, bool on) { (*reinterpret_cast<void (***)(void*, bool)>(manager))[limitSwitch / 8](manager, on); }

Byte* running{};                                                    // the queue between the two calls, only when it runs with our limit
double began{};

void before(Byte* manager, Byte* entry) {
    running = nullptr;
    if (at<float>(streamingLimit) >= loadingLimit) { limit(manager, false); return; }
    const auto queue = reinterpret_cast<Byte* (*)(Byte*, U)>(game + findQueue)(manager + table, in<U>(entry, queueKey));
    if (!queue || in<Byte*>(queue, 0) != game + steps) { limit(manager, false); return; }
    began = clockNow();
    if (allowance.over(began) && allowance.waited - allowance.since > 500)
        line("things of new cells spread over %.1f s: %.0f ms of work in %u runs, longest %.0f ms",
             (allowance.waited - allowance.since) / 1000, allowance.work, allowance.runs, allowance.longest);
    in<U>(queue, queueLimit) = allowance.next(began);
    running = queue;
    limit(manager, true);
}
void after(Byte* manager) {
    limit(manager, true);                                           // as the runner does
    if (!running) return;
    const Byte said = at<Byte>(answer);
    if (said != closed) in<U>(running, queueLimit) = stockLimit;    // the memory of a closed queue is free already, exe+4596C30
    running = nullptr;
    const double now = clockNow();
    allowance.ran(now, now - began, said == outOfTime);
}

// ---- the places --------------------------------------------------------------------------------------------------
// Every place is a call of the switch: mov rax, [r12]; the argument; mov rcx, r12; call [rax+98h]. The runner keeps nothing in the registers
// a call may change. rbx is its entry of the cell, the first two places get it as the second argument.
constexpr Byte off[]{0x49, 0x8b, 0x04, 0x24, 0x33, 0xd2, 0x49, 0x8b, 0xcc, 0xff, 0x90, 0x98, 0x00, 0x00, 0x00};  // edx = 0 in the middle
constexpr Byte on[]{0xb2, 0x01, 0x49, 0x8b, 0x04, 0x24, 0x49, 0x8b, 0xcc, 0xff, 0x90, 0x98, 0x00, 0x00, 0x00};   // dl = 1 at the start
static_assert(sizeof off == sizeof on);
constexpr U offs[]{0x4881c39, 0x4881e58}, ons[]{0x4881c5b, 0x4881e7a};
// What the calls rely on: the look at the clock in the step of a queue, the first bytes of the search, the note of the answer.
struct Known { U at; Byte size, bytes[16]; };
constexpr Known known[]{
    {0x4590e66, 7, {0x80, 0x3d, 0xd3, 0xd8, 0xd3, 0x04, 0x00}},                                      // cmp byte [limit is on], 0
    {0x4590e7d, 6, {0x8b, 0x83, 0x80, 0x00, 0x00, 0x00}},                                            // mov eax, [queue+80h]
    {0x4590ebb, 2, {0xb0, outOfTime}},                                                               // mov al, 3
    {0x45910b4, 3, {0x40, 0xb7, closed}},                                                            // mov dil, 4, its answer then
    {0x45910fe, 11, {0x41, 0x8b, 0xd6, 0x48, 0x8b, 0xcd, 0xe8, 0x27, 0x5b, 0x00, 0x00}},             // a closed queue is deleted here
    {0x458f42d, 8, {0xc7, 0x44, 0x24, 0x20, stockLimit, 0x00, 0x00, 0x00}},                          // the limit a new queue gets
    {0x4593930, 9, {0x8b, 0x41, 0x08, 0x45, 0x33, 0xdb, 0x3b, 0x41, 0x34}},                          // the search
    {0x4881c4f, 6, {0x8b, 0x53, 0x40, 0xff, 0x50, 0x70}}, {0x4881e6e, 6, {0x8b, 0x53, 0x40, 0xff, 0x50, 0x70}},  // edx = [rbx+40h], run
    {0x4881c55, 6, {0x88, 0x05, 0x4e, 0x43, 0x69, 0x04}}, {0x4881e74, 6, {0x88, 0x05, 0x2f, 0x41, 0x69, 0x04}},  // the answer
    {0x0a1d36b, 14, {0x4c, 0x8d, 0x05, 0xfe, 0x42, 0x42, 0x08, 0x48, 0x8d, 0x15, 0x87, 0xdc, 0xbe, 0x06}},       // the variable of the streaming
};

bool put(Byte* place, const Byte* bytes, std::size_t size) {
    DWORD former{}, ignored{};
    if (!VirtualProtect(place, size, PAGE_EXECUTE_READWRITE, &former)) return false;
    std::memcpy(place, bytes, size);
    FlushInstructionCache(GetCurrentProcess(), place, size);
    VirtualProtect(place, size, former, &ignored);
    return true;
}

// 0 when connected, otherwise the first address that is not the known game, or the step that failed. Then nothing has changed.
U install(Byte* image, std::size_t size) {
    for (const auto& k : known) if (std::memcmp(image + k.at, k.bytes, k.size)) return k.at;
    for (const U a : offs) if (std::memcmp(image + a, off, sizeof off)) return a;
    for (const U a : ons) if (std::memcmp(image + a, on, sizeof on)) return a;
    if (*reinterpret_cast<Byte**>(image + steps + 0x28) != image + 0x4590e60) return steps;
    Byte* board = nullptr;                                          // near enough for a call of the game
    for (std::size_t step = 1; step < 4096 && !board; ++step)
        board = static_cast<Byte*>(VirtualAlloc(image + ((size + 0xffff) & ~std::size_t{0xffff}) + step * 0x10000, 4096,
                                                MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
    if (!board) return 1;
    std::memset(board, 0xcc, 4096);
    const std::uint64_t functions[]{reinterpret_cast<std::uint64_t>(&before), reinterpret_cast<std::uint64_t>(&after)};
    constexpr Byte jump[]{0xff, 0x25, 0, 0, 0, 0};                  // jmp [rip], the address follows
    for (std::size_t i = 0; i < std::size(functions); ++i) {
        std::memcpy(board + i * 16, jump, sizeof jump);
        std::memcpy(board + i * 16 + sizeof jump, &functions[i], sizeof functions[i]);
    }
    DWORD ignored{};
    if (!VirtualProtect(board, 4096, PAGE_EXECUTE_READ, &ignored)) { VirtualFree(board, 0, MEM_RELEASE); return 2; }
    FlushInstructionCache(GetCurrentProcess(), board, 4096);
    game = image;
    struct Place { U at; const Byte* stock; std::size_t function; };
    const Place places[]{{ons[0], on, 1}, {ons[1], on, 1}, {offs[0], off, 0}, {offs[1], off, 0}};  // «after» first: alone it changes nothing
    for (std::size_t i = 0; i < std::size(places); ++i) {
        Byte code[sizeof off];
        std::memset(code, 0x90, sizeof code);
        constexpr Byte arguments[]{0x49, 0x8b, 0xcc, 0x48, 0x8b, 0xd3, 0xe8};  // mov rcx, r12; mov rdx, rbx; call
        std::memcpy(code, arguments, sizeof arguments);
        const auto distance = static_cast<std::int32_t>(board + places[i].function * 16 - (image + places[i].at + sizeof arguments + 4));
        std::memcpy(code + sizeof arguments, &distance, sizeof distance);
        if (put(image + places[i].at, code, sizeof code)) continue;
        const U failed = places[i].at;
        while (i--) put(image + places[i].at, places[i].stock, sizeof code);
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
// The fixture gives a private copy of the image of the game, never the running one.
extern "C" __declspec(dllexport) U testCopy(Byte* image, std::size_t size) { return install(image, size); }
extern "C" __declspec(dllexport) void testReset() { allowance = {}; }
extern "C" __declspec(dllexport) U testNext(double now) { return allowance.next(now); }
extern "C" __declspec(dllexport) void testRan(double now, double took, bool unfinished) { allowance.ran(now, took, unfinished); }
// The second of the two calls on a queue of the test, as the runner leaves it behind a run that said this. The game is the copy of testCopy.
extern "C" __declspec(dllexport) void testAfter(Byte* manager, Byte* queue, Byte said) {
    at<Byte>(answer) = said;
    running = queue;
    began = clockNow();
    after(manager);
}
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
