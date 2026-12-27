// R9. Compile twice with the same SDK and build_info.h as the modules.
// Include mods/common, mods/KrinikOblivionDeleteSpells and the SDK on the include path.
// Define TEST_MAGIC for the Magic callbacks. Without it this checks Combat.
// Observe the real RAII timer without requiring the new counter symbols in the baseline.
#include "krinik_mspr.hpp"
#include <iostream>

static Costs* observed{};
struct ObservedTimer : Measure {
    explicit ObservedTimer(Costs& source) : Measure{source} { observed = &source; }
};

#define Measure ObservedTimer
#ifdef TEST_MAGIC
#include "../../KrinikOblivionDeleteSpells/magic.cpp"
#else
#include "../../KrinikOblivionCombat/combat.cpp"
#endif
#undef Measure

int main() {
    MsprSdkApi api{};
    MsprUeApi ue{};
    api.ue = &ue;
    sdk = &api;
    ue.isGameThread = [] { return 1; };
    ue.weakGet = [](const MsprWeak*) -> MsprUObject* { return nullptr; };
    ue.findClass = [](const char*, MsprUClass**) -> MsprStatus { return MSPR_E_NOT_FOUND; };
#ifdef TEST_MAGIC
    const char* label = "Magic properties";
    const unsigned count = 2;
    MsprCall event{};
    event.context = reinterpret_cast<MsprUObject*>(&event);
    ue.isGameThread = [] { return 0; };
    magic_ui::properties(nullptr, &event);
    if (observed) return 3;
    ue.isGameThread = [] { return 1; };
    // Empty menu, then a missing property. Both early exits cost work on the game thread.
    magic_ui::properties(nullptr, &event);
    event.context = nullptr;
    magic_ui::properties(nullptr, &event);
#else
    const char* label = "weapon key frames";
    const unsigned count = 4;
    framesLeft = 4;
    unsigned releases = 0;
    finger = reinterpret_cast<MsprSubscription*>(&releases);
    api.unsubscribe = [](MsprSubscription* h) -> MsprStatus {
        ++*reinterpret_cast<unsigned*>(h);
        return MSPR_OK;
    };
    for (unsigned i = 0; i < count; ++i) letGo(nullptr, nullptr);
    if (framesLeft || finger || releases != 1) return 4;
#endif
    if (!observed || std::strcmp(observed->label, label) || observed->count != count ||
        observed->sum < observed->worst || observed->worst < 0) {
        std::cerr << "FAIL missing callback cost: " << label << "\n";
        return 2;
    }
    std::cout << label << " calls=" << count << " total_us=" << observed->sum
              << " max_us=" << observed->worst << "\n";
    return 0;
}
