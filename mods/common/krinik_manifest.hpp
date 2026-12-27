// SDK 39, MsprModManifest. Preserve the stamped build in version[3] and the
// local calendar day in releaseDate. No file parsing or initialization at runtime.
#pragma once

namespace krinik_manifest {
enum Category : unsigned short { Interface = 4, Gameplay = 8, Magic = 9 };

consteval unsigned releaseDate() {
    constexpr char stamp[] = KOMP_TIME;
    static_assert(sizeof stamp > 10 && stamp[4] == '-' && stamp[7] == '-');
    unsigned result = 0;
    for (unsigned i = 0; i < 10; ++i) {
        if (i == 4 || i == 7) continue;
        if (stamp[i] < '0' || stamp[i] > '9') throw "Expected an ISO date in KOMP_TIME";
        result = result * 10 + static_cast<unsigned>(stamp[i] - '0');
    }
    return result;
}
}  // namespace krinik_manifest

// The SDK's FULL_RU convenience macro always emits build zero.
#define KRINIK_MANIFEST(id_, name_, major_, minor_, patch_, category_, desc_, needs_, conflicts_, ru_) \
    MSPR_MOD_EXPORT const MsprModManifest MsprSdkModManifest = { \
        sizeof(MsprModManifest), MSPR_MOD_MANIFEST_MAGIC, MSPR_API_VERSION, MSPR_API_VERSION, \
        {major_, minor_, patch_, KOMP_BUILD}, id_, name_, "Krinik", \
        krinik_manifest::category_, 0, 0, krinik_manifest::releaseDate(), desc_, needs_, conflicts_, ru_ \
    }
