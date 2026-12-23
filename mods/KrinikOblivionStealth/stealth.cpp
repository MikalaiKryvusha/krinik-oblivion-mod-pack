// KrinikOblivionStealth: how well the hero hides, and what his blows, shots and spells from hiding are worth.
// Each rule changes one number of the game's own calculation, before the game applies its difficulty.
// The arithmetic is compared with the game's code offline: tools/pack050/test_stealth.py.
#include "krinik_mspr.hpp"
#include "rules.hpp"

MSPR_MOD_EXPORT const MsprModManifest MsprSdkModManifest = {
    sizeof(MsprModManifest), MSPR_MOD_MANIFEST_MAGIC, MSPR_API_VERSION, MSPR_API_VERSION,
    {1,0,0,KOMP_BUILD}, "krinik.oblivion.stealth", "KrinikOblivionStealth", "Krinik",
    0,0,0,0,
    "Boots, light and pace decide how well you hide. Blows, shots and spells from hiding grow with your skill, "
    "and the skill has no ceiling.",
    "", "ue4ss:SpellSneak;ue4ss:BetterSneak",
    "Обувь, свет и шаг решают, насколько хорошо вы прячетесь. Удары, выстрелы и заклинания из укрытия тем сильнее, "
    "чем выше навык, и потолка у навыка нет."
};

namespace {
constexpr uint32_t DESTRUCTION = 22, SNEAK = 31;   // skills as the game numbers its actor values
Costs hitCost{"hits"}, detectionCost{"detection"}, screenCost{"screen"};

// ---------------------------------------------------------------- the Unreal thread: settings and the screen

// The numbers of the detection formula that stay the game's. Read once, before the first detection can use them.
stealth::Ambient ambient;
stealth::Numbers stock;   // what every pair without the hero keeps
std::atomic<bool> ambientReady{false};
bool detectionHooked;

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
    for (const auto& row : stealth::POSTURES) {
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

HudObject notices{"/Script/Altar.VHUDSubtitleViewModel", nullptr};

// The game's line «Sneak attack for {MultiplierValue}x damage!» in the player's language, with a fraction where there is one.
void announceSneak(void* hundredths) {
    Measure measure{screenCost};
    char text[512]{};
    if (sdk->ue->textFromKey("LOC_ME_SneakDamageMultiplier", text, sizeof text, nullptr) != MSPR_OK) return;
    std::string line = text;
    const std::string slot = "{MultiplierValue}";
    const auto at = line.find(slot);
    auto* model = notices.get();
    if (at == std::string::npos || !model) {
        sdk->logf(owner, "no place for the line of a sneak attack: text «%s», view model %d", text, model != nullptr);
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
    else sdk->logf(owner, "line «%s»", line.c_str());
    sdk->ue->textRelease(&notice.text);
}

void world(void*, const MsprEvent* event) {
    const auto* change = static_cast<const MsprWorldChange*>(event->data);
    if (!change || change->phase != MSPR_WORLD_READY) return;
    if (detectionHooked && !ambientReady.load(std::memory_order_relaxed)) readSettings();
    notices.get();   // found behind the loading screen, not in the middle of a fight
}

// ---------------------------------------------------------------- the TES thread: the rules

float skill(void* actor, uint32_t code) {
    MsprActorValue value{};
    value.size = sizeof value;
    return sdk->rules->actorValue(actor, code, &value) == MSPR_OK ? value.current : 0.0f;
}

// The game's line about a sneak attack holds a whole number, 2.58 would read as 3. The hit rule and the line come one after
// the other in the same function of the game, so a multiplier with a fraction waits here for its line and gets ours instead.
using ShowMessage = uint64_t (*)(void* message, void* icon, int flag, float seconds);
ShowMessage showMessage;
float unsaid;   // the TES thread only
constexpr uint32_t SHOW_MESSAGE = 0x656C6B0, SNEAK_LINE = 0x65A57F4;
bool sayFraction(uintptr_t caller) {
    if (!(unsaid > 0) || caller != SNEAK_LINE) return false;
    const auto hundredths = uintptr_t(unsaid * 100 + 0.5f);
    unsaid = 0;
    return sdk->ue->runOnGameThread(announceSneak, reinterpret_cast<void*>(hundredths)) == MSPR_OK;
}
uint64_t onMessage(void* message, void* icon, int flag, float seconds) {
    return sayFraction(reinterpret_cast<uintptr_t>(_ReturnAddress()) - sdk->gameBase) ? 0 : showMessage(message, icon, flag, seconds);
}

// Unreal looks the multiplier up at the impact by the weapon in the hand. When that is no longer the bow, the game
// takes the shot as a sneak attack and multiplies it by 1.
void onSneakAttack(void*, MsprRuleCall* call) {
    if (!MSPR_RULE_HAS(call, MsprRuleHit, sneakMult)) return;
    auto& hit = *as<MsprRuleHit>(call);
    if (hit.kind != MSPR_HIT_BOW && hit.kind != MSPR_HIT_MELEE && hit.kind != MSPR_HIT_HAND) return;
    Measure measure{hitCost};
    const float before = hit.sneakMult, sneak = skill(hit.attacker, SNEAK);
    hit.sneakMult = stealth::sneakAttack(before, sneak, hit.kind == MSPR_HIT_BOW);
    unsaid = showMessage && hit.sneakMult != std::floor(hit.sneakMult) ? hit.sneakMult : 0;
    sdk->logf(owner, "sneak attack kind %u Sneak %.0f x%.2f -> x%.2f", hit.kind, sneak, before, hit.sneakMult);
}

// Without this place the numbers still count, only the game's line rounds them.
void watchMessages() {
    static constexpr uint8_t STOCK[35] = {0x48,0x89,0x6c,0x24,0x10,0x48,0x89,0x74,0x24,0x18,0x57,0x48,0x83,0xec,0x40,0x0f,0x29,
        0x74,0x24,0x30,0x41,0x8b,0xf8,0x0f,0x57,0xf6,0x48,0x8b,0xf2,0x0f,0x2f,0xde,0x48,0x8b,0xe9};
    static constexpr uint8_t LENGTHS[] = {5, 5, 1, 4, 5, 3, 3, 3, 3, 3};
    const auto spec = place("the line of a sneak attack", SHOW_MESSAGE, reinterpret_cast<void*>(&onMessage), &showMessage, STOCK, LENGTHS);
    MsprHook* hook{};
    auto status = sdk->hookCreate(&spec, &hook);
    if (status == MSPR_OK) status = sdk->hookInstall(&hook, 1);
    if (status == MSPR_OK) return;
    showMessage = nullptr;
    sdk->logf(owner, "the line of a sneak attack keeps its whole number, %s", sdk->statusName(status));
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
        multiplier = hidden ? stealth::spellMultiplier(destruction, sneak) : 1.0f;
        sdk->logf(owner, "spell %08X on a target: sneaking %u seen %u Destruction %.0f Sneak %.0f -> x%.2f",
            e.itemFormId, state.sneaking, state.seen, destruction, sneak, multiplier);
        // An area spell reaches many targets at once: one line for them.
        static Clock::time_point quiet{};
        if (multiplier > 1 && Clock::now() >= quiet) {
            quiet = Clock::now() + std::chrono::milliseconds(500);
            sdk->ue->runOnGameThread(announceSneak, reinterpret_cast<void*>(uintptr_t(multiplier * 100 + 0.5f)));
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
    const stealth::Pair pair{d.distance, d.observerSneak, d.targetSneak, d.lightValue, d.chameleon, d.blindness, d.boots,
        d.visibility != 0, is(MSPR_DETECT_MOVING), is(MSPR_DETECT_SNEAKING), is(MSPR_DETECT_RUNNING),
        is(MSPR_DETECT_IN_COMBAT), is(MSPR_DETECT_ATTACK), is(MSPR_DETECT_UNDERWATER), is(MSPR_DETECT_SLEEPING),
        is(MSPR_DETECT_OUTSIDE)};
    const bool loop = is(MSPR_DETECT_FRESH);
    if (!(call->who & MSPR_RULE_WHO_TARGET)) {
        d.level = stealth::noticed(stock, ambient, pair, loop);
        return;
    }
    // In a fight the game tells its formula that nobody sneaks. The hero's boots and pose are still his own.
    bool crouched = pair.sneaking;
    if (pair.inCombat && !crouched) {
        MsprActorState state{};
        state.size = sizeof state;
        crouched = sdk->rules->actorState(d.target, nullptr, &state) == MSPR_OK && state.sneaking;
    }
    d.level = stealth::noticed(stealth::posture(crouched, !pair.running), ambient, pair, loop, stealth::herosStealth(ambient, pair));
}
}  // namespace

MSPR_MOD_EXPORT int MsprSdkModInit(const MsprSdkApi* api, MsprMod* self) {
    if (!MSPR_API_COMPATIBLE(api) || !MSPR_RULES_HAS(api->rules, actorValue)) return 1;
    sdk = api;
    owner = self;
    if (api->gameTimeDateStamp == GAME_BUILD) watchMessages();
    else api->logf(self, "another build of the game: its line about a sneak attack keeps a whole number");
    static MsprSubscription* worlds;
    if (api->subscribe(MSPR_EVENT_WORLD, world, nullptr, &worlds) != MSPR_OK) return 1;
    // Each rule stands on its own: one place the game or another program refuses does not take the others along.
    const struct { uint32_t point, side; MsprRuleHandler handler; const char* name; } rules[] = {
        {MSPR_RULE_SNEAK_ATTACK, MSPR_RULE_PLAYER_ACTOR, onSneakAttack, "sneak attacks"},
        {MSPR_RULE_EFFECT, MSPR_RULE_PLAYER_ACTOR, onEffect, "hidden spells"},
        {MSPR_RULE_DETECTION, 0, onDetection, "detection"},
    };
    for (const auto& rule : rules) {
        MsprRuleHook* hook{};
        const auto status = api->rules->hook(rule.point, MSPR_RULE_BEFORE | rule.side, rule.handler, nullptr, &hook);
        if (status != MSPR_OK) api->logf(self, "%s: the game's own numbers stay, %s", rule.name, api->statusName(status));
        else if (rule.handler == onDetection) detectionHooked = true;
    }
    api->logf(self, "KrinikOblivionStealth 1.0.0 build %u %s API=%u", unsigned(KOMP_BUILD), KOMP_TIME, api->version);
    return 0;
}
