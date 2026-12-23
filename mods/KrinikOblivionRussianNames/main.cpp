// KrinikOblivionRussianNames, native half. A Lua C library, loaded by repair.lua. Steam 1.512.105.0 only.
// The same change ran as an OBSE64 plugin in 0.4.2 and 0.4.3: KUMM testcases/reports/2026-12-22_komp_names205.md.
// As a library it needs UE4SS alone, so Fixed Vanilla has it too.
// [TESTED: 2026-12-23 · as a library in Fixed Vanilla and Full, both languages · KUMM testcases/reports/2026-12-23_komp044_names.md]
//
// The game sends a save name to the Oblivion core as UTF-8 and reads it back
// byte by byte when the core reports Notify_Oblivion_Load_Completed. A name
// with a Cyrillic hero then matches no entry of VAltarSaveSystem's save table,
// and the handler reads a flag through the missing entry (exe+0x48C4D94, read
// of 0x96). Every save except the quicksave carries the hero's name.
//
// The game already contains the matching FString constructor for UTF-8, with
// the same arguments. This library points that one call at it. No hook, no
// tick, no allocation. ASCII names give the same string through both.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <cstdint>
#include <cstring>

namespace {
using U = std::uint32_t;
using Byte = unsigned char;

// The handler's first instructions belong to whoever hooks it (Mainspring
// does), so the check starts after the prologue and the patch stays inside.
constexpr U handlerBody = 0x4768bfa, handlerEnd = 0x4768c95;
constexpr U convertCall = 0x4768c19, afterCall = convertCall + 5;
constexpr U fromBytes = 0xddae00;                       // FString(const ANSICHAR*)
constexpr U fromUtf8 = 0xddb020, fromUtf8End = 0xddb0c9; // FString(const UTF8CHAR*)
constexpr U oldDistance = fromBytes - afterCall, newDistance = fromUtf8 - afterCall;

U fingerprint(const Byte* first, const Byte* last) {
    U value = 2166136261u;
    while (first != last) value = (value ^ *first++) * 16777619u;
    return value;
}

// True when the call leads to the UTF-8 constructor afterwards. A second call finds the work done and changes nothing:
// UE4SS runs every script again when it reloads its mods. The four bytes lie inside one aligned quadword, so the
// game thread sees the old target or the new one, never a mixture.
bool install(Byte* image) {
    Byte body[handlerEnd - handlerBody];
    std::memcpy(body, image + handlerBody, sizeof body);
    constexpr U operand = convertCall + 1 - handlerBody;
    U distance{};
    std::memcpy(&distance, body + operand, sizeof distance);
    if (distance != oldDistance && distance != newDistance) return false;
    std::memcpy(body + operand, &oldDistance, sizeof oldDistance);
    if (fingerprint(body, body + sizeof body) != 0x216c2c4f ||
        fingerprint(image + fromUtf8, image + fromUtf8End) != 0x11f01496) return false;
    if (distance == newDistance) return true;
    DWORD before{}, ignored{};
    if (!VirtualProtect(image + convertCall, 5, PAGE_EXECUTE_READWRITE, &before)) return false;
    std::memcpy(image + convertCall + 1, &newDistance, sizeof newDistance);
    FlushInstructionCache(GetCurrentProcess(), image + convertCall, 5);
    VirtualProtect(image + convertCall, 5, before, &ignored);
    return true;
}
}

#ifdef KOMP_FIXTURE
// The fixture accepts a private copy of the game image only.
extern "C" __declspec(dllexport) bool testCopy(Byte* image) { return install(image); }
#endif

// A lua_CFunction. The number it returns says how many values on top of the stack are its results, and the top value is the
// caller's own argument. So success gives the argument back and failure gives nothing, without a single call into Lua.
extern "C" __declspec(dllexport) int repair(void*) {
    auto image = reinterpret_cast<Byte*>(GetModuleHandleW(nullptr));
    const auto nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(image +
        reinterpret_cast<const IMAGE_DOS_HEADER*>(image)->e_lfanew);
    if (nt->FileHeader.TimeDateStamp != 0xf19077a4 ||
        nt->OptionalHeader.SizeOfImage != 0x9e1e000) return 0;
    return install(image) ? 1 : 0;
}
