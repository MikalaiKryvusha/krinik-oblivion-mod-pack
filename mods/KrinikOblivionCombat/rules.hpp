// KrinikOblivionCombat: which arrow went into a head, and which of the game's two hits of an arrow counts. No game, no SDK,
// so test_combat_handlers.cpp runs it on two threads. The idea of the headshot is that of Bow Headshot UE4SS by zkan
// (Nexus 2745), nothing here is taken from it.
#pragma once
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

}  // namespace combat
