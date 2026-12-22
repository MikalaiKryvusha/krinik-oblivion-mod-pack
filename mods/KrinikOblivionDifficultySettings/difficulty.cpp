// KrinikOblivionDifficultySettings. One smooth difficulty slider, as in the game of 2006.
// [NOT-TESTED] Live acceptance: KUMM testcases/TC_komp_difficulty191.md
//
// How the game works (Steam 1.512.105.0, read from the executable, KUMM bug 191):
//   - The menu calls SetDamageDealtDifficultyValue with the chosen number, 0 to 5. The hero keeps it at +0xA54.
//   - The damage code cuts the number to a step and takes t of that step from two tables of six floats, one for the
//     damage the hero deals and one for the damage the hero takes. t >= 0 means a factor of 1 + t, t < 0 means
//     1 / (1 + |t|). Damage to the hero is multiplied by it, damage of the hero is divided by it.
//   - The tables are filled from twelve game settings at the first hit and are only read afterwards.
//
// So one value of t in every cell makes all steps equal, and the slider needs no hook in the damage code. The settings
// count until the first hit, the tables after it, therefore both are written. This happens when the setting changes.
#include <cmath>
#include <cstdint>
#include <cstring>
#include <initializer_list>
#include "msprsdk.h"
#include "msprsdk_rules.h"
#include "build_info.h"

MSPR_MOD_EXPORT const MsprModManifest MsprSdkModManifest = {
    sizeof(MsprModManifest), MSPR_MOD_MANIFEST_MAGIC, MSPR_API_VERSION, MSPR_API_VERSION,
    {1,0,0,KOMP_BUILD}, "krinik.oblivion.difficultysettings", "KrinikOblivionDifficultySettings", "Krinik",
    0,0,0,0,
    "One smooth difficulty slider changes the damage you deal and the damage you take.",
    "", "",
    "Одна плавная шкала сложности меняет урон, который наносит герой, и урон, который он получает."
};

namespace {
constexpr uint32_t exeStamp = 0xf19077a4, exeSize = 0x9e1e000;
constexpr uint32_t setDealt = 0x6571280, player = 0x941f708, dealtField = 0xa54;
constexpr uint32_t tables[2] = {0x941f5e0, 0x941f600};
constexpr int steps = 6;

// Where the six stored steps of the game stand on the slider, so the choice of an existing save stays.
constexpr float places[steps] = {-100.f, -50.f, 0.f, 30.f, 50.f, 100.f};
const char* const names[steps] = {"Novice", "Apprentice", "Adept", "Journeyman", "Expert", "Master"};

// The code this mod relies on, with its checksums from build.py.
struct Part { uint32_t begin, end, sum; };
constexpr Part parts[] = {KOMP_PARTS};

const MsprSdkApi* sdk;
MsprMod* owner;
void (*original)(void*, float);

uint32_t checksum(const uint8_t* first, const uint8_t* last) {
    uint32_t sum = 2166136261u;
    while (first != last) sum = (sum ^ *first++) * 16777619u;
    return sum;
}

bool known(const uint8_t* image) {
    for (const auto& part : parts)
        if (checksum(image + part.begin, image + part.end) != part.sum) return false;
    return true;
}

// The stored setting runs from 0 to 5 through the places of the steps, straight lines between them.
float place(float setting) {
    if (!(setting > 0.f)) return places[0];   // also a value that is no number
    if (setting >= steps - 1) return places[steps - 1];
    const int step = static_cast<int>(setting);
    return places[step] + (places[step + 1] - places[step]) * (setting - step);
}

// The scale is Nikolai's, 22 December 2026: every 50 marks double the damage, 2 at 50 and 4 at 100, to the right for the
// damage the hero takes, to the left for the damage he deals. The game wants t: a factor of 1 + t above zero, 1 / (1 - t) below.
float curve(float setting) {
    const float d = place(setting);
    return std::copysign(std::exp2(std::fabs(d) / 50.f) - 1.f, d);
}

void fill(uint8_t* image, float t) {
    for (const auto table : tables)
        for (int i = 0; i < steps; ++i) reinterpret_cast<volatile float*>(image + table)[i] = t;
}

void apply(float setting) {
    const float t = curve(setting);
    MsprGameSetting value{};
    value.size = sizeof value;
    value.type = MSPR_GMST_FLOAT;
    value.f = t;
    char name[64];
    for (const auto side : {"fDifficultyDamageDealtMultiplier", "fDifficultyDamageTakenMultiplier"})
        for (const auto step : names) {
            strcpy_s(name, side);
            strcat_s(name, step);
            const auto status = sdk->rules->setGameSetting(name, &value);
            if (status != MSPR_OK) sdk->logf(owner, "%s was not written: %s", name, sdk->statusName(status));
        }
    fill(reinterpret_cast<uint8_t*>(sdk->gameBase), t);
    const float factor = 1.f + std::fabs(t);
    sdk->logf(owner, "setting %.2f, t %.2f: the hero deals x%.3f and takes x%.3f", setting, t,
              t < 0 ? factor : 1.f / factor, t < 0 ? 1.f / factor : factor);
}

void onSetDealt(void* menu, float setting) {
    original(menu, setting);
    apply(setting);
}
} // namespace

#ifdef KOMP_TEST
extern "C" __declspec(dllexport) float testCurve(float setting) { return curve(setting); }
extern "C" __declspec(dllexport) bool testKnown(const uint8_t* image) { return known(image); }
extern "C" __declspec(dllexport) void testFill(uint8_t* image, float setting) { fill(image, curve(setting)); }
#endif

MSPR_MOD_EXPORT int MsprSdkModInit(const MsprSdkApi* api, MsprMod* self) {
    if (!MSPR_API_COMPATIBLE(api) || !MSPR_RULES_HAS(api->rules, setGameSetting)) return 1;
    sdk = api;
    owner = self;
    auto image = reinterpret_cast<uint8_t*>(api->gameBase);
    if (api->gameTimeDateStamp != exeStamp || api->gameSizeOfImage != exeSize || !known(image)) {
        api->logf(self, "unknown game code, the difficulty stays as the game has it");
        return 1;
    }
    static constexpr uint8_t expected[] = {0x48,0x83,0xec,0x38, 0x0f,0x29,0x74,0x24,0x20, 0x0f,0x28,0xf1,
                                           0x48,0x8d,0x0d,0x25,0x3b,0x0a,0x02};
    MsprHookSpec spec{};
    spec.size = sizeof spec;
    spec.flags = MSPR_HOOK_RELOCATE | MSPR_HOOK_CHAIN;
    spec.name = "SetDamageDealtDifficultyValue";
    spec.target = image + setDealt;
    spec.detour = reinterpret_cast<void*>(&onSetDealt);
    spec.original = reinterpret_cast<void**>(&original);
    spec.expected = expected;
    spec.expectedSize = sizeof expected;
    MsprHook* hook = nullptr;
    auto status = api->hookCreate(&spec, &hook);
    if (status == MSPR_OK) status = api->hookInstall(&hook, 1);
    if (status != MSPR_OK) {
        api->logf(self, "no hook on the difficulty setting: %s", api->statusName(status));
        return 1;
    }
    // Normally the menu sets the value after this mod is loaded. If a hero is already there, take his value.
    if (const auto hero = *reinterpret_cast<uint8_t* const*>(image + player))
        apply(*reinterpret_cast<const float*>(hero + dealtField));
    api->logf(self, "KrinikOblivionDifficultySettings 1.0.0 build %u %s API=%u", unsigned(KOMP_BUILD), KOMP_TIME, api->version);
    return 0;
}
