// KrinikOblivionCombat: the arithmetic of the three rules. No game, no SDK, no state, so the offline test can compare
// it with the game's own machine code (test_rules.py).
//
// Numbers come from the authors of the mods this module replaces:
//   Better Sneak 3.5 by priler (Nexus 1921)          the four rows of POSTURES
//   SpellSneak 1.0.3 (Nexus 4498)                    spellMultiplier
// The arrow in the head is our own: which arrow it is, what it does and that it stays there.
#pragma once
#include <algorithm>
#include <atomic>
#include <cstdint>

namespace combat {

// An arrow in the head deals double damage, on top of a sneak attack too.
constexpr float HEADSHOT = 2.0f;

// The game's own question about a bone: is there «head» in its name, whatever the case. People have «head», many
// creatures «Head_M».
inline bool isHead(const char* bone) {
    for (; *bone; ++bone) {
        const char* a = bone;
        const char* b = "head";
        while (*b && (*a | 0x20) == *b) ++a, ++b;
        if (!*b) return true;
    }
    return false;
}

// Arrows between two threads: Unreal writes one down before its hit is counted, the TES side takes it when it counts
// the damage. Only Unreal's game thread calls sent().
class ArrowsInHeads {
    static constexpr unsigned SIZE = 16;
    std::atomic<const void*> slots[SIZE]{};
    unsigned next{};
public:
    // The game uses the memory of an arrow again, so every arrow first clears what an earlier one has left.
    void sent(const void* arrow, bool head) {
        take(arrow);
        if (head) slots[next++ % SIZE].store(arrow, std::memory_order_release);
    }
    bool take(const void* arrow) {
        if (!arrow) return false;
        for (auto& slot : slots) {
            const void* mine = arrow;
            if (slot.compare_exchange_strong(mine, nullptr, std::memory_order_acq_rel)) return true;
        }
        return false;
    }
};

// The TES side has physics of its own and can count an arrow before Unreal has it at the body. Such a hit waits here
// until Unreal has named the bone. Nothing is lost and nothing counts twice: a waiting hit is either counted by the TES
// side after the answer, or dropped because Unreal's own hit of the same arrow is on its way.
struct Touch {
    void* arrow;     // TES references
    void* target;
    void* shooter;
    float point[3], normal[3];
    int64_t since;   // when it began to wait, the caller's clock
};
class WaitingHits {
    // The low two bits say how far a place is, the rest counts its uses, so an old answer never meets a new hit.
    enum : uint32_t { FREE, ASKED, ANSWERED, DROPPED, STEP };
    static uint32_t phase(uint32_t s) { return s & 3; }
public:
    struct Place {
        std::atomic<uint32_t> state{};
        Touch touch{};
    };
private:
    static constexpr unsigned SIZE = 8;
    Place places[SIZE];
    unsigned used{};   // the TES thread only
public:
    // The TES thread. The place to ask Unreal about, nullptr when all are taken: then the hit does not wait.
    Place* put(const Touch& touch) {
        for (auto& p : places) {
            const uint32_t s = p.state.load(std::memory_order_acquire);
            if (phase(s) != FREE) continue;
            p.touch = touch;
            p.state.store(s + ASKED, std::memory_order_release);
            ++used;
            return &p;
        }
        return nullptr;
    }
    bool waits(const void* arrow) const {
        if (!used) return false;
        for (const auto& p : places)
            if (phase(p.state.load(std::memory_order_acquire)) != FREE && p.touch.arrow == arrow) return true;
        return false;
    }
    // The TES thread, every tick: counts what is answered, forgets what is dropped.
    template <class Count>
    void release(Count count) {
        if (!used) return;
        for (auto& p : places) {
            uint32_t s = p.state.load(std::memory_order_acquire);
            if (phase(s) != ANSWERED && phase(s) != DROPPED) continue;
            const Touch touch = p.touch;
            // Unreal may drop it at this very moment, never the other way round.
            while (!p.state.compare_exchange_weak(s, (s & ~3u) + STEP, std::memory_order_acq_rel)) {}
            --used;
            if (phase(s) == ANSWERED) count(touch);
        }
    }
    // Unreal's game thread. An asked place changes only there.
    static bool asked(const Place& p) { return phase(p.state.load(std::memory_order_acquire)) == ASKED; }
    static void answer(Place& p) { p.state.fetch_add(ANSWERED - ASKED, std::memory_order_acq_rel); }
    // Drops the waiting hit of one arrow, or all of them when the world goes. How many there were.
    unsigned drop(const void* arrow) {
        unsigned dropped = 0;
        for (auto& p : places) {
            uint32_t s = p.state.load(std::memory_order_acquire);
            if ((phase(s) == ASKED || phase(s) == ANSWERED) && (!arrow || p.touch.arrow == arrow))
                dropped += p.state.compare_exchange_strong(s, s | DROPPED, std::memory_order_acq_rel);
        }
        return dropped;
    }
};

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
