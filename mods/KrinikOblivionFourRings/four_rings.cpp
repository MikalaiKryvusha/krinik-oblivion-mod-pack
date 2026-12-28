// KrinikOblivionFourRings. Two rings on each hand, each one seen on a finger of its own. Mainspring, Steam 1.512.105.0. [TESTED in part: 2026-12-25, builds 2 and 3, KUMM testcases/reports/2026-12-25_komp050_four_rings.md]
//
// Nikolai, 21 and 25 December 2026: as native as the game itself does it, the two places of the game stay, two more are added, all four are seen on the
// fingers, a fifth ring is refused and the four stay. How the game wears a ring: KUMM researches/82_native_four_rings.md, the cases: TC_komp_rings.md.
//
// The core (its own thread). A worn ring is a mark on the thing in the bag, 1B the right hand, 1C the left one, and the save keeps the marks. The game asks one
// function whether a hand has a ring, here it gets the answer for two rings on a hand. Putting on, the mark, the enchantment and taking off stay its own.
// Unreal (the game thread). The game knows a slot of the body for each ring. The two new rings get slots 11 and 12, so the class of the model, the refresh of
// the look and the figure of the bag follow by the code of the game. The finger is the bone the model is hung on.
//
// Trigger: a ring goes on or off, the outfit is sent anew, a part of the body changes. No tick, no timer, no command of the console, no setting, no record.
// Work: one walk over the bag of the hero for each of these events.
#include "krinik_mspr.hpp"
#include "msprsdk_save.h"
#include "rules.hpp"

#include "krinik_manifest.hpp"
KRINIK_MANIFEST("krinik.oblivion.fourrings", "KrinikOblivionFourRings", 1, 0, 0, Gameplay,
    "Wear four rings, two on each hand. Every ring is seen on a finger of its own.", "", "esp:UnlimitedRingsRedux.esp",
    "Носите четыре кольца, по два на каждой руке. Каждое кольцо видно на своём пальце.");

namespace {
using Byte = std::uint8_t;
using rings::U;
template <class T> T& at(U rva) { return *reinterpret_cast<T*>(sdk->gameBase + rva); }
template <class T> T& in(void* object, U offset) { return *reinterpret_cast<T*>(static_cast<Byte*>(object) + offset); }
template <class F> F function(U rva) { return reinterpret_cast<F>(sdk->gameBase + rva); }
Costs coreCost{"rings, core"}, bodyCost{"rings, body"};

// ================================================================ the core thread
constexpr U hero = 0x941f708, bagOf = 0x6617250, extras = 0x88, setMark = 0x6622630, takeOff = 0x65cbd90, showText = 0x656c7f0, sendMessage = 0x65999f0;
constexpr U clothing = 0x16, armor = 0x14;                        // kinds of forms, the body slots of a record stand behind its other parts
constexpr std::uint16_t ringPlaces = 0xc0;                        // slot 6 right, slot 7 left
constexpr Byte worn[rings::hands]{0x08, 0x10};                    // the bits of the marks 1B and 1C at +13 of a data list
constexpr const char* tooMany = "LOC_SC_KR_RingsLimitFour";       // a key of the pack in both languages

struct Node { void* value; Node* next; };
struct Ring { void* form; void* data; int hand; };
struct Worn {
    static constexpr int room = 32;                               // Redux could be set to twenty and more
    Ring ring[room];
    int count{};
    rings::Count hands() const {
        rings::Count c;
        for (int i = 0; i < count; ++i) ++c.hand[ring[i].hand];
        return c;
    }
};

bool isRing(void* form) {
    if (!form) return false;
    const Byte kind = in<Byte>(form, 8);
    return (kind == clothing && in<std::uint16_t>(form, 0xb8) & ringPlaces) || (kind == armor && in<std::uint16_t>(form, 0xc8) & ringPlaces);
}
Byte* bagOfHero() {
    const auto actor = at<Byte*>(hero);
    return actor ? function<Byte* (*)(void*)>(bagOf)(actor + extras) : nullptr;
}
// The bag: a list of rows {data lists, count, form}, a data list for every thing that differs from its record.
Worn wornIn(Byte* bag) {
    Worn found;
    for (auto row = bag ? in<Node*>(bag, 0) : nullptr; row; row = row->next) {
        if (!row->value || !isRing(in<void*>(row->value, 0x10))) continue;
        for (auto data = in<Node*>(row->value, 0); data; data = data->next) {
            if (!data->value) continue;
            const Byte marks = in<Byte>(data->value, 0x13);
            for (int hand = 0; hand < rings::hands; ++hand)
                if (marks & worn[hand] && found.count < Worn::room) found.ring[found.count++] = {in<void*>(row->value, 0x10), data->value, hand};
        }
    }
    return found;
}

// 6649B80, «the first ring of this hand». Two functions ask it, both only want to know whether there is one.
using RingOfHand = void* (*)(Byte*, bool);
RingOfHand ringOfHand;
void* handForGame(Byte* bag, bool left) {
    const auto actor = at<Byte*>(hero);
    if (!bag || !actor || in<Byte*>(bag, 8) != actor) return ringOfHand(bag, left);
    return rings::taken(wornIn(bag).hands(), left) ? bag : nullptr;
}

// 65AA960, everything a hero puts on passes here: the bag, the quick keys, a script. A script that insists gets its way and one ring of that hand goes off:
// the game would do it by the form in the table of the body, which knows one ring of a hand, so it is done here for the ring itself.
using TakeOff = bool (*)(Byte*, void*, int, void*, bool, bool, bool);
using Equip = void (*)(Byte*, void*, int, void*, bool, bool);
Equip equip;
void equipForGame(Byte* actor, void* form, int count, void* data, bool now, bool force) {
    if (actor && actor == at<Byte*>(hero) && isRing(form)) {
        Measure measure{coreCost};
        const auto on = wornIn(bagOfHero());
        if (on.count >= rings::most && force) {
            const int own = in<std::uint16_t>(form, in<Byte>(form, 8) == clothing ? 0xb8 : 0xc8) & 0x40 ? 0 : 1;
            for (int i = 0; i < on.count; ++i)
                if (on.ring[i].hand == own) {
                    function<TakeOff>(takeOff)(actor, on.ring[i].form, 1, on.ring[i].data, own, false, true);
                    break;
                }
        } else if (on.count >= rings::most) {
            function<void (*)(const char*, const void*, int, float)>(showText)(tooMany, nullptr, 1, -1.f);
            sdk->logf(owner, "a fifth ring is refused, %08X", in<U>(form, 0x10));
            return;
        }
    }
    equip(actor, form, count, data, now, force);
}

// 6726E60, what the screen says about a quick key: the form, whether the key was used or only assigned, whether the thing goes on. The game says «equipped» before it
// puts the thing on, so for a fifth ring that sentence would stand on the screen beside the refusal, seen on 25 December 2026, KUMM bug 310.
using SayKey = void (*)(void*, bool, bool);
SayKey sayKey;
void sayKeyForGame(void* form, bool used, bool on) {
    if (used && on && isRing(form) && wornIn(bagOfHero()).count >= rings::most) return;
    sayKey(form, used, on);
}

// What is worn travels to the game thread in four messages of the game's own queue, so it stays in order with everything else about the hero.
template <int place> void arrived(void* entry, U form, bool whole);
void tellBody(Byte* actor, bool whole) {
    const auto now = wornIn(bagOfHero());
    U forms[rings::hands][rings::fingers]{};
    int count[rings::hands]{};
    for (int i = 0; i < now.count; ++i)
        if (const int hand = now.ring[i].hand; count[hand] < rings::fingers) forms[hand][count[hand]++] = in<U>(now.ring[i].form, 0x10);
    using Handler = void (*)(void*, U, bool);
    static constexpr Handler handlers[]{arrived<0>, arrived<1>, arrived<2>, arrived<3>};
    for (int i = 0; i < rings::most; ++i)
        function<void (*)(Byte*, const char*, Handler, const U*, const bool*)>(sendMessage)(
            actor, "Character_Body_Update_Four_Rings", handlers[i], &forms[i / rings::fingers][i % rings::fingers], &whole);
}

// 680CB50 tells Unreal about one part of the body. A ring says no more than its hand, so the whole hands go instead.
using TellPart = void (*)(Byte*, void*, bool, bool, void*);
TellPart tellPart;
bool sendingAll;
void tellForGame(Byte* actor, void* form, bool on, bool left, void* places) {
    if (!actor || actor != at<Byte*>(hero) || !isRing(form)) return tellPart(actor, form, on, left, places);
    if (sendingAll) return;
    Measure measure{coreCost};
    tellBody(actor, false);
}

// 680BBD0 sends the whole outfit, after a load too. By itself the game shows one ring at most then, always on the right hand.
// A save of pack 0.4 holds all its rings with the mark of the right hand, the third and the fourth go to the left one.
using TellAll = void (*)(Byte*);
TellAll tellAll;
void evenOut(Byte* actor) {
    auto now = wornIn(bagOfHero());
    auto hands = now.hands();
    int moved = 0, off = 0;
    for (int i = now.count - 1; i >= 0; --i) {
        auto& ring = now.ring[i];
        if (hands.hand[ring.hand] <= rings::fingers) continue;
        const int other = 1 - ring.hand;
        // TEMP_MIGRATION 2026-12-28 | pack 0.6.0 | from Redux saves through 0.4.6 with rings marked on the right | redistribute excess right-hand marks on outfit refresh | remove when these saves retire and both hand limits remain enforced for current inputs
        if (hands.hand[other] < rings::fingers) {
            const auto mark = function<void (*)(void*, bool, bool)>(setMark);
            mark(ring.data, false, ring.hand);
            mark(ring.data, true, other);
            ++hands.hand[other], ++moved;
        } else {
            function<TakeOff>(takeOff)(actor, ring.form, 1, ring.data, ring.hand, false, true);
            ++off;
        }
        --hands.hand[ring.hand];
    }
    if (moved || off) sdk->logf(owner, "an old save: %d rings to the other hand, %d beyond four taken off", moved, off);
}
void tellAllForGame(Byte* actor) {
    if (!actor || actor != at<Byte*>(hero)) return tellAll(actor);
    Measure measure{coreCost};
    sendingAll = true;
    evenOut(actor);
    tellAll(actor);
    sendingAll = false;
    tellBody(actor, true);
}

// ================================================================ the game thread
using Object = MsprUObject;
constexpr Byte handsSlot = 4, stockSlot[rings::hands]{7, 8}, newSlot[rings::hands]{11, 12};   // EBipedModularBodySlot ends with Count, 10
constexpr U bodyParts = 0xf40, bodyMesh = 0x748, handsPart = 0xf18, figureOfBag = 0xfe0;      // of the hero and the figure
constexpr U eyesActive = 0x1120, eyesMesh = 0x1128, eyesHands = 0x1140;                       // of the hero alone
constexpr U raceOf = 0xe90, sexOf = 0xe98, looksOf = 0xef0;
constexpr U eyesRing[rings::hands]{0x1148, 0x1150}, eyesSocket[rings::hands]{0x350, 0x358};  // the two rings of the game in the first person, the sockets stand in the ring
constexpr U childOf = 0x2c8, rootMesh = 0x330, hidesRings = 0x340, attached = 0xd8;
constexpr U wear = 0x48b6b30, bare = 0x48ceee0, addSlot = 0x48c8830;
constexpr U followLeader = 0x46ab360, followLooks = 0x46ab3e0, inFirstPerson = 0x46ab3a0;

#pragma warning(disable: 4324)      // the engine wants its transforms at multiples of 16, the padding is meant
struct alignas(16) Transform { double turn[4]{0, 0, 0, 1}, place[4]{}, scale[4]{1, 1, 1, 0}; };
static_assert(sizeof(Transform) == 0x60);
struct Finger { const char* bone; Transform where; };
// The new finger of each hand, the middle one, Nikolai's choice by pictures on 25 December 2026. The game hangs its own rings on index_01 at 2.6 with 0.94 of their
// size, on the left hand along the bone and on the right one against it.
constexpr Finger newFinger[rings::hands]{
    {"middle_01_r", {{1, 0, 0, 0}, {-2.6, .04, -.06, 0}, {.96, .96, .96, 0}}},
    {"middle_01_l", {{0, 0, 0, 1}, {2.6, -.04, .06, 0}, {.96, .96, .96, 0}}},
};

MsprUClass *childClass{}, *ringClass{}, *glovesClass{}, *heroClass{};
bool classes() {
    const auto find = [](const char* path, MsprUClass*& cls) { return cls || (sdk->ue->findClass(path, &cls) == MSPR_OK && cls); };
    return find("/Script/Engine.ChildActorComponent", childClass) && find("/Script/Altar.VRingModularBodyPart", ringClass) &&
           find("/Script/Altar.VHandsModularBodyPart", glovesClass) && find("/Script/Altar.VOblivionPlayerCharacter", heroClass);
}
// A function Unreal knows by name. The size comes from the function itself: a block of parameters in C++ may be padded at its end.
template <class T> bool run(Object* object, const char* name, T& parms) {
    MsprUFunction* fn{};
    MsprFunctionInfo info{};
    info.size = sizeof info;
    const bool done = object && sdk->ue->findFunction(sdk->ue->classOf(object), name, &fn) == MSPR_OK && fn && sdk->ue->functionInfo(fn, &info) == MSPR_OK &&
        info.parmsSize <= sizeof parms && sdk->ue->callFunction(object, fn, &parms, info.parmsSize) == MSPR_OK;
    if (!done) sdk->logf(owner, "%s was not called", name);
    return done;
}

// The bodies that wear four rings: the hero and his figure in the bag. A load makes new ones, the places of the dead are used again.
struct Body {
    MsprWeak self{}, seat[rings::hands]{}, eyes[rings::hands]{};
};
Body bodies[4];
Body* bodyOf(Object* actor, bool make = false) {
    Body* free = nullptr;
    for (auto& body : bodies) {
        const auto alive = sdk->ue->weakGet(&body.self);
        if (alive == actor && actor) return &body;
        if (!alive) free = &body;
    }
    if (!make || !free) return nullptr;
    *free = {};
    return sdk->ue->weakMake(actor, &free->self) == MSPR_OK ? free : nullptr;
}

// The component that holds the actor of a ring, the way the constructor of the body makes the others.
Object* seat(Object* actor, MsprWeak& kept, Object* mesh) {
    if (auto* alive = sdk->ue->weakGet(&kept)) return alive;
    if (!mesh || !classes()) return nullptr;
    struct alignas(16) { MsprUClass* cls; bool manual; alignas(16) Transform where; bool deferred; Object* made; } add{childClass, true, {}, false, nullptr};
    static_assert(offsetof(decltype(add), where) == 0x10 && offsetof(decltype(add), made) == 0x78);
    if (!run(actor, "AddComponentByClass", add) || !add.made) return nullptr;
    struct { Object* parent; MsprFName socket; Byte place, turn, scale; bool weld, done; } hang{mesh, {}, 0, 0, 0, false, false};
    run(add.made, "K2_AttachToComponent", hang);
    sdk->ue->weakMake(add.made, &kept);
    return add.made;
}

// 4856980, «the component of this slot». Callers read through the answer at once, so the two new slots always have one.
using ComponentOfSlot = Object* (*)(Object*, Byte);
ComponentOfSlot componentOfSlot;
Object* componentForGame(Object* actor, Byte slot) {
    for (int hand = 0; hand < rings::hands; ++hand)
        if (slot == newSlot[hand])
            if (auto* body = bodyOf(actor, true)) return seat(actor, body->seat[hand], in<Object*>(actor, bodyMesh));
    return componentOfSlot(actor, slot);
}

Object* ringIn(Object* component) {
    auto* child = component ? in<Object*>(component, childOf) : nullptr;
    return child && classes() && sdk->ue->isA(child, ringClass) ? child : nullptr;
}
// Gloves say themselves whether they hide rings.
void cover(Object* gloves, Object* ring) {
    if (!ring || !gloves) return;
    auto* worn_ = in<Object*>(gloves, childOf);
    struct { bool hidden; } parms{worn_ && sdk->ue->isA(worn_, glovesClass) && in<bool>(worn_, hidesRings)};
    run(ring, "SetActorHiddenInGame", parms);
}
// As the game does it for its own two: the model leaves the actor of the ring and hangs on the mesh of the body. where: the place on a bone, a socket has its own.
void hang(Object* ring, Object* mesh, MsprFName bone, const Transform* where, const bool* seen = nullptr) {
    auto* root = in<Object*>(ring, rootMesh);
    if (!root || !mesh) return;
    Object* models[8];
    const auto list = in<Object**>(root, attached);
    const int count = std::min(in<int>(root, attached + 8), static_cast<int>(std::size(models)));
    std::copy_n(list, std::max(count, 0), models);
    for (int i = 0; i < count; ++i) {
        struct { Object* parent; MsprFName socket; Byte place, turn, scale; bool weld, done; } hang{mesh, bone, 0, 0, 0, false, false};
        run(models[i], "K2_AttachToComponent", hang);
        if (where) {
            struct alignas(16) { Transform where; bool sweep; alignas(8) Byte hit[0xe8]; bool teleport; } move{*where, false, {}, true};
            static_assert(offsetof(decltype(move), hit) == 0x68 && offsetof(decltype(move), teleport) == 0x150);
            run(models[i], "K2_SetRelativeTransform", move);
        }
        if (seen) {
            struct { bool visible, children; } show{*seen, true};
            run(models[i], "SetVisibility", show);
        }
    }
}

void putOnFinger(Object* ring, Object* mesh, int hand, const bool* seen = nullptr) {
    MsprFName bone{};
    if (sdk->ue->nameFind(newFinger[hand].bone, 0, &bone) != MSPR_OK) return sdk->logf(owner, "no bone %s", newFinger[hand].bone);
    hang(ring, mesh, bone, &newFinger[hand].where, seen);
}

// 4830170 makes the ring of a slot anew for the eyes of the hero, when it changes and at every change of the view. Only in the first case the game hangs the model on
// the arm, after a change of the view its own two rings are gone from the hands. So the model is hung right here, the game finds nothing left to hang then.
using RenewEyes = void (*)(Object*, Byte);
RenewEyes renewEyes;
void renewForGame(Object* actor, Byte slot) {
    renewEyes(actor, slot);
    for (int hand = 0; hand < rings::hands; ++hand)
        if (slot == stockSlot[hand])
            if (auto* ring = ringIn(in<Object*>(actor, eyesRing[hand]))) {
                Measure measure{bodyCost};
                hang(ring, in<Object*>(actor, eyesMesh), in<MsprFName>(ring, eyesSocket[hand]), nullptr, &in<bool>(actor, eyesActive));
            }
}

// 485CB20, a part of the body has changed, for everybody. The class of the model is in its component by now, for the new slots too.
struct Part { bool covered; void* form; MsprUClass* cls; };
using PartChanged = void (*)(Object*, Byte, Part*);
PartChanged bodyChanged, eyesChanged;
int newHand(Byte slot) { return slot == newSlot[0] ? 0 : slot == newSlot[1] ? 1 : -1; }
void bodyForGame(Object* actor, Byte slot, Part* part) {
    bodyChanged(actor, slot, part);
    const int hand = newHand(slot);
    if (hand < 0 && slot != handsSlot) return;
    auto* body = bodyOf(actor);
    if (!body) return;
    Measure measure{bodyCost};
    auto* gloves = in<Object*>(actor, handsPart);
    for (int i = 0; i < rings::hands; ++i)
        if (auto* ring = ringIn(sdk->ue->weakGet(&body->seat[i])); ring && (hand == i || slot == handsSlot)) {
            if (hand == i) putOnFinger(ring, in<Object*>(actor, bodyMesh), i);
            cover(gloves, ring);
        }
}
// 4833E30, the same for the hero, who also has a mesh for his own eyes. It has called the one above and dressed the figure of the bag.
void eyesForGame(Object* actor, Byte slot, Part* part) {
    eyesChanged(actor, slot, part);
    const int hand = newHand(slot);
    if (hand < 0 && slot != handsSlot) return;
    auto* body = bodyOf(actor);
    if (!body) return;
    Measure measure{bodyCost};
    auto* mesh = in<Object*>(actor, eyesMesh);
    if (hand >= 0) {
        auto* component = seat(actor, body->eyes[hand], mesh);
        struct { MsprUClass* cls; } parms{part->cls};
        if (!component || !run(component, "SetChildActorClass", parms)) return;
        if (auto* ring = ringIn(component)) {
            function<void (*)(Object*, Object*)>(followLeader)(ring, mesh);
            function<void (*)(Object*, void*, void*, Byte)>(followLooks)(ring, in<void*>(actor, looksOf), in<void*>(actor, raceOf), in<Byte>(actor, sexOf));
            function<void (*)(Object*)>(inFirstPerson)(ring);
            putOnFinger(ring, mesh, hand, &in<bool>(actor, eyesActive));
        }
    }
    for (int i = 0; i < rings::hands; ++i)
        if (hand == i || slot == handsSlot) cover(in<Object*>(actor, eyesHands), ringIn(sdk->ue->weakGet(&body->eyes[i])));
}

// Two more slots for a body that knows the eight of the game.
void widen(Object* actor) {
    if (auto* parts = actor ? in<Object*>(actor, bodyParts) : nullptr)
        for (const Byte slot : newSlot) function<void (*)(Object*, Byte)>(addSlot)(parts, slot);
}

rings::Fingers shown, kept;          // what the models show, what the save says about the fingers
U coming[rings::hands][rings::fingers];
MsprWeak dressed;
void dress(Object* actor, bool whole) {
    auto* parts = in<Object*>(actor, bodyParts);
    if (!parts) return;
    const auto now = rings::placed(kept, coming);
    whole |= sdk->ue->weakGet(&dressed) != actor;
    if (whole) {
        sdk->ue->weakMake(actor, &dressed);
        widen(actor);
        widen(in<Object*>(actor, figureOfBag));
    }
    for (int hand = 0; hand < rings::hands; ++hand)
        for (int finger = 0; finger < rings::fingers; ++finger) {
            const U form = now.at[hand][finger];
            if (!whole && form == shown.at[hand][finger]) continue;
            const Byte slot = finger ? newSlot[hand] : stockSlot[hand];
            if (form) function<void (*)(Object*, Byte, U)>(wear)(parts, slot, form);
            else function<void (*)(Object*, Byte)>(bare)(parts, slot);
        }
    if (now == shown && now == kept && !whole) return;
    shown = kept = now;
    char text[rings::textSize];
    rings::write(now, text);
    const auto status = sdk->save->set(owner, "Fingers", text);
    sdk->logf(owner, "right %08X %08X, left %08X %08X%s%s", now.at[0][0], now.at[0][1], now.at[1][0], now.at[1][1], whole ? ", all" : "",
              status == MSPR_OK ? "" : ", not in the save");
}
template <int place> void arrived(void* entry, U form, bool whole) {
    coming[place / rings::fingers][place % rings::fingers] = form;
    if constexpr (place == rings::most - 1) {
        auto* actor = entry ? in<Object*>(entry, 8) : nullptr;
        if (!actor || !classes() || !sdk->ue->isA(actor, heroClass)) return;
        Measure measure{bodyCost};
        dress(actor, whole);
    }
}

// The text of a save comes behind the messages of its load or before them, either way the rings end on their fingers.
void saved(void*, const MsprEvent* event) {
    const auto* save = static_cast<const MsprSaveEvent*>(event->data);
    if (!save || (save->phase != MSPR_SAVE_LOADED && save->phase != MSPR_SAVE_NEW_GAME)) return;
    char text[rings::textSize]{};
    kept = {};
    if (save->phase == MSPR_SAVE_LOADED && sdk->save->get(owner, "Fingers", text, sizeof text, nullptr) == MSPR_OK) rings::read(text, kept);
    if (auto* actor = sdk->ue->weakGet(&dressed)) dress(actor, false);
}
void born(void*, const MsprNewObject* object) { widen(object->object); }
void start(void*) {
    static MsprObjectWatch* figures;
    const auto status = sdk->ue->watchNewObjectsByPath("/Script/Altar.VInventoryPlayerCharacter", 0, born, nullptr, &figures);
    if (status != MSPR_OK) sdk->logf(owner, "the figure of the bag shows the two rings of the game, %s", sdk->statusName(status));
}
}  // namespace

MSPR_MOD_EXPORT int MsprSdkModInit(const MsprSdkApi* api, MsprMod* self) {
    if (!MSPR_API_COMPATIBLE(api) || !api->save) return 1;
    sdk = api;
    owner = self;
    if (api->gameTimeDateStamp != GAME_BUILD) {
        api->logf(self, "another build of the game, it keeps its two rings");
        return 1;
    }
    // The loader reads the bytes and the lengths at hookCreate, so they stay for good. As lists inside of a call they were gone by then, first run, 25 December 2026.
    struct Place { const char* name; U at; void *detour, *original; std::uint8_t stock[16], lengths[8]; };
    static const Place places[]{
        {"the ring of a hand", 0x6649b80, &handForGame, &ringOfHand,
         {0x48, 0x89, 0x5c, 0x24, 0x08, 0x48, 0x89, 0x6c, 0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x18, 0x57}, {5, 5, 5, 1}},
        {"equip", 0x65aa960, &equipForGame, &equip,
         {0x48, 0x8b, 0xc4, 0x48, 0x89, 0x58, 0x08, 0x48, 0x89, 0x68, 0x18, 0x48, 0x89, 0x70, 0x20, 0x57}, {3, 4, 4, 4, 1}},
        {"the word about a quick key", 0x6726e60, &sayKeyForGame, &sayKey,
         {0x48, 0x89, 0x5c, 0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x18, 0x55, 0x57, 0x41, 0x54, 0x41, 0x56}, {5, 5, 1, 1, 2, 2}},
        {"a part of the body", 0x680cb50, &tellForGame, &tellPart,
         {0x40, 0x55, 0x53, 0x41, 0x54, 0x41, 0x56, 0x41, 0x57, 0x48, 0x8b, 0xec, 0x48, 0x83, 0xec, 0x60}, {2, 1, 2, 2, 2, 3, 4}},
        {"the whole body", 0x680bbd0, &tellAllForGame, &tellAll,
         {0x41, 0x57, 0x48, 0x81, 0xec, 0xb0, 0x00, 0x00, 0x00, 0x48, 0x8b, 0x05, 0xd8, 0xa3, 0x7c, 0x02}, {2, 7, 7}},
        {"the component of a slot", 0x4856980, &componentForGame, &componentOfSlot,
         {0x0f, 0xb6, 0xc2, 0x83, 0xf8, 0x09, 0x77, 0x54, 0x4c, 0x8d, 0x05, 0x71, 0x96, 0x7a, 0xfb}, {3, 3, 2, 7}},
        {"the body changes", 0x485cb20, &bodyForGame, &bodyChanged,
         {0x4c, 0x8b, 0xdc, 0x55, 0x49, 0x8d, 0x6b, 0xe8, 0x48, 0x81, 0xec, 0x10, 0x01, 0x00, 0x00}, {3, 1, 4, 7}},
        {"the first person changes", 0x4833e30, &eyesForGame, &eyesChanged,
         {0x40, 0x53, 0x55, 0x41, 0x55, 0x48, 0x83, 0xec, 0x40, 0x0f, 0xb6, 0xea, 0x4d, 0x8b, 0xe8}, {2, 1, 2, 4, 3, 3}},
        {"a ring for the eyes", 0x4830170, &renewForGame, &renewEyes,
         {0x48, 0x89, 0x5c, 0x24, 0x08, 0x48, 0x89, 0x74, 0x24, 0x10, 0x57, 0x48, 0x83, 0xec, 0x60}, {5, 5, 1, 4}},
    };
    MsprHook* hooks[std::size(places)]{};
    MsprStatus status = MSPR_OK;
    for (std::size_t i = 0; i < std::size(places) && status == MSPR_OK; ++i) {
        const Place& one = places[i];
        MsprHookSpec spec{sizeof spec};
        spec.name = one.name;
        spec.target = reinterpret_cast<void*>(api->gameBase + one.at);
        spec.detour = one.detour;
        spec.original = static_cast<void**>(one.original);
        spec.expected = one.stock;
        spec.lengths = one.lengths;
        for (const auto length : one.lengths) spec.expectedSize += length, spec.lengthCount += length != 0;     // whole instructions, together the bytes to compare
        spec.flags = MSPR_HOOK_RELOCATE | MSPR_HOOK_CHAIN;
        if (status = api->hookCreate(&spec, &hooks[i]); status != MSPR_OK) api->logf(self, "%s: %s", spec.name, api->statusName(status));
    }
    MsprSubscription* saves{};
    if (status == MSPR_OK) status = api->subscribe(MSPR_EVENT_SAVE, saved, nullptr, &saves);
    if (status == MSPR_OK) status = api->hookInstall(hooks, static_cast<uint32_t>(std::size(hooks)));   // all or nothing
    if (status != MSPR_OK) {
        if (saves) {
            const auto rc = api->unsubscribe(saves);
            if (rc != MSPR_OK) api->logf(self, "FourRings unsubscribe SAVE status=%d", int(rc));
        }
        for (auto* hook : hooks) if (hook) {
            const auto rc = api->hookRelease(hook);
            if (rc != MSPR_OK) api->logf(self, "FourRings hookRelease status=%d", int(rc));
        }
        api->logf(self, "the game keeps its two rings, %s status=%d", api->statusName(status), int(status));
        return 1;
    }
    // The inventory preview is optional. Its failure must not undo the installed ring hooks.
    const auto queued = api->ue->runOnGameThread(start, nullptr);
    if (queued != MSPR_OK) api->logf(self, "FourRings inventory figure runOnGameThread status=%d", int(queued));
    api->logf(self, "KrinikOblivionFourRings 1.0.0 build %u %s API=%u", unsigned(KOMP_BUILD), KOMP_TIME, api->version);
    return 0;
}
