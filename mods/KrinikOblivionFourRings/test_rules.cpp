// The rules of the four rings against the rule of the game, every state and every order. cl /std:c++20 /EHsc test_rules.cpp
#include <cstdlib>
#include <cstring>
#include "rules.hpp"
using namespace rings;

#define CHECK(x) do { if (!(x)) { printf("FAIL line %d: %s\n", __LINE__, #x); std::exit(1); } } while (0)

// Actor::AddWornItem 659F577 to 659F7FD, 1.512.105.0: own is the hand of the record, the answers are those of 6649B80. -1: the game would take a ring off.
int hand(int own, bool right, bool left) {
    if (right && left) return -1;
    if (own == 1 && left) return 0;
    return right ? 1 : own;
}

int main() {
    int states = 0;
    // Every state of the hands below four, for a record of either hand: put on, nothing taken off, never three on a hand.
    for (int r = 0; r <= fingers; ++r)
        for (int l = 0; l <= fingers; ++l)
            for (int own = 0; own < hands && r + l < most; ++own, ++states) {
                const Count worn{{r, l}};
                const int to = hand(own, taken(worn, 0), taken(worn, 1));
                CHECK(to >= 0 && worn.hand[to] < fingers);
                if (!r || !l) CHECK(to == hand(own, r > 0, l > 0));     // a bare hand: exactly the answer of the game
            }
    CHECK(states == 16);
    CHECK(taken({{2, 2}}, 0) && taken({{2, 2}}, 1));                    // four: the game may replace, when a script insists

    // The third ring takes the new finger, the first keeps its own.
    Fingers f = placed({}, {{10, 0}, {0, 0}});
    CHECK((f == Fingers{{{10, 0}, {0, 0}}}));
    f = placed(f, {{10, 0}, {20, 0}});
    f = placed(f, {{30, 10}, {20, 0}});                                 // the bag names the new one first
    CHECK((f == Fingers{{{10, 30}, {20, 0}}}));
    f = placed(f, {{30, 10}, {20, 40}});
    CHECK((f == Fingers{{{10, 30}, {20, 40}}}));
    // One comes off: its finger alone is bare, the next one takes it.
    f = placed(f, {{30, 0}, {20, 40}});
    CHECK((f == Fingers{{{0, 30}, {20, 40}}}));
    f = placed(f, {{50, 30}, {20, 40}});
    CHECK((f == Fingers{{{50, 30}, {20, 40}}}));
    // Two of one record on a hand are two rings, and one of them comes off.
    f = placed({}, {{7, 7}, {0, 0}});
    CHECK((f == Fingers{{{7, 7}, {0, 0}}}));
    f = placed(f, {{7, 0}, {0, 0}});
    CHECK((f == Fingers{{{7, 0}, {0, 0}}}));
    // The save: what was written puts the same rings back, whatever the order of the bag.
    char text[textSize];
    const Fingers kept{{{0x10, 0xFF000824}, {0, 0x3801F}}};
    write(kept, text);
    CHECK(!std::strcmp(text, "00000010 FF000824 00000000 0003801F"));
    Fingers back;
    CHECK(read(text, back) && back == kept);
    CHECK((placed(back, {{0xFF000824, 0x10}, {0x3801F, 0}}) == kept));
    CHECK(!read("", back) && !read("1 2 3", back) && !read("1 2 3 4 5", back) && back == kept);
    puts("rules of the rings: ALL PASS");
}
