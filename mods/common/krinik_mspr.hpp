// What the Mainspring modules of this pack share: the loader's handles, the line about their cost, an object of the HUD and
// a place in the game's code. Every module includes it once in its only source file and has all of it for itself.
#pragma once
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <intrin.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include "msprsdk_ue.h"
#include "msprsdk_rules.h"
#include "build_info.h"

namespace {
using Clock = std::chrono::steady_clock;
const MsprSdkApi* sdk;
MsprMod* owner;
constexpr uint32_t GAME_BUILD = 0xF19077A4;   // Steam 1.512.105.0, the only one whose code is taken by address

// Handler cost, one line a minute per thread that did anything.
struct Costs {
    const char* label;
    unsigned count{};
    double sum{}, worst{};
    Clock::time_point next = Clock::now() + std::chrono::minutes(1);
    void add(Clock::time_point begin) {
        const auto now = Clock::now();
        const double us = std::chrono::duration<double, std::micro>(now - begin).count();
        ++count; sum += us; worst = std::max(worst, us);
        if (now < next) return;
        sdk->logf(owner, "%s count=%u total_us=%.1f max_us=%.1f", label, count, sum, worst);
        count = 0; sum = worst = 0; next = now + std::chrono::minutes(1);
    }
};
struct Measure {
    Costs& costs;
    Clock::time_point begin = Clock::now();
    ~Measure() { costs.add(begin); }
};

const MsprUStruct* layout(MsprUClass* cls) { return reinterpret_cast<const MsprUStruct*>(cls); }


// An object of the HUD. The game keeps one HUD for the whole session, so it is looked up once and again only if lost.
struct HudObject {
    const char* path;
    const char* child;   // a property that has to be filled: a template of the widget has none
    MsprUClass* cls{};
    MsprWeak weak{};
    Clock::time_point retry{};
    MsprUObject* get() {
        if (auto* alive = sdk->ue->weakGet(&weak)) return alive;
        if (Clock::now() < retry) return nullptr;
        retry = Clock::now() + std::chrono::seconds(5);
        if (!cls && (sdk->ue->findClass(path, &cls) != MSPR_OK || !cls)) return nullptr;
        struct Search { HudObject* self; MsprUObject* found; } search{this, nullptr};
        sdk->ue->forEachObject(cls, [](void* user, MsprUObject* object) {
            auto& s = *static_cast<Search*>(user);
            if (sdk->ue->classOf(object) != s.self->cls || object == sdk->ue->defaultObjectOf(s.self->cls)) return 0;
            if (s.self->child && !s.self->field(object)) return 0;
            s.found = object;
            return 1;
        }, &search);
        if (search.found) sdk->ue->weakMake(search.found, &weak);
        return search.found;
    }
    MsprUObject* field(MsprUObject* object) const {
        MsprFProperty* p{};
        MsprUObject* value{};
        if (sdk->ue->findProperty(layout(cls), child, &p) != MSPR_OK || !p) return nullptr;
        return sdk->ue->readProperty(object, p, 0, &value, sizeof value) == MSPR_OK ? value : nullptr;
    }
};

bool call(MsprUObject* object, const char* name, void* parms, uint32_t size) {
    MsprUFunction* fn{};
    MsprFunctionInfo info{};
    info.size = sizeof info;
    return sdk->ue->findFunction(sdk->ue->classOf(object), name, &fn) == MSPR_OK && fn &&
        sdk->ue->functionInfo(fn, &info) == MSPR_OK && info.parmsSize == size &&
        sdk->ue->callFunction(object, fn, parms, size) == MSPR_OK;
}

template <class T>
T* as(MsprRuleCall* call) { return reinterpret_cast<T*>(call); }

// A function of the game's code, by its address and the bytes it has to start with.
template <size_t N, size_t K>
[[maybe_unused]] MsprHookSpec place(const char* name, uint32_t target, void* detour, void* original, const uint8_t (&stock)[N], const uint8_t (&lengths)[K]) {
    MsprHookSpec spec{sizeof spec};
    spec.name = name;
    spec.target = reinterpret_cast<void*>(sdk->gameBase + target);
    spec.detour = detour;
    spec.original = static_cast<void**>(original);
    spec.expected = stock;
    spec.expectedSize = N;
    spec.lengths = lengths;
    spec.lengthCount = K;
    return spec;
}
}  // namespace
