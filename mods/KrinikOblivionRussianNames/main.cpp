// KrinikOblivionRussianNames, native half. OBSE64, Steam 1.512.105.0 only.
// [TESTED: 2026-12-22 · Full RU, saves that crashed the stock game load from Continue and from the
// menu after death · KUMM testcases/reports/2026-12-22_komp_names205.md]
//
// The game sends a save name to the Oblivion core as UTF-8 and reads it back
// byte by byte when the core reports Notify_Oblivion_Load_Completed. A name
// with a Cyrillic hero then matches no entry of VAltarSaveSystem's save table,
// and the handler reads a flag through the missing entry (exe+0x48C4D94, read
// of 0x96). Every save except the quicksave carries the hero's name.
//
// The game already contains the matching FString constructor for UTF-8, with
// the same arguments. This plugin points that one call at it. No hook, no
// tick, no allocation. ASCII names give the same string through both.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <cstdint>
#include <cstring>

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

// The handler's first instructions belong to whoever hooks it (Mainspring
// does), so the check starts after the prologue and the patch stays inside.
constexpr U handlerBody = 0x4768bfa, handlerEnd = 0x4768c95;
constexpr U convertCall = 0x4768c19, afterCall = convertCall + 5;
constexpr U fromBytes = 0xddae00;                       // FString(const ANSICHAR*)
constexpr U fromUtf8 = 0xddb020, fromUtf8End = 0xddb0c9; // FString(const UTF8CHAR*)

U fingerprint(const Byte* first, const Byte* last) {
    U value = 2166136261u;
    while (first != last) value = (value ^ *first++) * 16777619u;
    return value;
}

bool install(Byte* image) {
    if (fingerprint(image + handlerBody, image + handlerEnd) != 0x216c2c4f ||
        fingerprint(image + fromUtf8, image + fromUtf8End) != 0x11f01496) return false;
    U distance{};
    std::memcpy(&distance, image + convertCall + 1, sizeof distance);
    if (image[convertCall] != 0xe8 || distance != fromBytes - afterCall) return false;
    DWORD before{}, ignored{};
    if (!VirtualProtect(image + convertCall, 5, PAGE_EXECUTE_READWRITE, &before)) return false;
    distance = fromUtf8 - afterCall;
    std::memcpy(image + convertCall + 1, &distance, sizeof distance);
    FlushInstructionCache(GetCurrentProcess(), image + convertCall, 5);
    VirtualProtect(image + convertCall, 5, before, &ignored);
    return true;
}
}

#ifdef KOMP_FIXTURE
// The fixture accepts a private copy of the game image only.
extern "C" __declspec(dllexport) bool testCopy(Byte* image) { return install(image); }
#endif

extern "C" __declspec(dllexport) const VersionData OBSEPlugin_Version{
    1, 1, "KrinikOblivionRussianNames", "Krinik", 2, 0, {retail, obse022}, 0, 0, 0, {}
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
    return install(image);
}
