// One owner of the speed of the world and its two causes: a kill and the open shortcut wheel. No engine in here, test_speed_owner.cpp walks it without the game.
//
// The world is slowed when the first cause comes and gets its speed back when the last one has gone. So a wheel that closes does not cut the slowing of a kill short,
// and a kill that ends does not let the world run while the wheel is open. Two mods used to do this side by side, each undid the other (KUMM ideas/oblivion/nexus-1201.md).
// [NOT-TESTED in the game] The walks without it: test_speed_owner.py
#pragma once
#include <chrono>

namespace slowmotion {
using Clock = std::chrono::steady_clock;
constexpr auto killLasts = std::chrono::milliseconds(700);
enum Cause : unsigned { Kill = 1, Wheel = 2 };

// World: bool watch()     ensure a live frame callback before changing speed
//        void unwatch()   release it once no restoration is owed
//        bool take()      the world runs at our speed now. False: it had another speed than the normal one, nothing was changed
//        bool giveBack()  nothing of ours is left in the speed. False: it could not be written, ask again
template<class World>
struct SpeedOwner {
    World& world;
    unsigned causes{};
    bool held{};                // the world has our speed, or still owes the way back
    Clock::time_point until{};  // the end of the kill

    // A second kill inside the first one changes nothing: the effects do not add up.
    bool begin(Cause cause, Clock::time_point now) {
        if (causes & cause) return false;
        if (!world.watch()) return false;
        if (!held && !world.take()) {
            world.unwatch();
            return false;
        }
        held = true;
        causes |= cause;
        if (cause == Kill) until = now + killLasts;
        return true;
    }
    void end(Cause cause) { causes &= ~static_cast<unsigned>(cause); settle(); }
    void tick(Clock::time_point now) {
        if ((causes & Kill) && now >= until) causes &= ~static_cast<unsigned>(Kill);
        settle();
    }
    // A save of the same world was loaded: the key that opened the wheel may never be heard again.
    void stop() { causes = 0; settle(); }
    // The world itself is gone and its speed with it. The next one starts at its own.
    void forget() { causes = 0; held = false; world.unwatch(); }
    // Keep the subscription while the wheel is open so a failed restoration can retry.
    // Only a timed kill or an outstanding restoration needs work in the callback.
    bool needsFrames() const { return (causes & Kill) || (held && !causes); }

private:
    void settle() {
        if (held && !causes && world.giveBack()) held = false;
        if (!held) world.unwatch();
    }
};
} // namespace slowmotion
