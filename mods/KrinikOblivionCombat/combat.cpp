// KrinikOblivionCombat: an arrow in the head deals double damage and stays in it. A quick key puts the worn weapon away.
// The rule changes one number of the game's own calculation, before the game applies its difficulty.
// Everything about hiding is in KrinikOblivionStealth, each of the two works without the other.
#include "krinik_mspr.hpp"
#include <unordered_map>
#include "msprsdk_scene.h"
#include "rules.hpp"

#include "krinik_manifest.hpp"
KRINIK_MANIFEST("krinik.oblivion.combat", "KrinikOblivionCombat", 1, 0, 0, Gameplay,
    "An arrow in the head deals double damage and stays in it. Pressing the quick key of your weapon again puts it away and draws it.",
    "", "ue4ss:BowHeadshotDamage",
    "Стрела в голову наносит двойной урон и остаётся в ней торчать. Повторное нажатие быстрой клавиши убирает оружие на место и снова достаёт его.");

namespace {
Costs hitCost{"hits"}, screenCost{"screen"}, arrowCost{"arrows"};
HudObject reticle{"/Game/UI/Modern/HUD/Reticle/WBP_ModernHud_CrosshairSneakEye.WBP_ModernHud_CrosshairSneakEye_C",
                  "Crosshair"};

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
constexpr uint32_t SEND_ARROW_HIT = 0x48652E0, ARROW_TIME = 0x48345C8,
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
    const MsprHookSpec specs[] = {
        place("an arrow's hit sent", SEND_ARROW_HIT, reinterpret_cast<void*>(&onArrowSent), &sendArrowHit, STOCK, LENGTHS),
        place("an arrow's touch", COUNT_TOUCH, reinterpret_cast<void*>(&onTouch), &countTouch, TOUCH, TOUCH_LENGTHS)};
    // All or nothing: with one of the two alone a headshot would double only sometimes.
    MsprSubscription *pairs{}, *ticks{};
    MsprHook* hooks[2]{};
    auto status = sdk->subscribe(MSPR_EVENT_REF_PAIRED, paired, nullptr, &pairs);
    if (status == MSPR_OK) status = sdk->subscribe(MSPR_EVENT_TES_TICK, countWaiting, nullptr, &ticks);
    for (int i = 0; i < 2 && status == MSPR_OK; ++i) status = sdk->hookCreate(&specs[i], &hooks[i]);
    if (status == MSPR_OK) status = sdk->hookInstall(hooks, 2);
    if (status == MSPR_OK) return true;
    // Installation is atomic. Only created handles and successful subscriptions remain.
    for (auto* hook : hooks) if (hook) {
        const auto rc = sdk->hookRelease(hook);
        if (rc != MSPR_OK) sdk->logf(owner, "arrows hookRelease status=%d", int(rc));
    }
    for (auto* sub : {ticks, pairs}) if (sub) {
        const auto rc = sdk->unsubscribe(sub);
        if (rc != MSPR_OK) sdk->logf(owner, "arrows unsubscribe %s status=%d",
                                     sub == ticks ? "TES_TICK" : "REF_PAIRED", int(rc));
    }
    sdk->logf(owner, "headshots: the game's own numbers stay, %s status=%d", sdk->statusName(status), int(status));
    return false;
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

// ---------------------------------------------------------------- the Unreal thread: what the player sees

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

// ---------------------------------------------------------------- a quick key on the weapon the hero wears

// The game takes such a weapon off, so it vanishes from the hand. Here it goes to its place and comes back, by the two
// functions of the player's own key for that (KUMM bug 206). [NOT-TESTED] in the game.
// The TES thread. For a worn thing the quick key says «off» through 0x6726E60(form, used, on) and right behind it takes the
// thing off, 0x65CBD90. Nobody else says that a used key takes something off, so the word marks the weapon that stays.
constexpr uint32_t SAY_KEY = 0x6726E60, TAKE_OFF = 0x65CBD90, FORM_KIND = 0x8, FORM_WEAPON = 0x21;
using SayKey = void (*)(void* form, bool used, bool on);
using TakeOff = bool (*)(void* actor, void* form, int count, void* data, bool, bool, bool);
SayKey sayKey;
TakeOff takeOff;
void* staysOn;

// Unreal's game thread. Whether a weapon is in the hand is its business alone, the TES side only hears of it.
Costs keyCost{"weapon keys"};
// Four frame callbacks per press. Include early exits and the eventual release.
Costs keyFrameCost{"weapon key frames"};
MsprWeak player;
MsprUObject* controller() {
    if (auto* alive = sdk->ue->weakGet(&player)) return alive;
    MsprUClass* cls{};
    if (sdk->ue->findClass("/Script/Altar.VEnhancedAltarPlayerController", &cls) != MSPR_OK || !cls) return nullptr;
    MsprUObject* found{};
    sdk->ue->forEachObject(cls, [](void* user, MsprUObject* object) {
        if (object == sdk->ue->defaultObjectOf(sdk->ue->classOf(object))) return 0;
        *static_cast<MsprUObject**>(user) = object;
        return 1;
    }, &found);
    if (found) sdk->ue->weakMake(found, &player);
    return found;
}
// The key has two listeners and exactly one of them acts, as the game has given the control to Unreal or to the TES side.
void tell(MsprUObject* pc, const char* one, const char* other) {
    for (const char* name : {one, other})
        if (!call(pc, name, nullptr, 0)) sdk->logf(owner, "%s was not called", name);
}
// A press and a release in the same frame cancel each other, so the key stays down for some frames, as under a finger.
constexpr int FRAMES_DOWN = 4;
int framesLeft;
MsprSubscription* finger;
void letGo(void*, const MsprEvent*) {
    Measure timer{keyFrameCost};
    if (--framesLeft > 0) return;
    if (auto* pc = controller()) tell(pc, "ReadyItemInput_Released", "ToggleDrawWeaponReleased");
    if (finger && sdk->unsubscribe(finger) == MSPR_OK) finger = nullptr;
}
void pressReady(void*) {
    Measure measure{keyCost};
    if (framesLeft > 0) return;
    auto* pc = controller();
    if (!pc) return sdk->logf(owner, "a quick key on the weapon: no controller, it stays where it is");
    framesLeft = FRAMES_DOWN;
    if (!finger && sdk->subscribe(MSPR_EVENT_GAME_FRAME, letGo, nullptr, &finger) != MSPR_OK) {
        framesLeft = 0;   // nobody would let the key go
        return sdk->logf(owner, "a quick key on the weapon: no frames, it stays where it is");
    }
    tell(pc, "ReadyItemInput_Pressed", "ToggleDrawWeaponPressed");
    sdk->logf(owner, "a quick key on the worn weapon draws it or puts it away");
}

void onKeyWord(void* form, bool used, bool on) {
    staysOn = form && used && !on && at<uint8_t>(form, FORM_KIND) == FORM_WEAPON ? form : nullptr;
    if (!staysOn) sayKey(form, used, on);
}
bool onTakeOff(void* actor, void* form, int count, void* data, bool a, bool b, bool c) {
    const bool stays = staysOn && staysOn == form;
    staysOn = nullptr;
    if (stays && sdk->ue->runOnGameThread(pressReady, nullptr) == MSPR_OK) return false;
    return takeOff(actor, form, count, data, a, b, c);
}
void watchWeaponKeys() {
    static constexpr uint8_t WORD[] = {0x48,0x89,0x5c,0x24,0x10, 0x48,0x89,0x74,0x24,0x18, 0x55, 0x57, 0x41,0x54, 0x41,0x56};
    static constexpr uint8_t WORD_LENGTHS[] = {5, 5, 1, 1, 2, 2};
    static constexpr uint8_t OFF[] = {0x48,0x89,0x5c,0x24,0x08, 0x48,0x89,0x6c,0x24,0x10, 0x48,0x89,0x74,0x24,0x18, 0x48,0x89,0x7c,0x24,0x20};
    static constexpr uint8_t OFF_LENGTHS[] = {5, 5, 5, 5};
    MsprHookSpec specs[] = {
        place("the word about a quick key", SAY_KEY, reinterpret_cast<void*>(&onKeyWord), &sayKey, WORD, WORD_LENGTHS),
        place("taking off", TAKE_OFF, reinterpret_cast<void*>(&onTakeOff), &takeOff, OFF, OFF_LENGTHS)};
    // KrinikOblivionFourRings listens to the same word. Both or none: with one of the two the key would do half of it.
    MsprHook* hooks[2]{};
    MsprStatus status = MSPR_OK;
    for (int i = 0; i < 2 && status == MSPR_OK; ++i) {
        specs[i].flags = MSPR_HOOK_CHAIN;
        status = sdk->hookCreate(&specs[i], &hooks[i]);
    }
    if (status == MSPR_OK) status = sdk->hookInstall(hooks, 2);
    if (status == MSPR_OK) return;
    for (auto* hook : hooks) if (hook) {
        const auto rc = sdk->hookRelease(hook);
        if (rc != MSPR_OK) sdk->logf(owner, "weapon keys hookRelease status=%d", int(rc));
    }
    sdk->logf(owner, "quick keys take the weapon off as in the game, %s", sdk->statusName(status));
}

// ---------------------------------------------------------------- both: a new world

void world(void*, const MsprEvent* event) {
    const auto* change = static_cast<const MsprWorldChange*>(event->data);
    if (change && change->phase == MSPR_WORLD_LEFT) waiting.drop(nullptr);   // its arrows go with it
    if (change && change->phase == MSPR_WORLD_READY) reticle.get(), controller();   // found behind the loading screen, not in the middle of a fight
}

// ---------------------------------------------------------------- the TES thread: the rule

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
}  // namespace

MSPR_MOD_EXPORT int MsprSdkModInit(const MsprSdkApi* api, MsprMod* self) {
    if (!MSPR_API_COMPATIBLE(api) || !MSPR_RULES_HAS(api->rules, hook) || !MSPR_SCENE_HAS(api->scene, locations)) return 1;
    sdk = api;
    owner = self;
    // WORLD is required. Refuse before installing either pair or changing arrow lifetime.
    static MsprSubscription* worlds;
    const auto worldStatus = api->subscribe(MSPR_EVENT_WORLD, world, nullptr, &worlds);
    if (worldStatus != MSPR_OK) {
        api->logf(self, "Combat subscribe WORLD status=%d", int(worldStatus));
        return 1;
    }
    // These places are taken by their address, so only on the build they were read from.
    if (api->gameTimeDateStamp != GAME_BUILD) api->logf(self, "another build of the game, its own numbers and quick keys stay");
    else {
        if (watchArrows()) keepArrowsInHeads();
        watchWeaponKeys();
    }
    MsprRuleHook* hook{};
    const auto status = api->rules->hook(MSPR_RULE_DAMAGE, MSPR_RULE_BEFORE | MSPR_RULE_PLAYER_ACTOR, onDamage, nullptr, &hook);
    if (status != MSPR_OK) api->logf(self, "headshots: the game's own numbers stay, %s", api->statusName(status));
    api->logf(self, "KrinikOblivionCombat 1.0.0 build %u %s API=%u", unsigned(KOMP_BUILD), KOMP_TIME, api->version);
    return 0;
}
