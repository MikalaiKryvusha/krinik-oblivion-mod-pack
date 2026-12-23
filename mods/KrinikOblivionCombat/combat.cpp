// KrinikOblivionCombat: arrows in the head, spells from hiding, and how well the hero hides.
// Each rule changes one number of the game's own calculation, before the game applies its difficulty.
// [NOT-TESTED] in the game as a whole. The arithmetic is compared with the game's code offline: tools/pack050/test_combat.py.
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <unordered_map>
#include "msprsdk_ue.h"
#include "msprsdk_rules.h"
#include "msprsdk_scene.h"
#include "rules.hpp"
#include "build_info.h"

MSPR_MOD_EXPORT const MsprModManifest MsprSdkModManifest = {
    sizeof(MsprModManifest), MSPR_MOD_MANIFEST_MAGIC, MSPR_API_VERSION, MSPR_API_VERSION,
    {1,0,0,KOMP_BUILD}, "krinik.oblivion.combat", "KrinikOblivionCombat", "Krinik",
    0,0,0,0,
    "An arrow in the head deals double damage and stays in it. Spells cast while hidden deal up to three times the damage. "
    "Boots, light and pace decide how well you hide.",
    "", "ue4ss:BowHeadshotDamage;ue4ss:SpellSneak;ue4ss:BetterSneak",
    "Стрела в голову наносит двойной урон и остаётся в ней торчать. Заклинания из укрытия наносят до трёх раз больше урона. "
    "Обувь, свет и шаг решают, насколько хорошо вы прячетесь."
};

namespace {
using Clock = std::chrono::steady_clock;
constexpr uint32_t DESTRUCTION = 22, SNEAK = 31;   // skills as the game numbers its actor values
const MsprSdkApi* sdk;
MsprMod* owner;

// Handler cost, one line a minute per thread that did anything.
struct Costs {
    const char* label;
    unsigned count{};
    double sum{}, worst{};
    Clock::time_point next = Clock::now() + std::chrono::minutes(1);
    void add(Clock::time_point begin) {
        const auto now = Clock::now();
        const double us = std::chrono::duration<double, std::micro>(now - begin).count();
        ++count; sum += us; worst = std::max(worst, us);
        if (now < next) return;
        sdk->logf(owner, "%s count=%u total_us=%.1f max_us=%.1f", label, count, sum, worst);
        count = 0; sum = worst = 0; next = now + std::chrono::minutes(1);
    }
};
Costs hitCost{"hits"}, detectionCost{"detection"}, screenCost{"screen"}, arrowCost{"arrows"};
struct Measure {
    Costs& costs;
    Clock::time_point begin = Clock::now();
    ~Measure() { costs.add(begin); }
};

// ---------------------------------------------------------------- the Unreal thread: settings and the screen

// The numbers of the detection formula that stay the game's. Read once, before the first detection can use them.
combat::Ambient ambient;
combat::Numbers stock;   // what every pair without the hero keeps
std::atomic<bool> ambientReady{false};
bool detectionHooked;

const MsprUStruct* layout(MsprUClass* cls) { return reinterpret_cast<const MsprUStruct*>(cls); }

template <class T, size_t N>
bool readFloats(MsprUObject* from, MsprUClass* cls, const char* const (&names)[N], T& out) {
    static_assert(sizeof(T) == N * sizeof(float));
    auto* to = reinterpret_cast<float*>(&out);
    for (size_t i = 0; i < N; ++i) {
        MsprFProperty* p{};
        if (sdk->ue->findProperty(layout(cls), names[i], &p) != MSPR_OK || !p ||
            sdk->ue->readProperty(from, p, 0, to + i, sizeof(float)) != MSPR_OK) {
            sdk->logf(owner, "setting %s is not readable, detection stays the game's", names[i]);
            return false;
        }
    }
    return true;
}
void readSettings() {
    MsprUClass* cls{};
    MsprUObject* settings{};
    if (sdk->ue->findClass("/Script/UE5AltarPairing.VOblivionInitialSettings", &cls) != MSPR_OK || !cls ||
        !(settings = sdk->ue->defaultObjectOf(cls))) {
        sdk->logf(owner, "VOblivionInitialSettings not found, detection stays the game's");
        return;
    }
    static constexpr const char* AMBIENT[] = {"DefaultNonSneakingSoundMult", "NoviceSneakSoundsMult",
        "ApprenticeSneakSoundsMult", "JourneymanSneakSoundsMult", "ExpertSneakSoundsMult", "MasterSneakSoundsMult",
        "DetectionSneakLightMod", "SneakSwimmingLightMult"};
    static constexpr const char* STOCK[] = {"SneakBaseValue", "SneakBootWeightBase", "SneakBootWeightMult",
        "SneakMaxDistance", "SneakExteriorDistanceMult", "SneakRunningMult", "SneakSkillMult", "SneakSoundLosMult",
        "SneakTargetInCombatBonus", "SneakLightMult", "SneakSleepBonus", "SneakTargetAttackBonus"};
    if (!readFloats(settings, cls, AMBIENT, ambient) || !readFloats(settings, cls, STOCK, stock)) return;
    sdk->logf(owner, "numbers of the game: sound %.2f / %.2f %.2f %.2f %.2f %.2f, light %+.1f, swimming x%.2f, reach %.0f x%.2f",
        ambient.sound[0], ambient.sound[1], ambient.sound[2], ambient.sound[3], ambient.sound[4], ambient.sound[5],
        ambient.lightMod, ambient.swimmingLight, stock.maxDistance, stock.exteriorMult);
    // The handler first, the wider reach second: from here on it holds the pairs without the hero to the old one.
    ambientReady.store(true, std::memory_order_release);
    float reach = stock.maxDistance, outside = stock.exteriorMult;
    for (const auto& row : combat::POSTURES) {
        reach = std::max(reach, row.maxDistance);
        outside = std::max(outside, row.exteriorMult);
    }
    const struct { const char* name; float value; } wider[] = {{STOCK[3], reach}, {STOCK[4], outside}};
    for (const auto& w : wider) {
        MsprFProperty* p{};
        if (sdk->ue->findProperty(layout(cls), w.name, &p) != MSPR_OK || !p ||
            sdk->ue->writeProperty(settings, p, 0, &w.value, sizeof w.value, 0) != MSPR_OK)
            sdk->logf(owner, "%s stays the game's, nobody notices the hero from farther away", w.name);
    }
}

// An object of the HUD. The game keeps one HUD for the whole session, so it is looked up once and again only if lost.
struct HudObject {
    const char* path;
    const char* child;   // a property that has to be filled: a template of the widget has none
    MsprUClass* cls{};
    MsprWeak weak{};
    Clock::time_point retry{};
    MsprUObject* get() {
        if (auto* alive = sdk->ue->weakGet(&weak)) return alive;
        if (Clock::now() < retry) return nullptr;
        retry = Clock::now() + std::chrono::seconds(5);
        if (!cls && (sdk->ue->findClass(path, &cls) != MSPR_OK || !cls)) return nullptr;
        struct Search { HudObject* self; MsprUObject* found; } search{this, nullptr};
        sdk->ue->forEachObject(cls, [](void* user, MsprUObject* object) {
            auto& s = *static_cast<Search*>(user);
            if (sdk->ue->classOf(object) != s.self->cls || object == sdk->ue->defaultObjectOf(s.self->cls)) return 0;
            if (s.self->child && !s.self->field(object)) return 0;
            s.found = object;
            return 1;
        }, &search);
        if (search.found) sdk->ue->weakMake(search.found, &weak);
        return search.found;
    }
    MsprUObject* field(MsprUObject* object) const {
        MsprFProperty* p{};
        MsprUObject* value{};
        if (sdk->ue->findProperty(layout(cls), child, &p) != MSPR_OK || !p) return nullptr;
        return sdk->ue->readProperty(object, p, 0, &value, sizeof value) == MSPR_OK ? value : nullptr;
    }
};
HudObject notices{"/Script/Altar.VHUDSubtitleViewModel", nullptr};
HudObject reticle{"/Game/UI/Modern/HUD/Reticle/WBP_ModernHud_CrosshairSneakEye.WBP_ModernHud_CrosshairSneakEye_C",
                  "Crosshair"};

bool call(MsprUObject* object, const char* name, void* parms, uint32_t size) {
    MsprUFunction* fn{};
    MsprFunctionInfo info{};
    info.size = sizeof info;
    return sdk->ue->findFunction(sdk->ue->classOf(object), name, &fn) == MSPR_OK && fn &&
        sdk->ue->functionInfo(fn, &info) == MSPR_OK && info.parmsSize == size &&
        sdk->ue->callFunction(object, fn, parms, size) == MSPR_OK;
}

// ---------------------------------------------------------------- the Unreal thread: which bone an arrow goes into

// The damage of an arrow comes from one of two places, whichever is first:
//   Unreal sends the hits it sees through 0x48652E0(attacker, target, arrow), on its game thread.
//   The TES side has the arrow in its own physics too and counts a touch itself: 0x6665690(arrow, point, normal, actor).
//   Its body is wider than the mesh, so an arrow that ends a frame just before the skin is counted there first. On
//   22 December 2026 that was one arrow in five.
// Neither knows the bone, and the game's own event with it (VAmmunition:OnBounce) can come after the damage. So the bone
// is looked up before the hit counts: at Unreal's send, or, for a touch of the TES side, by asking Unreal while it waits.
combat::ArrowsInHeads inHeads;
combat::WaitingHits waiting;
using SendArrowHit = void (*)(MsprUObject* attacker, MsprUObject* target, MsprUObject* arrow);
using CountTouch = void (*)(void* arrow, const float* point, const float* normal, void* target);
SendArrowHit sendArrowHit;
CountTouch countTouch;
constexpr uint32_t GAME_BUILD = 0xF19077A4, SEND_ARROW_HIT = 0x48652E0, ARROW_TIME = 0x48345C8,
    COUNT_TOUCH = 0x6665690, PLAYER = 0x941F708, ARROW_SHOOTER = 0x168, ARROW_STATE = 0x150;

// The Unreal bodies of arrows and actors by their TES reference, from the event that pairs the two. Game thread only.
std::unordered_map<const void*, MsprWeak> bodies;
constexpr uint32_t FORM_AMMO = 34;
void paired(void*, const MsprEvent* event) {
    const auto* ref = static_cast<const MsprRefPaired*>(event->data);
    if (!MSPR_REF_HAS(ref, baseType) || !ref->tesRef || !(ref->flags & MSPR_OBJECT_ACTOR || ref->baseType == FORM_AMMO)) return;
    if (ref->phase == MSPR_REF_PAIRED) sdk->ue->weakMake(ref->actor, &bodies[ref->tesRef]);
    else if (ref->phase == MSPR_REF_UNPAIRED) bodies.erase(ref->tesRef);
}
MsprUObject* bodyOf(const void* ref) {
    const auto found = bodies.find(ref);
    return found == bodies.end() ? nullptr : sdk->ue->weakGet(&found->second);
}

MsprUObject* objectIn(MsprUObject* object, const char* name) {
    MsprFProperty* p{};
    MsprUObject* value{};
    if (sdk->ue->findProperty(layout(sdk->ue->classOf(object)), name, &p) != MSPR_OK || !p) return nullptr;
    return sdk->ue->readProperty(object, p, 0, &value, sizeof value) == MSPR_OK ? value : nullptr;
}

// UPrimitiveComponent::K2_LineTraceComponent: the first body of this one mesh on a line, by the name of its bone.
struct LineTrace {
    MsprUFunction* fn{};
    uint32_t size{}, result{};
    int32_t start{}, end{}, bone{};
    bool tried{};
    bool find() {
        if (tried) return fn != nullptr;
        tried = true;
        MsprUClass* cls{};
        MsprUFunction* found{};
        MsprFunctionInfo info{};
        info.size = sizeof info;
        if (sdk->ue->findClass("/Script/Engine.PrimitiveComponent", &cls) != MSPR_OK || !cls ||
            sdk->ue->findFunction(cls, "K2_LineTraceComponent", &found) != MSPR_OK || !found ||
            sdk->ue->functionInfo(found, &info) != MSPR_OK) return false;
        const struct { const char* name; int32_t* offset; int32_t bytes; } wanted[] = {
            {"TraceStart", &start, sizeof(MsprVec3)}, {"TraceEnd", &end, sizeof(MsprVec3)}, {"BoneName", &bone, sizeof(MsprFName)}};
        for (const auto& w : wanted) {
            MsprFProperty* p{};
            MsprPropertyInfo about{};
            about.size = sizeof about;
            if (sdk->ue->findProperty(reinterpret_cast<const MsprUStruct*>(found), w.name, &p) != MSPR_OK || !p ||
                sdk->ue->propertyInfo(p, &about) != MSPR_OK || about.elementSize != w.bytes) return false;
            *w.offset = about.offset;
        }
        size = info.parmsSize;
        result = info.returnValueOffset;
        if (size > sizeof(Parms) || result >= size) return false;
        fn = found;
        return true;
    }
    using Parms = uint8_t[1024];
    bool bone_on(MsprUObject* mesh, const MsprVec3& from, const MsprVec3& to, char (&name)[64]) {
        alignas(16) Parms parms{};
        std::memcpy(parms + start, &from, sizeof from);
        std::memcpy(parms + end, &to, sizeof to);
        MsprFName found{};
        if (sdk->ue->callFunction(mesh, fn, parms, size) != MSPR_OK || !(parms[result] & 1)) return false;
        std::memcpy(&found, parms + bone, sizeof found);
        return sdk->ue->nameToUtf8(found, name, sizeof name, nullptr) == MSPR_OK;
    }
} lineTrace;

// The bone on the arrow's way through the target, "" when the line passes the body by.
bool boneAhead(MsprUObject* attacker, MsprUObject* target, MsprUObject* arrow, char (&name)[64]) {
    MsprUObject* mesh = target ? objectIn(target, "MainSkeletalMeshComponent") : nullptr;
    if (!mesh && target) mesh = objectIn(target, "Mesh");
    if (!mesh || !lineTrace.find()) return false;
    MsprVec3 at[2]{}, way{};
    if (!arrow) {
        // At arm's length the TES side counts the shot before the arrow has a body: it goes where the hero looks.
        MsprCamera eye{};
        eye.size = sizeof eye;
        if (sdk->scene->camera(&eye) != MSPR_OK) return false;
        at[0] = eye.location;
        way = eye.forward;
    } else {
        MsprUObject* const both[] = {arrow, attacker};
        uint8_t got[2]{};
        if (sdk->scene->locations(both, attacker ? 2 : 1, at, got) != MSPR_OK || !got[0]) return false;
        if (!call(arrow, "GetVelocity", &way, sizeof way) || !(way.x * way.x + way.y * way.y + way.z * way.z > 1)) {
            // An arrow in its first frame has no speed yet: it flies from the one who shot it.
            if (!got[1]) return false;
            way = {at[0].x - at[1].x, at[0].y - at[1].y, at[0].z - at[1].z};
        }
    }
    const double length = std::sqrt(way.x * way.x + way.y * way.y + way.z * way.z);
    if (!(length > .5)) return false;
    // An arrow makes 50 m a second, 80 cm in a slow frame. The box may touch before the body or report after it.
    const double reach = 300 / length;
    const MsprVec3 from{at[0].x - way.x * reach, at[0].y - way.y * reach, at[0].z - way.z * reach},
        to{at[0].x + way.x * reach, at[0].y + way.y * reach, at[0].z + way.z * reach};
    name[0] = 0;
    lineTrace.bone_on(mesh, from, to, name);
    return true;
}

void onArrowSent(MsprUObject* attacker, MsprUObject* target, MsprUObject* arrow) {
    MsprSceneActor shooter{};
    if (attacker && target && arrow && sdk->scene->actorOf(attacker, &shooter) == MSPR_OK && (shooter.flags & MSPR_ACTOR_PLAYER)) {
        Measure measure{arrowCost};
        MsprSceneObject shot{};
        shot.size = sizeof shot;
        char bone[64]{};
        if (sdk->scene->objectOf(arrow, &shot) != MSPR_OK || !shot.tesRef) sdk->logf(owner, "an arrow without its reference");
        else if (!boneAhead(attacker, target, arrow, bone)) sdk->logf(owner, "the bone of this arrow is not known");
        else {
            inHeads.sent(shot.tesRef, combat::isHead(bone));
            sdk->logf(owner, "arrow into «%s»", bone);
        }
        // This hit is on its way now, the same arrow's touch must not count as well.
        if (shot.tesRef && waiting.drop(shot.tesRef)) sdk->logf(owner, "its touch waited and is dropped");
    }
    sendArrowHit(attacker, target, arrow);
}

// Unreal's game thread, a moment after the TES side has asked.
void nameBone(void* place) {
    auto& p = *static_cast<combat::WaitingHits::Place*>(place);
    if (!combat::WaitingHits::asked(p)) return;   // dropped meanwhile
    Measure measure{arrowCost};
    auto* arrow = bodyOf(p.touch.arrow);
    char bone[64]{};
    const bool known = boneAhead(bodyOf(p.touch.shooter), bodyOf(p.touch.target), arrow, bone);
    inHeads.sent(p.touch.arrow, known && combat::isHead(bone));
    sdk->logf(owner, known ? "arrow into «%s», touched on the TES side first%s" : "a touch without a bone%s%s", bone,
        arrow ? "" : ", the arrow has no body yet");
    combat::WaitingHits::answer(p);
}

// ---------------------------------------------------------------- the TES thread: a touch waits for its bone

template <class T>
T& at(void* object, uint32_t offset) { return *reinterpret_cast<T*>(static_cast<char*>(object) + offset); }
double milliseconds(int64_t since) { return double(Clock::now().time_since_epoch().count() - since) * 1000.0 * Clock::period::num / Clock::period::den; }

void onTouch(void* arrow, const float* point, const float* normal, void* target) {
    void* const hero = *reinterpret_cast<void**>(sdk->gameBase + PLAYER);
    if (arrow && target && hero && at<void*>(arrow, ARROW_SHOOTER) == hero) {
        // The arrow stays in flight while it waits, so the physics can report it again: the first touch counts.
        if (waiting.waits(arrow)) return;
        combat::Touch touch{arrow, target, hero, {point[0], point[1], point[2]}, {normal[0], normal[1], normal[2]},
            Clock::now().time_since_epoch().count()};
        if (auto* place = waiting.put(touch)) {
            if (sdk->ue->runOnGameThread(nameBone, place) == MSPR_OK) return;
            combat::WaitingHits::answer(*place);   // nobody will: it counts at the next tick as in the game
            return;
        }
        sdk->logf(owner, "too many touches at once, this one counts without its bone");
    }
    countTouch(arrow, point, normal, target);
}
void countWaiting(void*, const MsprEvent*) {
    waiting.release([](const combat::Touch& t) {
        const auto state = at<uint32_t>(t.arrow, ARROW_STATE);   // 0 in flight, 1 stuck, 3 done with
        sdk->logf(owner, "the touch counts after %.1f ms, arrow state %u", milliseconds(t.since), state);
        if (state <= 1) countTouch(t.arrow, t.point, t.normal, t.target);
    });
}

bool watchArrows() {
    // The whole start of the function: it shows where the game keeps the pair of an arrow, and no other build has it.
    static constexpr uint8_t STOCK[62] = {0x48,0x89,0x5c,0x24,0x08,0x48,0x89,0x6c,0x24,0x10,0x48,0x89,0x74,0x24,0x18,0x48,
        0x89,0x7c,0x24,0x20,0x41,0x54,0x41,0x56,0x41,0x57,0x48,0x83,0xec,0x40,0x48,0x8b,0x81,0xb8,0x07,0x00,0x00,0x4d,0x8b,
        0xc8,0x0f,0x29,0x74,0x24,0x30,0x48,0x8b,0xd9,0x48,0x8b,0xa8,0x20,0x01,0x00,0x00,0x48,0x8b,0x82,0xb8,0x07,0x00,0x00
        };
    static constexpr uint8_t LENGTHS[] = {5, 5, 5, 5, 2, 2, 2, 4, 7, 3, 5, 3, 7, 7};
    static constexpr uint8_t TOUCH[27] = {0x40,0x55,0x53,0x56,0x41,0x54,0x41,0x55,0x41,0x56,0x41,0x57,0x48,0x8d,0xac,0x24,
        0x70,0xfe,0xff,0xff,0x48,0x81,0xec,0x90,0x02,0x00,0x00};
    static constexpr uint8_t TOUCH_LENGTHS[] = {2, 1, 1, 2, 2, 2, 2, 8, 7};
    const auto place = [](const char* name, uint32_t target, void* detour, void* original, const auto& stock, const auto& lengths) {
        MsprHookSpec spec{sizeof spec};
        spec.name = name;
        spec.target = reinterpret_cast<void*>(sdk->gameBase + target);
        spec.detour = detour;
        spec.original = static_cast<void**>(original);
        spec.expected = stock;
        spec.expectedSize = sizeof stock;
        spec.lengths = lengths;
        spec.lengthCount = sizeof lengths;
        return spec;
    };
    const MsprHookSpec specs[] = {
        place("an arrow's hit sent", SEND_ARROW_HIT, reinterpret_cast<void*>(&onArrowSent), &sendArrowHit, STOCK, LENGTHS),
        place("an arrow's touch", COUNT_TOUCH, reinterpret_cast<void*>(&onTouch), &countTouch, TOUCH, TOUCH_LENGTHS)};
    // All or nothing: with one of the two alone a headshot would double only sometimes.
    static MsprSubscription *pairs, *ticks;
    MsprHook* hooks[2]{};
    auto status = sdk->subscribe(MSPR_EVENT_REF_PAIRED, paired, nullptr, &pairs);
    if (status == MSPR_OK) status = sdk->subscribe(MSPR_EVENT_TES_TICK, countWaiting, nullptr, &ticks);
    for (int i = 0; i < 2 && status == MSPR_OK; ++i) status = sdk->hookCreate(&specs[i], &hooks[i]);
    if (status == MSPR_OK) status = sdk->hookInstall(hooks, 2);
    if (status != MSPR_OK) sdk->logf(owner, "headshots: the game's own numbers stay, %s", sdk->statusName(status));
    return status == MSPR_OK;
}

// VAmmunition:OnBounce gives an arrow the time it stays in what it hit. In a person it asks whether the bone's name has
// «head» in it and then takes 0 seconds, so the arrow is gone at once. With this jump the head gets the time of the body.
void keepArrowsInHeads() {
    static constexpr uint8_t STOCK[] = {0x40,0x84,0xff, 0x74,0x05, 0x0f,0x57,0xf6, 0xeb,0x08, 0xf3,0x0f,0x10,0xb6,0x14,0x02,0x00,0x00};
    auto* at = reinterpret_cast<uint8_t*>(sdk->gameBase + ARROW_TIME);
    DWORD old{};
    if (std::memcmp(at, STOCK, sizeof STOCK) || !VirtualProtect(at + 3, 1, PAGE_EXECUTE_READWRITE, &old)) {
        sdk->logf(owner, "arrows disappear from heads as in the game: its code is another one");
        return;
    }
    at[3] = 0xEB;   // je -> jmp
    VirtualProtect(at + 3, 1, old, &old);
    FlushInstructionCache(GetCurrentProcess(), at + 3, 1);
}

// ---------------------------------------------------------------- the Unreal thread: what the player reads

// The game's line «Sneak attack for {MultiplierValue}x damage!» in the player's language, with a spell's multiplier.
void announceSpell(void* hundredths) {
    Measure measure{screenCost};
    char text[512]{};
    if (sdk->ue->textFromKey("LOC_ME_SneakDamageMultiplier", text, sizeof text, nullptr) != MSPR_OK) return;
    std::string line = text;
    const std::string slot = "{MultiplierValue}";
    const auto at = line.find(slot);
    auto* model = notices.get();
    if (at == std::string::npos || !model) {
        sdk->logf(owner, "no place for the spell's line: text «%s», view model %d", text, model != nullptr);
        return;
    }
    char number[16];
    std::snprintf(number, sizeof number, "%g", double(reinterpret_cast<uintptr_t>(hundredths)) / 100.0);
    const char* language = "";
    if (sdk->ue->gameLanguage(&language) == MSPR_OK && !std::string(language).compare(0, 2, "ru"))
        for (char* c = number; *c; ++c) if (*c == '.') *c = ',';
    line.replace(at, slot.size(), number);
    // LegacyNotificationProperties of 1.512.105.0. call() refuses another size.
    struct { MsprFText text; float seconds; uint32_t pad; MsprUObject* icon; uint8_t quest, tail[7]; } notice{};
    if (sdk->ue->textFromUtf8(line.c_str(), &notice.text) != MSPR_OK) return;
    notice.seconds = 2.0f;
    if (!call(model, "AddNotification", &notice, sizeof notice)) sdk->logf(owner, "AddNotification refused");
    sdk->ue->textRelease(&notice.text);
}

// The crosshair turns red for a quarter of a second. One frame handler, only while it is red.
struct Color { float r, g, b, a; };
constexpr Color RED{1, 0, 0, 1}, WHITE{1, 1, 1, 1};
MsprSubscription* frames;
Clock::time_point redUntil;
bool paint(const Color& color) {
    auto* widget = reticle.get();
    auto* image = widget ? reticle.field(widget) : nullptr;
    Color parms = color;
    return image && call(image, "SetColorAndOpacity", &parms, sizeof parms);
}
void frame(void*, const MsprEvent*) {
    if (Clock::now() < redUntil) return;
    paint(WHITE);
    if (frames && sdk->unsubscribe(frames) == MSPR_OK) frames = nullptr;
}
void flash(void*) {
    Measure measure{screenCost};
    if (!paint(RED)) { sdk->logf(owner, "the crosshair is not there"); return; }
    redUntil = Clock::now() + std::chrono::milliseconds(250);
    if (!frames && sdk->subscribe(MSPR_EVENT_GAME_FRAME, frame, nullptr, &frames) != MSPR_OK) paint(WHITE);
}

void world(void*, const MsprEvent* event) {
    const auto* change = static_cast<const MsprWorldChange*>(event->data);
    if (change && change->phase == MSPR_WORLD_LEFT) waiting.drop(nullptr);   // its arrows go with it
    if (!change || change->phase != MSPR_WORLD_READY) return;
    if (detectionHooked && !ambientReady.load(std::memory_order_relaxed)) readSettings();
    notices.get();   // found behind the loading screen, not in the middle of a fight
    reticle.get();
}

// ---------------------------------------------------------------- the TES thread: the rules

template <class T>
T* as(MsprRuleCall* call) { return reinterpret_cast<T*>(call); }

float skill(void* actor, uint32_t code) {
    MsprActorValue value{};
    value.size = sizeof value;
    return sdk->rules->actorValue(actor, code, &value) == MSPR_OK ? value.current : 0.0f;
}

void onDamage(void*, MsprRuleCall* call) {
    if (!MSPR_RULE_HAS(call, MsprRuleHit, shotFlags)) return;
    auto& hit = *as<MsprRuleHit>(call);
    if (hit.kind != MSPR_HIT_BOW) return;
    // One answer for all damage calls of a hit, its reflected share too.
    static uint64_t last{};
    static bool head{};
    if (hit.hitId != last || !last) {
        last = hit.hitId;
        head = inHeads.take(hit.arrow);
    }
    if (!head || !(hit.damage > 0)) return;
    Measure measure{hitCost};
    const float before = hit.damage;
    hit.damage *= combat::HEADSHOT;
    sdk->ue->runOnGameThread(flash, nullptr);
    sdk->logf(owner, "headshot %.2f -> %.2f sneak x%.2f", before, hit.damage, hit.sneakMult);
}

// Unreal looks the multiplier up at the impact by the weapon in the hand. When that is no longer the bow, the game
// takes the shot as a sneak attack and multiplies it by 1. The skill's own number comes from the game's settings.
void onSneakAttack(void*, MsprRuleCall* call) {
    if (!MSPR_RULE_HAS(call, MsprRuleHit, sneakMult)) return;
    auto& hit = *as<MsprRuleHit>(call);
    if (hit.kind != MSPR_HIT_BOW) return;
    Measure measure{hitCost};
    const float before = hit.sneakMult;
    if (before <= 1.0f) {
        static constexpr const char* NAMES[] = {"fPerkSneakAttackMarksmanNoviceMult",
            "fPerkSneakAttackMarksmanApprenticeMult", "fPerkSneakAttackMarksmanJourneymanMult",
            "fPerkSneakAttackMarksmanExpertMult", "fPerkSneakAttackMarksmanMasterMult"};
        MsprGameSetting setting{};
        setting.size = sizeof setting;
        if (sdk->rules->gameSetting(NAMES[combat::rankOf(skill(hit.attacker, SNEAK))], &setting) == MSPR_OK &&
            setting.type == MSPR_GMST_FLOAT && setting.f > before) hit.sneakMult = setting.f;
    }
    sdk->logf(owner, "sneak shot x%.2f -> x%.2f", before, hit.sneakMult);
}

constexpr uint32_t code(const char (&name)[5]) {
    return uint32_t(uint8_t(name[0])) | uint32_t(uint8_t(name[1])) << 8 | uint32_t(uint8_t(name[2])) << 16 |
        uint32_t(uint8_t(name[3])) << 24;
}
bool takesHealth(uint32_t effect) {
    return effect == code("FIDG") || effect == code("FRDG") || effect == code("SHDG") || effect == code("DGHE") ||
        effect == code("ABHE");
}
bool isSpell(const MsprRuleEffect& e) {
    if (e.itemType == MSPR_MAGIC_SPELL || e.itemType == MSPR_MAGIC_POWER || e.itemType == MSPR_MAGIC_LESSER_POWER)
        return true;
    // A staff or a scroll sends its enchantment as a projectile. The enchantment of a striking weapon has none.
    return e.itemType == MSPR_MAGIC_ENCHANTMENT && (e.shotFlags & MSPR_SHOT_SPELL);
}
void onEffect(void*, MsprRuleCall* call) {
    if (!MSPR_RULE_HAS(call, MsprRuleEffect, shotFlags)) return;
    auto& e = *as<MsprRuleEffect>(call);
    if (!takesHealth(e.code) || !e.caster || !e.target || e.target == e.caster || !(e.magnitude > 0) ||
        (e.effectFlags & (MSPR_EFFECT_REFLECTED | MSPR_EFFECT_GAME_PERK)) || !isSpell(e)) return;
    Measure measure{hitCost};
    // One decision for all effects of a cast on this target: the first one may already have alarmed it.
    static uint64_t cast{};
    static float multiplier{1};
    if (e.castId != cast || !cast) {
        cast = e.castId;
        MsprActorState state{};
        state.size = sizeof state;
        const bool known = sdk->rules->actorState(e.caster, e.target, &state) == MSPR_OK;
        const bool hidden = known && state.sneaking && state.seen == 0;
        const float destruction = skill(e.caster, DESTRUCTION), sneak = skill(e.caster, SNEAK);
        multiplier = hidden ? combat::spellMultiplier(destruction, sneak) : 1.0f;
        sdk->logf(owner, "spell %08X on a target: sneaking %u seen %u Destruction %.0f Sneak %.0f -> x%.2f",
            e.itemFormId, state.sneaking, state.seen, destruction, sneak, multiplier);
        // An area spell reaches many targets at once: one line for them.
        static Clock::time_point quiet{};
        if (multiplier > 1 && Clock::now() >= quiet) {
            quiet = Clock::now() + std::chrono::milliseconds(500);
            sdk->ue->runOnGameThread(announceSpell, reinterpret_cast<void*>(uintptr_t(multiplier * 100 + 0.5f)));
        }
    }
    e.magnitude *= multiplier;
}

// One observer looks for one target. Everything the formula takes is in the call, so nothing is kept between calls.
void onDetection(void*, MsprRuleCall* call) {
    if (!MSPR_RULE_HAS(call, MsprRuleDetection, boots) || !ambientReady.load(std::memory_order_acquire)) return;
    auto& d = *as<MsprRuleDetection>(call);
    if (d.detectFlags & MSPR_DETECT_UNSEEN) return;
    Measure measure{detectionCost};
    const auto is = [&](uint32_t flag) { return int((d.detectFlags & flag) != 0); };
    const combat::Pair pair{d.distance, d.observerSneak, d.targetSneak, d.lightValue, d.chameleon, d.blindness, d.boots,
        d.visibility != 0, is(MSPR_DETECT_MOVING), is(MSPR_DETECT_SNEAKING), is(MSPR_DETECT_RUNNING),
        is(MSPR_DETECT_IN_COMBAT), is(MSPR_DETECT_ATTACK), is(MSPR_DETECT_UNDERWATER), is(MSPR_DETECT_SLEEPING),
        is(MSPR_DETECT_OUTSIDE)};
    const bool loop = is(MSPR_DETECT_FRESH);
    if (!(call->who & MSPR_RULE_WHO_TARGET)) {
        d.level = combat::noticed(stock, ambient, pair, loop);
        return;
    }
    // In a fight the game tells its formula that nobody sneaks. The hero's boots and pose are still his own.
    bool crouched = pair.sneaking;
    if (pair.inCombat && !crouched) {
        MsprActorState state{};
        state.size = sizeof state;
        crouched = sdk->rules->actorState(d.target, nullptr, &state) == MSPR_OK && state.sneaking;
    }
    d.level = combat::noticed(combat::posture(crouched, !pair.running), ambient, pair, loop);
}
}  // namespace

MSPR_MOD_EXPORT int MsprSdkModInit(const MsprSdkApi* api, MsprMod* self) {
    if (!MSPR_API_COMPATIBLE(api) || !MSPR_RULES_HAS(api->rules, actorValue) || !MSPR_SCENE_HAS(api->scene, locations)) return 1;
    sdk = api;
    owner = self;
    // Two places are taken by their address, so only on the build they were read from.
    if (api->gameTimeDateStamp != GAME_BUILD) api->logf(self, "headshots: another build of the game, its own numbers stay");
    else if (watchArrows()) keepArrowsInHeads();
    static MsprSubscription* worlds;
    if (api->subscribe(MSPR_EVENT_WORLD, world, nullptr, &worlds) != MSPR_OK) return 1;
    // Each rule stands on its own: one place the game or another program refuses does not take the others along.
    const struct { uint32_t point, side; MsprRuleHandler handler; const char* name; } rules[] = {
        {MSPR_RULE_DAMAGE, MSPR_RULE_PLAYER_ACTOR, onDamage, "headshots"},
        {MSPR_RULE_SNEAK_ATTACK, MSPR_RULE_PLAYER_ACTOR, onSneakAttack, "sneak shots"},
        {MSPR_RULE_EFFECT, MSPR_RULE_PLAYER_ACTOR, onEffect, "hidden spells"},
        {MSPR_RULE_DETECTION, 0, onDetection, "detection"},
    };
    for (const auto& rule : rules) {
        MsprRuleHook* hook{};
        const auto status = api->rules->hook(rule.point, MSPR_RULE_BEFORE | rule.side, rule.handler, nullptr, &hook);
        if (status != MSPR_OK) api->logf(self, "%s: the game's own numbers stay, %s", rule.name, api->statusName(status));
        else if (rule.handler == onDetection) detectionHooked = true;
    }
    api->logf(self, "KrinikOblivionCombat 1.0.0 build %u %s API=%u", unsigned(KOMP_BUILD), KOMP_TIME, api->version);
    return 0;
}
