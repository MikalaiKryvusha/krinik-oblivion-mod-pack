// KrinikOblivionStealth: the arithmetic of the three rules. No game, no SDK, no state, so test_stealth.py can compare it
// with the game's own machine code.
//
// Numbers come from the authors of the mods this module replaces:
//   Better Sneak 3.5 by Priler (Nexus 1921)          the four rows of POSTURES
//   SpellSneak 1.0.3 by AddieCat (Nexus 4498)        spellMultiplier, three times the damage at 100 and 100
// worth() is our own: what a point of the hero's skill brings, one formula in place of all steps and limits.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace stealth {

// What a skill of the hero is worth: 0 at 0, 100 at 100, every point a little less than the one before, no ceiling.
// 25 -> 32.2, 50 -> 58.5, 200 -> 158.5, 400 -> 232.2. With another scale the 100 is reached at that skill.
inline float worth(float skill, float scale = 100.0f) {
    return 100.0f * std::log2(1.0f + std::max(0.0f, skill) / scale);
}

// A spell from hiding: both skills count alike, at 100 and 100 three times the damage.
inline float spellMultiplier(float destruction, float sneak) {
    return 1.0f + (worth(destruction) + worth(sneak)) / 100.0f;
}

// Sneak attacks of the game (DT_WeaponCategorySneakDamageMultipliers of 1.512.105.0): one number for Novice, one for
// everybody from 25 on. Between them and beyond goes the hero's skill. Two-handed weapons and staffs have no bonus there,
// they and any number of another mod stay as they come. A bow whose number got lost on the way takes its own row.
constexpr float SNEAK_ATTACK_SCALE = 100.0f;   // the Sneak at which the game's higher number is reached
struct SneakAttack { float novice, master; };
constexpr SneakAttack SNEAK_ATTACKS[] = {{2, 3}, {5, 8}};   // bow, one hand and fists · dagger
inline float sneakAttack(float games, float sneak, bool bow) {
    if (bow && games <= 1.0f) games = SNEAK_ATTACKS[0].master;
    for (const auto& row : SNEAK_ATTACKS)
        if (games == row.novice || games == row.master)
            return row.novice + (row.master - row.novice) * worth(sneak, SNEAK_ATTACK_SCALE) / 100.0f;
    return games;
}

// The five ranks of the game.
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

// What the target's Sneak does in the formula: the points it holds against the observer's, and how loud its steps are.
struct Stealth { float hides, loudness; };
// The game: points up to 100, loudness by rank. So it stays for everybody but the hero, and for the eyes of all observers.
inline Stealth gamesStealth(const Ambient& a, const Pair& p) {
    return {float(std::min(100, p.targetSneak)), a.sound[p.sneaking ? 1 + rankOf(float(p.targetSneak)) : 0]};
}
// The hero: from the game's Novice to its Master in one curve, which meets both at 0 and at 100 and goes on.
inline Stealth herosStealth(const Ambient& a, const Pair& p) {
    const float skill = worth(float(p.targetSneak)), novice = a.sound[1], master = a.sound[5];
    if (!p.sneaking || !(novice > 0.0f) || !(master > 0.0f)) return {skill, gamesStealth(a, p).loudness};
    return {skill, novice * std::pow(master / novice, skill / 100.0f)};
}

// The game's detection formula (0x65AE210 in 1.512.105.0) with the operations in the game's order: the result is cut
// to a whole number, so another order could give another level.
inline int detectionLevel(const Numbers& n, const Ambient& a, const Pair& p, const Stealth& target) {
    float reach = n.maxDistance;
    if (p.outside) reach *= n.exteriorMult;
    if (p.distance > reach && !p.attack) return 0;
    const float way = (reach - p.distance) / reach;

    float sound = p.running ? n.runningMult : 1.0f;
    sound *= p.moving ? n.bootBase + n.bootMult * float(p.boots) : 0.0f;
    sound += p.inCombat ? n.combatBonus : 0.0f;
    sound *= way;
    sound *= p.sight ? 1.0f : n.soundLosMult;
    sound *= target.loudness;
    sound = std::max(0.0f, sound);

    float light = a.lightMod + float(p.light);
    light *= (p.sight ? 1.0f : 0.0f) * way;
    light *= 100.0f - float(p.blindness);
    light /= 100.0f;
    light *= (100.0f - float(p.chameleon)) / 100.0f;
    light = std::max(0.0f, n.lightMult * light);

    const float seeks = float(std::min(100, p.observerSneak)) * way;
    const float hides = target.hides * (p.sneaking ? 1.0f : 0.0f);
    const float skill = n.skillMult * (seeks - hides);

    if (p.swimming) {
        sound = 0.0f;
        light *= a.swimmingLight;
    }
    if (p.sleeping) light = n.sleepBonus;

    const float level = n.base + sound + light + (p.attack ? n.attackBonus : 0.0f) + skill;
    return level > 0.0f && level < 1.0f ? 1 : int(level);
}
inline int detectionLevel(const Numbers& n, const Ambient& a, const Pair& p) { return detectionLevel(n, a, p, gamesStealth(a, p)); }

// The detection loop (0x66A1C40) asks its formula only about targets within the game's reach and notes -50 for the
// others (iAICombatMinDetection). The module widens that reach once, to the longest of POSTURES, and holds each pair
// to its own reach here. A question from elsewhere in the game knows no such border, the formula answers it with 0.
constexpr int OUT_OF_REACH = -50;
inline int noticed(const Numbers& n, const Ambient& a, const Pair& p, bool loop, const Stealth& target) {
    const float reach = n.maxDistance * (p.outside ? n.exteriorMult : 1.0f);
    return loop && !p.attack && p.distance > reach ? OUT_OF_REACH : detectionLevel(n, a, p, target);
}
inline int noticed(const Numbers& n, const Ambient& a, const Pair& p, bool loop) { return noticed(n, a, p, loop, gamesStealth(a, p)); }

}  // namespace stealth
