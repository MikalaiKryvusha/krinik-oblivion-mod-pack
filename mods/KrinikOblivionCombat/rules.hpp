// KrinikOblivionCombat: the arithmetic of the three rules. No game, no SDK, no state, so the offline test can compare
// it with the game's own machine code (test_rules.py).
//
// Numbers come from the authors of the mods this module replaces:
//   Better Sneak 3.5 by priler (Nexus 1921)          the four rows of POSTURES
//   SpellSneak 1.0.3 (Nexus 4498)                    spellMultiplier
//   BowHeadshotDamage 2.1.0 (Nexus 2745)             HEADSHOT
#pragma once
#include <algorithm>

namespace combat {

// An arrow in the head. The original adds one more shot, or three to a sneak attack of three: double in both cases.
constexpr float HEADSHOT = 2.0f;

// A quarter for every full 25 points of Destruction and of Sneak, three times the damage at most.
inline float spellMultiplier(float destruction, float sneak) {
    const auto quarters = [](float skill) { return float(int(std::max(0.0f, skill) / 25.0f)) * 0.25f; };
    return std::min(3.0f, 1.0f + quarters(destruction) + quarters(sneak));
}

// Bow sneak attack: which of the game's five numbers (fPerkSneakAttackMarksman<Rank>Mult) the hero's Sneak takes.
inline int rankOf(float skill) {
    return skill < 25 ? 0 : skill < 50 ? 1 : skill < 75 ? 2 : skill < 100 ? 3 : 4;
}

// The numbers of the detection formula a posture changes. Names as in VOblivionInitialSettings, without "Sneak".
struct Numbers {
    float base, bootBase, bootMult, maxDistance, exteriorMult, runningMult, skillMult, soundLosMult, combatBonus,
        lightMult, sleepBonus, attackBonus;
};

// The numbers that stay the game's own.
struct Ambient {
    float sound[6];   // DefaultNonSneakingSoundMult, then Novice .. MasterSneakSoundsMult
    float lightMod;   // DetectionSneakLightMod
    float swimmingLight;
};

// One observer and one target, as the game hands them to its formula.
struct Pair {
    float distance;
    int observerSneak, targetSneak, light, chameleon, blindness, boots;
    int sight, moving, sneaking, running, inCombat, attack, swimming, sleeping, outside;
};

// Better Sneak. Order of the numbers: see Numbers.
constexpr Numbers POSTURES[4] = {
    {-25, 14, 1.5f, 2000, 2.5f, 1.3f, 0.5f, 0.5f, 75, 1.4f, -10, 100},   // on foot
    {-30, 14, 1.5f, 2000, 2.5f, 1.3f, 0.5f, 0.5f, 75, 1.4f, -10, 100},   // on foot, walking
    {-10, 20, 4.0f, 2000, 1.7f, 1.5f, 0.6f, 0.3f, 50, 2.5f, -10, 100},   // sneaking
    {-15, 15, 3.0f, 2000, 1.5f, 1.5f, 0.5f, 0.2f, 50, 2.5f, -15, 100},   // sneaking, walking
};
inline const Numbers& posture(bool sneaking, bool walking) {
    return POSTURES[(sneaking ? 2 : 0) + (walking ? 1 : 0)];
}

// The game's detection formula (0x65AE210 in 1.512.105.0) with the operations in the game's order: the result is cut
// to a whole number, so another order could give another level.
inline int detectionLevel(const Numbers& n, const Ambient& a, const Pair& p) {
    float reach = n.maxDistance;
    if (p.outside) reach *= n.exteriorMult;
    if (p.distance > reach && !p.attack) return 0;
    const float way = (reach - p.distance) / reach;

    float sound = p.running ? n.runningMult : 1.0f;
    sound *= p.moving ? n.bootBase + n.bootMult * float(p.boots) : 0.0f;
    sound += p.inCombat ? n.combatBonus : 0.0f;
    sound *= way;
    sound *= p.sight ? 1.0f : n.soundLosMult;
    sound *= a.sound[p.sneaking ? 1 + rankOf(float(p.targetSneak)) : 0];
    sound = std::max(0.0f, sound);

    float light = a.lightMod + float(p.light);
    light *= (p.sight ? 1.0f : 0.0f) * way;
    light *= 100.0f - float(p.blindness);
    light /= 100.0f;
    light *= (100.0f - float(p.chameleon)) / 100.0f;
    light = std::max(0.0f, n.lightMult * light);

    const float seeks = float(std::min(100, p.observerSneak)) * way;
    const float hides = float(std::min(100, p.targetSneak)) * (p.sneaking ? 1.0f : 0.0f);
    const float skill = n.skillMult * (seeks - hides);

    if (p.swimming) {
        sound = 0.0f;
        light *= a.swimmingLight;
    }
    if (p.sleeping) light = n.sleepBonus;

    const float level = n.base + sound + light + (p.attack ? n.attackBonus : 0.0f) + skill;
    return level > 0.0f && level < 1.0f ? 1 : int(level);
}

// The detection loop (0x66A1C40) asks its formula only about targets within the game's reach and notes -50 for the
// others (iAICombatMinDetection). The module widens that reach once, to the longest of POSTURES, and holds each pair
// to its own reach here. A question from elsewhere in the game knows no such border, the formula answers it with 0.
constexpr int OUT_OF_REACH = -50;
inline int noticed(const Numbers& n, const Ambient& a, const Pair& p, bool loop) {
    const float reach = n.maxDistance * (p.outside ? n.exteriorMult : 1.0f);
    return loop && !p.attack && p.distance > reach ? OUT_OF_REACH : detectionLevel(n, a, p);
}

}  // namespace combat
