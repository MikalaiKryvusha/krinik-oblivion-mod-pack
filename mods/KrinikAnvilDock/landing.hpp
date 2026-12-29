#pragma once
#include <cmath>
#include <cstdint>

namespace landing {
struct Point { double x,y,z; };
struct Pier { Point feet; uint32_t id; };
constexpr Pier quays[]={
    {{-286596.469,49324.801,226.471},0x4C2B},
    {{-287520.378,50539.045,223.220},0x4C56}
};

// Only the two measured arrival capsules. An engine correction on an ordinary
// walk, on another deck, or to a dry destination is outside this adaptation.
inline const Pier* candidate(Point center,Point proposed) {
    if (!(proposed.z<0 && std::isfinite(proposed.z) &&
          std::isfinite(proposed.x) && std::isfinite(proposed.y))) return nullptr;
    for (const auto& pier:quays) {
        const auto p=pier.feet;
        if (std::abs(center.x-p.x)<1 && std::abs(center.y-p.y)<1 &&
            std::abs(center.z-p.z-90)<1) return &pier;
    }
    return nullptr;
}

// The same local ID in a different plugin must never authorize a correction.
inline bool supported(const Pier& pier,uint32_t index,uint32_t ref,uint32_t base,float distance,Point normal,Point hit) {
    return index<0xff && ref==((index<<24)|pier.id) && base==0x14cf7 && distance>0 && distance<=4 &&
           normal.z>.98 && normal.z<=1.001 && std::abs(hit.z-pier.feet.z)<4 &&
           std::abs(hit.x-pier.feet.x)<=31 && std::abs(hit.y-pier.feet.y)<=31;
}
}
