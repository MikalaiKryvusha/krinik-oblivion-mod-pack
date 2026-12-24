// The actors of a class by the game's own list, for every module of the loader. KUMM bug 287. [NOT-TESTED in the game]
//
// forEachObject of Mainspring 0.6.0 walks through every object of the game, hundreds of thousands, 7 to 13 ms on this machine. Enemy Threat 1.1.4 calls it
// once a second for the creatures the hero has summoned, their bar is green. The game keeps a list for each class, GetAllActorsOfClass of GameplayStatics
// reads it. So this place in the loader's table answers from that list when the class is one of actors. Every other question goes the author's way: another
// class, another thread, no world yet, a refused call.
#pragma once

namespace {
using WholeWalk = decltype(MsprUeApi::forEachObject);
WholeWalk wholeWalk{};
Costs shortWalks{"actors of a class by the game's list"};
MsprUClass* actors{};
MsprUObject* statics{};          // the default object of GameplayStatics
MsprUFunction* allOfClass{};
MsprFProperty* foundList{};      // its OutActors

MsprStatus actorsOfClass(const MsprUClass* kind, MsprObjectVisitor visit, void* user) {
    const auto* ue = sdk->ue;
    auto* here = ue->weakGet(&world);
    if (!kind || !visit || !here || !ue->isGameThread() ||
        !ue->isChildOf(reinterpret_cast<const MsprUStruct*>(kind), layout(actors))) return wholeWalk(kind, visit, user);
    Measure measure{shortWalks};
    struct { MsprUObject* world; const MsprUClass* kind; MsprUObject** found; int32_t count, room; } ask{here, kind, nullptr, 0, 0};
    static_assert(sizeof ask == 0x20);
    const MsprStatus asked = ue->callFunction(statics, allOfClass, &ask, sizeof ask);
    if (asked == MSPR_OK)
        for (int32_t i = 0; i < ask.count; ++i)
            if (ask.found[i] && ue->isValid(ask.found[i]) && visit(user, ask.found[i])) break;
    MsprContainer list{};
    list.size = sizeof list;
    if (ask.found && ue->containerOf(&ask, foundList, &list) == MSPR_OK) ue->containerEmpty(&list);   // the memory is the game's
    return asked == MSPR_OK ? MSPR_OK : wholeWalk(kind, visit, user);
}

// Once, when the engine answers. The loader has one table for all modules, so one place is enough.
void shortenWalks() {
    static bool done = false;
    if (done || sdk->ue->ready() != MSPR_OK) return;
    done = true;
    const auto* ue = sdk->ue;
    MsprUClass* library{};
    MsprFunctionInfo info{};
    info.size = sizeof info;
    if (ue->findClass("/Script/Engine.Actor", &actors) != MSPR_OK || !actors || ue->findClass("/Script/Engine.GameplayStatics", &library) != MSPR_OK || !library ||
        !(statics = ue->defaultObjectOf(library)) || ue->findFunction(library, "GetAllActorsOfClass", &allOfClass) != MSPR_OK || !allOfClass ||
        ue->functionInfo(allOfClass, &info) != MSPR_OK || info.parmsSize != 0x20 ||
        ue->findProperty(reinterpret_cast<const MsprUStruct*>(allOfClass), "OutActors", &foundList) != MSPR_OK || !foundList) {
        sdk->logf(owner, "the game's list of actors is not there, the loader walks through all objects as before");
        return;
    }
    auto* place = const_cast<WholeWalk*>(&ue->forEachObject);
    DWORD before{};
    if (!VirtualProtect(place, sizeof *place, PAGE_READWRITE, &before)) {
        sdk->logf(owner, "the table of the loader stays closed, error %lu, it walks through all objects as before", GetLastError());
        return;
    }
    wholeWalk = *place;
    *place = actorsOfClass;
    VirtualProtect(place, sizeof *place, before, &before);
    sdk->logf(owner, "the loader finds actors of a class by the game's list");
}
}  // namespace
