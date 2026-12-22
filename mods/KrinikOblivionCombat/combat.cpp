// KrinikOblivionCombat: arrows in the head, spells from hiding, and how well the hero hides.
// Each rule changes one number of the game's own calculation, before the game applies its difficulty.
// [NOT-TESTED] in the game. The arithmetic is compared with the game's code offline: tools/pack050/test_combat.py.
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <string>
#include "msprsdk_ue.h"
#include "msprsdk_rules.h"
#include "rules.hpp"
#include "build_info.h"

MSPR_MOD_EXPORT const MsprModManifest MsprSdkModManifest = {
    sizeof(MsprModManifest), MSPR_MOD_MANIFEST_MAGIC, MSPR_API_VERSION, MSPR_API_VERSION,
    {1,0,0,KOMP_BUILD}, "krinik.oblivion.combat", "KrinikOblivionCombat", "Krinik",
    0,0,0,0,
    "An arrow in the head deals double damage. Spells cast while hidden deal up to three times the damage. "
    "Boots, light and pace decide how well you hide.",
    "", "ue4ss:BowHeadshotDamage;ue4ss:SpellSneak;ue4ss:BetterSneak",
    "Стрела в голову наносит двойной урон. Заклинания из укрытия наносят до трёх раз больше урона. "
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
Costs hitCost{"hits"}, detectionCost{"detection"}, screenCost{"screen"};
struct Measure {
    Costs& costs;
    Clock::time_point begin = Clock::now();
    ~Measure() { costs.add(begin); }
};

// ---------------------------------------------------------------- the Unreal thread: settings and the screen

// The numbers of the detection formula that stay the game's. Read once, before the first detection can use them.
combat::Ambient ambient;
combat::Numbers stock;   // the game's own row, for the mirror check of the test build
std::atomic<bool> ambientReady{false};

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
    sdk->logf(owner, "game settings: base %.1f boots %.1f+%.2f distance %.0f x%.2f run %.2f skill %.2f behind %.2f "
        "fight %.0f light %.2f%+.1f sleep %.0f attack %.0f, sound %.2f / %.2f %.2f %.2f %.2f %.2f",
        stock.base, stock.bootBase, stock.bootMult, stock.maxDistance, stock.exteriorMult, stock.runningMult,
        stock.skillMult, stock.soundLosMult, stock.combatBonus, stock.lightMult, ambient.lightMod, stock.sleepBonus,
        stock.attackBonus, ambient.sound[0], ambient.sound[1], ambient.sound[2], ambient.sound[3], ambient.sound[4],
        ambient.sound[5]);
    ambientReady.store(true, std::memory_order_release);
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
    if (!change || change->phase != MSPR_WORLD_READY) return;
    if (!ambientReady.load(std::memory_order_relaxed)) readSettings();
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
    if (hit.kind != MSPR_HIT_BOW || !(hit.hitFlags & MSPR_HIT_HEAD) || !(hit.damage > 0)) return;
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

// One observer looks for the hero. Everything the formula takes is in the call, so nothing is kept between calls.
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
    // In a fight the game tells its formula that nobody sneaks. The hero's boots and pose are still his own.
    bool crouched = pair.sneaking;
    if (pair.inCombat && !crouched) {
        MsprActorState state{};
        state.size = sizeof state;
        crouched = sdk->rules->actorState(d.target, nullptr, &state) == MSPR_OK && state.sneaking;
    }
#ifdef KOMP_COMBAT_TEST
    const int before = d.level;
#endif
    d.level = combat::detectionLevel(combat::posture(crouched, !pair.running), ambient, pair);
#ifdef KOMP_COMBAT_TEST
    // Mirror: with the game's own numbers our formula has to give the game's own level.
    static unsigned calls{}, wrong{};
    static uint32_t lastFlags{~0u};
    const int mirror = combat::detectionLevel(stock, ambient, pair);
    ++calls;
    if (mirror != before && ++wrong <= 20)
        sdk->logf(owner, "MIRROR game %d ours %d flags %05X way %.4f", before, mirror, d.detectFlags, d.way);
    if (d.detectFlags != lastFlags || calls % 200 == 0) {
        lastFlags = d.detectFlags;
        sdk->logf(owner, "pair %08X flags %05X crouched %d distance %.0f light %d boots %d sight %u Sneak %d/%d game %d ours %d "
            "(calls %u, mirror wrong %u)", d.observerFormId, d.detectFlags, crouched, d.distance, d.lightValue, d.boots,
            d.visibility, d.targetSneak, d.observerSneak, before, d.level, calls, wrong);
    }
#endif
}
}  // namespace

MSPR_MOD_EXPORT int MsprSdkModInit(const MsprSdkApi* api, MsprMod* self) {
    if (!MSPR_API_COMPATIBLE(api) || !MSPR_RULES_HAS(api->rules, actorValue)) return 1;
    sdk = api;
    owner = self;
    static MsprSubscription* worlds;
    if (api->subscribe(MSPR_EVENT_WORLD, world, nullptr, &worlds) != MSPR_OK) return 1;
    // Each rule stands on its own: one place the game or another program refuses does not take the others along.
    const struct { uint32_t point, side; MsprRuleHandler handler; const char* name; } rules[] = {
        {MSPR_RULE_DAMAGE, MSPR_RULE_PLAYER_ACTOR, onDamage, "headshots"},
        {MSPR_RULE_SNEAK_ATTACK, MSPR_RULE_PLAYER_ACTOR, onSneakAttack, "sneak shots"},
        {MSPR_RULE_EFFECT, MSPR_RULE_PLAYER_ACTOR, onEffect, "hidden spells"},
        {MSPR_RULE_DETECTION, MSPR_RULE_PLAYER_TARGET, onDetection, "detection"},
    };
    for (const auto& rule : rules) {
        MsprRuleHook* hook{};
        const auto status = api->rules->hook(rule.point, MSPR_RULE_BEFORE | rule.side, rule.handler, nullptr, &hook);
        if (status != MSPR_OK) api->logf(self, "%s stay the game's: %s", rule.name, api->statusName(status));
    }
    api->logf(self, "KrinikOblivionCombat 1.0.0 build %u %s API=%u", unsigned(KOMP_BUILD), KOMP_TIME, api->version);
    return 0;
}
