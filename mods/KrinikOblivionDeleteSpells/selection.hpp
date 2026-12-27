#pragma once
#include <string>

namespace magic_ui {
struct Selection {
    int index{-1};
    std::string name;

    void clear() { index = -1; name.clear(); }

    bool capture(int inventoryIndex, unsigned category, unsigned type, std::string text) {
        clear();
        // TES owns the final identity and protected spell checks, including the starting heal.
        if (inventoryIndex <= 0 || category != 4 || type == 8 || text.empty()) return false;
        index = inventoryIndex;
        name = std::move(text);
        return true;
    }

    bool matches(int selected, bool active, bool wheel, bool sameItem) const {
        return index > 0 && selected == index && active && !wheel && sameItem;
    }
};

inline bool chord(bool leftShift, bool otherModifier, bool backAndAccept) {
    return (leftShift && !otherModifier) || backAndAccept;
}
}  // namespace magic_ui
