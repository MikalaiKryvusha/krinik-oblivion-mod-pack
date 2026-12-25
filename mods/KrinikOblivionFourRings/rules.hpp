// The rules of the four rings, without the game: which hand is free, which of two rings of a hand sits on which finger. Tested by test_rules.cpp.
#pragma once
#include <cstdint>
#include <cstdio>

namespace rings {
using U = std::uint32_t;
constexpr int hands = 2, fingers = 2, most = hands * fingers;   // hand 0 is the right one, as the mark 1B of the game, hand 1 the left one, 1C
struct Count { int hand[hands]{}; };

// What the game is told when it asks whether a hand has a ring. While one hand is bare the answer is the game's own, so the first two rings go where they
// always went. With a ring on both hands a hand counts as taken only when it wears two. The game then puts the third and the fourth on by its own rule:
// on the hand the record names, else on the other one, and never finds both hands taken before four are worn.
constexpr bool taken(const Count& worn, int hand) { return worn.hand[hand] >= (worn.hand[0] && worn.hand[1] ? fingers : 1); }

// The form on each finger. Finger 0 is the one of the game, finger 1 the new one, 0 is a bare finger.
struct Fingers {
    U at[hands][fingers]{};
    bool operator==(const Fingers&) const = default;
};

// A ring that is still worn on that hand keeps its finger, the others take the free fingers, the game's own first. Two rings of one record are two rings.
inline Fingers placed(const Fingers& before, const U (&worn)[hands][fingers]) {
    Fingers now;
    for (int hand = 0; hand < hands; ++hand) {
        bool used[fingers]{};
        for (int finger = 0; finger < fingers; ++finger)
            for (int i = 0; i < fingers; ++i)
                if (worn[hand][i] && !used[i] && before.at[hand][finger] == worn[hand][i]) {
                    now.at[hand][finger] = worn[hand][i];
                    used[i] = true;
                    break;
                }
        for (int i = 0; i < fingers; ++i)
            for (int finger = 0; finger < fingers && worn[hand][i] && !used[i]; ++finger)
                if (!now.at[hand][finger]) {
                    now.at[hand][finger] = worn[hand][i];
                    used[i] = true;
                }
    }
    return now;
}

// The text the module keeps in the save: right hand, left hand, the finger of the game first.
constexpr std::size_t textSize = most * 9;
inline void write(const Fingers& f, char (&text)[textSize]) {
    snprintf(text, textSize, "%08X %08X %08X %08X", f.at[0][0], f.at[0][1], f.at[1][0], f.at[1][1]);
}
inline bool read(const char* text, Fingers& f) {
    Fingers found;
    char end;
    if (sscanf_s(text, "%8X %8X %8X %8X%c", &found.at[0][0], &found.at[0][1], &found.at[1][0], &found.at[1][1], &end, 1) != most) return false;
    f = found;
    return true;
}
}  // namespace rings
