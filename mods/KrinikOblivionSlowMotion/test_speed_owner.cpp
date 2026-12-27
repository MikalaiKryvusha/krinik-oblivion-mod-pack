// The owner of the speed through the cases of KUMM testcases/TC_komp_wheel_slow.md, a model of the world in place of the game. test_speed_owner.py compiles and runs it.
#include <cmath>
#include <cstdio>
#include <initializer_list>
#include "speed_owner.hpp"

using namespace slowmotion;
using std::chrono::milliseconds;

namespace {
// The rules of slow_motion.cpp: take only a world at its normal speed, never undo the speed another mod has written.
struct Model {
    float speed = 1.f;
    bool stuck = false;     // a write fails
    int writes = 0;
    bool refuse = false, watching = false;
    int subscriptions = 0;
    bool watch() {
        if (watching) return true;
        if (refuse) return false;
        watching = true;
        ++subscriptions;
        return true;
    }
    void unwatch() { watching = false; }
    bool take() {
        if (std::abs(speed - 1.f) > 1e-4f || stuck) return false;
        speed = 0.1f; ++writes;
        return true;
    }
    bool giveBack() {
        if (std::abs(speed - 0.1f) > 1e-4f) return true;
        if (stuck) return false;
        speed = 1.f; ++writes;
        return true;
    }
};
int failed = 0;
struct Walk {
    const char* name;
    Model world;
    SpeedOwner<Model> owner{world};
    Clock::time_point now{};
    explicit Walk(const char* text) : name(text) {}
    void wait(int ms) { now += milliseconds(ms); if (world.watching && owner.needsFrames()) owner.tick(now); }
    void want(float speed, bool frames, const char* when) {
        if (std::abs(world.speed - speed) < 1e-4f && owner.needsFrames() == frames) return;
        ++failed;
        std::printf("FAIL %s: %s, speed %.1f for %.1f, frames %d for %d\n", name, when, world.speed, speed, owner.needsFrames(), frames);
    }
};
} // namespace

int main() {
    for (Cause cause : {Kill, Wheel}) {
        Walk w("frame subscription refused");
        w.world.refuse = true;
        if (w.owner.begin(cause, w.now) || w.world.writes || w.world.watching || w.owner.held || w.owner.causes) {
            ++failed;
            std::printf("FAIL %s: accepted cause %u without a callback\n", w.name, unsigned(cause));
        }
        w.want(1, false, "refused");
        w.world.refuse = false;
        if (!w.owner.begin(cause, w.now) || !w.world.watching) ++failed;
        if (cause == Kill) w.wait(700); else w.owner.end(Wheel);
        w.want(1, false, "retry completed");
        if (w.world.watching || w.world.subscriptions != 1) ++failed;
    }
    { Walk w("repeated release restores before the next frame");
      w.owner.begin(Wheel, w.now);
      w.world.stuck = true;
      w.owner.end(Wheel);
      w.want(.1f, true, "failed return");
      if (!w.world.watching) ++failed;
      w.world.stuck = false;
      w.owner.end(Wheel);
      w.want(1, false, "second release");
      if (w.world.watching || w.world.writes != 2) ++failed; }
    { Walk w("one subscription for overlapping causes");
      w.owner.begin(Wheel, w.now);
      w.world.refuse = true;
      if (!w.owner.begin(Kill, w.now)) ++failed;
      w.owner.end(Wheel); w.owner.end(Wheel);
      w.wait(699); w.want(.1f, true, "kill still active");
      if (!w.world.watching || w.world.subscriptions != 1) ++failed;
      w.wait(1); w.want(1, false, "kill expired");
      if (w.world.watching) ++failed; }
    { Walk w("foreign speed releases the unused subscription");
      w.world.speed = .5f;
      if (w.owner.begin(Wheel, w.now) || w.world.watching || w.world.writes) ++failed; }
    { Walk w("a kill"); w.owner.begin(Kill, w.now); w.want(.1f, true, "after the blow"); w.wait(690); w.want(.1f, true, "at 0.69 s"); w.wait(20); w.want(1, false, "at 0.71 s"); }
    { Walk w("the wheel"); w.owner.begin(Wheel, w.now); w.want(.1f, false, "open"); w.wait(60000); w.want(.1f, false, "open for a minute"); w.owner.end(Wheel); w.want(1, false, "closed"); }
    { Walk w("the wheel inside a kill"); w.owner.begin(Kill, w.now); w.wait(300); w.owner.begin(Wheel, w.now); w.wait(500); w.want(.1f, false, "the kill is over, the wheel is open");
      w.owner.end(Wheel); w.want(1, false, "closed"); }
    { Walk w("the wheel closes before the kill is over"); w.owner.begin(Kill, w.now); w.wait(100); w.owner.begin(Wheel, w.now); w.wait(200); w.owner.end(Wheel); w.want(.1f, true, "at 0.3 s");
      w.wait(410); w.want(1, false, "at 0.71 s"); }
    { Walk w("a kill with the wheel open"); w.owner.begin(Wheel, w.now); w.wait(1000); w.owner.begin(Kill, w.now); w.want(.1f, true, "both"); w.wait(710); w.want(.1f, false, "the kill is over");
      w.owner.end(Wheel); w.want(1, false, "closed"); }
    { Walk w("a second kill does not make it longer"); w.owner.begin(Kill, w.now); w.wait(400); w.owner.begin(Kill, w.now); w.wait(310); w.want(1, false, "0.71 s after the first"); }
    { Walk w("a load of the same world with the wheel open"); w.owner.begin(Wheel, w.now); w.owner.stop(); w.want(1, false, "loaded"); w.owner.end(Wheel); w.want(1, false, "the key is let go later");
      w.owner.begin(Wheel, w.now); w.want(.1f, false, "opened again"); w.owner.end(Wheel); w.want(1, false, "closed again"); }
    { Walk w("another world with the wheel open"); w.owner.begin(Wheel, w.now); w.owner.forget(); w.world = {}; w.want(1, false, "the new world"); w.owner.end(Wheel); w.want(1, false, "the key is let go there");
      if (w.world.writes) { ++failed; std::printf("FAIL %s: the new world was written to\n", w.name); } }
    { Walk w("the key is heard twice"); w.owner.begin(Wheel, w.now); w.owner.begin(Wheel, w.now); w.owner.end(Wheel); w.want(1, false, "let go once"); w.owner.end(Wheel); w.want(1, false, "let go twice");
      if (w.world.writes != 2) { ++failed; std::printf("FAIL %s: %d writes for 2\n", w.name, w.world.writes); } }
    { Walk w("another mod has its own speed"); w.world.speed = .5f; w.owner.begin(Wheel, w.now); w.want(.5f, false, "the wheel"); w.owner.end(Wheel); w.want(.5f, false, "closed"); }
    { Walk w("another mod takes over"); w.owner.begin(Wheel, w.now); w.world.speed = .3f; w.owner.end(Wheel); w.want(.3f, false, "closed"); w.world.speed = 1; w.owner.begin(Kill, w.now); w.want(.1f, true, "a kill after it"); }
    { Walk w("the way back fails for a while"); w.owner.begin(Wheel, w.now); w.world.stuck = true; w.owner.end(Wheel); w.want(.1f, true, "stuck"); w.wait(16); w.want(.1f, true, "stuck still");
      w.world.stuck = false; w.wait(16); w.want(1, false, "a frame later"); }
    { Walk w("the wheel opens while the way back is owed"); w.owner.begin(Wheel, w.now); w.world.stuck = true; w.owner.end(Wheel); w.world.stuck = false; w.owner.begin(Wheel, w.now); w.wait(5000);
      w.want(.1f, false, "open"); w.owner.end(Wheel); w.want(1, false, "closed"); }
    std::printf(failed ? "%d wrong\n" : "every walk ends right\n", failed);
    return failed != 0;
}
