// KrinikOblivionAutoConfirmPoison. OBSE64, Steam 1.512.105.0 only.
// The engine's validated path owns the pending dose. Its original callback
// applies it, removes one item, updates the HUD and clears that pending dose.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <array>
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

constexpr U prompt = 0x65f2e70, validDose = 0x65f2f2b, finish = 0x65f317a;
constexpr U commit = 0x6601ea0, readAnswer = 0x6601ed9, originalAnswer = 0x6569a70;
constexpr U directReturn = validDose + 5, selectAnswer = directReturn + 5;

// Relative instructions only. No addresses survive a game restart.
constexpr void relative(Byte* operand, U next, U target) {
    const U distance = target - next;
    for (U i=0; i<4; ++i) operand[i] = static_cast<Byte>(distance >> (8*i));
}
constexpr auto makeRoute() {
    // Replace the beginning of the unused prompt construction block. This
    // path has not allocated its formatting data, so return via the epilogue.
    std::array<Byte,37> code{
        0xe8,0,0,0,0,                       // call commit
        0xe9,0,0,0,0,                       // jmp finish
        0x48,0x8d,0x05,0,0,0,0,             // lea rax, [directReturn]
        0x48,0x39,0x84,0x24,0xc0,0,0,0,     // cmp [rsp+0xc0], rax
        0x0f,0x85,0,0,0,0,                  // jne originalAnswer
        0xb8,2,0,0,0,                       // mov eax, 2
        0xc3                                // ret
    };
    relative(code.data()+1, directReturn, commit);
    relative(code.data()+6, selectAnswer, finish);
    relative(code.data()+13, validDose+17, directReturn);
    relative(code.data()+27, validDose+31, originalAnswer);
    return code;
}
constexpr auto makeCall() {
    std::array<Byte,5> code{0xe8,0,0,0,0};
    relative(code.data()+1, readAnswer+5, selectAnswer);
    return code;
}

U fingerprint(const Byte* first, const Byte* last) {
    U value=2166136261u;
    while (first!=last) value=(value ^ *first++) * 16777619u;
    return value;
}

bool install(Byte* image) {
    // The warning branch shares the callback. Its caller must see the real
    // answer. Only a direct return to our call site selects the success path.
    // commit pushes RDI, reserves 0xb0 bytes, then calls the selector (+8).
    if (fingerprint(image+prompt,image+0x65f31a3)!=0xc51062a5 ||
        fingerprint(image+commit,image+0x6602176)!=0x9b160d4a) return false;
    constexpr auto route=makeRoute();
    constexpr auto call=makeCall();
    constexpr auto width=route.size();
    static_assert(validDose+width <= 0x65f2f56);
    DWORD first{}, second{}, ignored{};
    if (!VirtualProtect(image+validDose,width,PAGE_EXECUTE_READWRITE,&first)) return false;
    if (!VirtualProtect(image+readAnswer,call.size(),PAGE_EXECUTE_READWRITE,&second)) {
        VirtualProtect(image+validDose,width,first,&ignored);
        return false;
    }
    // OBSE calls Load before the player can use inventory. Both ranges were
    // validated and made writable before the first change. No tick or hooks.
    std::memcpy(image+validDose,route.data(),route.size());
    std::memcpy(image+readAnswer,call.data(),call.size());
    FlushInstructionCache(GetCurrentProcess(),image+validDose,width);
    FlushInstructionCache(GetCurrentProcess(),image+readAnswer,call.size());
    VirtualProtect(image+readAnswer,call.size(),second,&ignored);
    VirtualProtect(image+validDose,width,first,&ignored);
    return true;
}
}

#ifdef KOMP_POISON_TEST
// The fixture only accepts a private copy of the two pinned functions.
extern "C" __declspec(dllexport) bool testCopy(Byte* image) { return install(image); }
#endif

extern "C" __declspec(dllexport) const VersionData OBSEPlugin_Version{
    1,1,"KrinikOblivionAutoConfirmPoison","Krinik",2,0,{retail,obse022},0,0,0,{}
};
extern "C" __declspec(dllexport) bool OBSEPlugin_Load(const Runtime* runtime) {
    if (!runtime || runtime->isEditor ||
        (runtime->game!=retail && runtime->game!=obse022)) return false;
    auto image=reinterpret_cast<Byte*>(GetModuleHandleW(nullptr));
    if (!image) return false;
    const auto nt=reinterpret_cast<const IMAGE_NT_HEADERS64*>(image+
        reinterpret_cast<const IMAGE_DOS_HEADER*>(image)->e_lfanew);
    if (nt->FileHeader.TimeDateStamp!=0xf19077a4 ||
        nt->OptionalHeader.SizeOfImage!=0x9e1e000) return false;
    return install(image);
}
