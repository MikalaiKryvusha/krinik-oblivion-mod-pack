#pragma once
// Offline birth adapter for the fixed-base readers in cases 255 and 256.
// Not a save format. A wounded actor requires a separate restoration path.
#include "mob_init.hpp"

namespace komp::birth {
struct NumericInit {
    std::int16_t level;
    std::array<std::uint8_t,8> attributes;
    std::array<std::uint16_t,3> resources;
    std::array<std::uint8_t,3> skills;
    std::uint16_t attack;
    struct Difference { unsigned actorValue; float amount; };
    std::array<Difference,6> differences;
    unsigned count;
};

// Only for a fresh, private actor with no previous modifiers. Never truncate
// the wide source to make it fit. The low-process integer consumer adds a
// float to a float and converts the sum to a signed 32-bit integer.
inline std::optional<NumericInit> numericInput(const MobInit& m) noexcept {
    const auto& r=m.maximum;
    if (!m.life.level || m.life.level>32767 || m.traits.flags&128u ||
        m.attack>UINT16_MAX || !r.health || m.current.health!=r.health ||
        m.current.magicka!=r.magicka || m.current.fatigue!=r.fatigue) return {};
    NumericInit out{};
    out.level=static_cast<std::int16_t>(m.life.level);
    out.attack=static_cast<std::uint16_t>(m.attack);
    for (std::size_t i=0;i<out.attributes.size();++i) {
        if (m.traits.attributes[i]>UINT8_MAX) return {};
        out.attributes[i]=static_cast<std::uint8_t>(m.traits.attributes[i]);
    }
    const auto split=[&out](unsigned key, UID value, unsigned low) {
        if (value==low) return true;
        if (value>INT32_MAX) return false;
        const float delta=static_cast<float>(value-low);
        const float total=static_cast<float>(low)+delta;
        if (static_cast<UID>(delta)!=value-low || static_cast<UID>(total)!=value) return false;
        out.differences[out.count++]={key,delta};
        return true;
    };
    const UID wide[]={r.health,r.magicka,r.fatigue};
    const unsigned skills[]={m.combat,m.magic,m.stealth};
    // The creature reader reduces the 21 skill keys to these three owners.
    constexpr unsigned group[]={12,19,26};
    for (unsigned i=0;i<3;++i) {
        const auto raw=static_cast<std::uint16_t>(std::min<UID>(wide[i],UINT16_MAX));
        if (!split(8+i,wide[i],raw)) return {};
        out.resources[i]=raw;
    }
    for (unsigned i=0;i<3;++i) {
        const auto raw=static_cast<std::uint8_t>(skills[i]%256);
        if (!split(group[i],skills[i],raw)) return {};
        out.skills[i]=raw;
    }
    return out;
}
} // namespace komp::birth
