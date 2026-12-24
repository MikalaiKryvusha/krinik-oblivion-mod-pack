// KrinikOblivionHUD, the native half: the hour of the game above the compass.
// [TESTED: 2026-12-23 · clock over a day, midnight, a cave, runs k1 and k2 · KUMM testcases/reports/2026-12-23_komp050_hud_clock.md]
//
// The line itself is a text block in our compass widget, tools/pack050/hud.py puts it there. So it stands, hides, fades and scales with the
// compass, and this module only writes five characters into it when the minute of the game changes.
//
// Where the hour is (1.512.105.0, KUMM GAME_ARCHITECTURE_INTERNAL_MAP.md): ATMSubsystem holds it as a float at +0x2C, GetTime returns that field.
// The game moves it in every frame and tells nobody, there is no event of the minute. So this module looks at the field once a frame through a
// pointer it has already: no search, no call into the game. Waiting, sleeping, travel, a load and the console need no case of their own.
// The place of the field is not trusted: GetTime has to give the same value first, otherwise the clock stays empty.
//
// actors.hpp has another duty: it spares the game the search of the bars over the heads for summoned creatures, KUMM bug 287.
#include "krinik_mspr.hpp"
#include "rules.hpp"

MSPR_MOD_EXPORT const MsprModManifest MsprSdkModManifest = {
    sizeof(MsprModManifest), MSPR_MOD_MANIFEST_MAGIC, MSPR_API_VERSION, MSPR_API_VERSION,
    {1,0,0,KOMP_BUILD}, "krinik.oblivion.hud", "KrinikOblivionHUD", "Krinik",
    0,0,0,0,
    "The time of day above the compass.",
    "", "",
    "Время суток над компасом."
};

namespace {
constexpr uint32_t HOUR = 0x2c;
constexpr char LINE[] = "KrinikHour";   // the name hud.py gives the text block

Costs frames{"clock, frames"}, writes{"clock, new minutes"};
HudObject hud{"/Game/UI/Modern/HUD/Main/WBP_ModernHud_Main.WBP_ModernHud_Main_C", "WBP_ModernHud_Compass"};
MsprWeak world{}, sky{}, line{};
MsprUFunction* setText{};
Clock::time_point again{};
int shown = krinik::UNKNOWN;
bool told = false;
}  // namespace

#include "actors.hpp"   // it needs the world above

namespace {

// An object property of any object, by its name.
MsprUObject* inside(MsprUObject* object, const char* name) {
    MsprFProperty* p{};
    MsprUObject* value{};
    if (!object || sdk->ue->findProperty(layout(sdk->ue->classOf(object)), name, &p) != MSPR_OK || !p) return nullptr;
    return sdk->ue->readProperty(object, p, 0, &value, sizeof value) == MSPR_OK ? value : nullptr;
}

// The children of a panel. The array of slots is read where it stands, the engine is on this thread.
template <class Visit>
MsprUObject* child(MsprUObject* panel, Visit wanted) {
    struct Slots { MsprUObject** data; int32_t count, room; } slots{};
    MsprFProperty* p{};
    MsprPropertyInfo info{};
    info.size = sizeof info;
    if (!panel || sdk->ue->findProperty(layout(sdk->ue->classOf(panel)), "Slots", &p) != MSPR_OK || !p) return nullptr;
    if (sdk->ue->propertyInfo(p, &info) != MSPR_OK) return nullptr;
    std::memcpy(&slots, reinterpret_cast<const uint8_t*>(panel) + info.offset, sizeof slots);
    for (int32_t i = 0; slots.data && i < slots.count && i < 32; ++i) {
        auto* content = inside(slots.data[i], "Content");
        if (content && wanted(content)) return content;
    }
    return nullptr;
}

bool named(MsprUObject* object, const char* name) {
    MsprFName id{};
    char text[64]{};
    uint32_t needed{};
    return sdk->ue->nameOf(object, &id) == MSPR_OK && sdk->ue->nameToUtf8(id, text, sizeof text, &needed) == MSPR_OK && std::strcmp(text, name) == 0;
}

// The text block of the compass on the screen: the first panel of its tree holds the plate and our line.
MsprUObject* findLine() {
    auto* main = hud.get();
    auto* compass = main ? hud.field(main) : nullptr;
    auto* root = inside(inside(compass, "WidgetTree"), "RootWidget");
    auto* plate = child(root, [](MsprUObject* w) { return child(w, [](MsprUObject* x) { return named(x, LINE); }) != nullptr; });
    return plate ? child(plate, [](MsprUObject* x) { return named(x, LINE); }) : nullptr;
}

// The subsystem of this world. Its field has to agree with the game's own function.
MsprUObject* findSky(float& hour) {
    MsprUClass* cls{};
    auto* here = sdk->ue->weakGet(&world);
    if (!here || sdk->ue->findClass("/Script/AtmosphericToolRuntime.ATMSubsystem", &cls) != MSPR_OK || !cls) return nullptr;
    struct { MsprUObject *world, *found; } get{here, nullptr};
    if (!call(sdk->ue->defaultObjectOf(cls), "Get", &get, sizeof get) || !get.found) return nullptr;
    float said{};
    if (!call(get.found, "GetTime", &said, sizeof said)) return nullptr;
    hour = *reinterpret_cast<const float*>(reinterpret_cast<const uint8_t*>(get.found) + HOUR);
    if (hour == said) return get.found;
    if (!told) sdk->logf(owner, "the hour is not where it was read: %.4f there, %.4f by GetTime. The clock stays empty", hour, said);
    told = true;
    return nullptr;
}

// Once a world, and again only while something is missing, a second apart.
bool ready() {
    if (sdk->ue->weakGet(&sky) && sdk->ue->weakGet(&line)) return true;
    const auto now = Clock::now();
    if (now < again) return false;
    again = now + std::chrono::seconds(1);
    if (sdk->ue->ready() != MSPR_OK) return false;
    float hour{};
    auto *s = findSky(hour), *l = findLine();
    if (!s || !l) return false;
    MsprFunctionInfo info{};
    info.size = sizeof info;
    if (sdk->ue->findFunction(sdk->ue->classOf(l), "SetText", &setText) != MSPR_OK || !setText ||
        sdk->ue->functionInfo(setText, &info) != MSPR_OK || info.parmsSize != sizeof(MsprFText)) return false;
    sdk->ue->weakMake(s, &sky);
    sdk->ue->weakMake(l, &line);
    shown = krinik::UNKNOWN;
    sdk->logf(owner, "clock ready, hour %.4f", hour);
    return true;
}

void write(MsprUObject* block, int minute) {
    Measure measure{writes};
    char text[6]{};
    if (minute != krinik::UNKNOWN) krinik::clockText(minute, text);
    MsprFText value{};
    if (sdk->ue->textFromUtf8(text, &value) != MSPR_OK) return;
    if (sdk->ue->callFunction(block, setText, &value, sizeof value) == MSPR_OK) shown = minute;
    sdk->ue->textRelease(&value);
}

void frame(void*, const MsprEvent*) {
    Measure measure{frames};
    shortenWalks();
    if (!ready()) return;
    const auto* s = reinterpret_cast<const uint8_t*>(sdk->ue->weakGet(&sky));
    const int minute = krinik::minuteOfDay(*reinterpret_cast<const float*>(s + HOUR));
    if (minute != shown) write(sdk->ue->weakGet(&line), minute);
}

void worldChanged(void*, const MsprEvent* event) {
    const auto* change = static_cast<const MsprWorldChange*>(event->data);
    if (!change || change->size < sizeof *change) return;
    sky = {};
    world = {};
    again = {};
    if (change->phase != MSPR_WORLD_LEFT && change->world) sdk->ue->weakMake(change->world, &world);
}
}  // namespace

MSPR_MOD_EXPORT int MsprSdkModInit(const MsprSdkApi* api, MsprMod* self) {
    if (!MSPR_API_COMPATIBLE(api)) return 1;
    sdk = api;
    owner = self;
    MsprSubscription *worlds{}, *everyFrame{};
    if (api->subscribe(MSPR_EVENT_WORLD, worldChanged, nullptr, &worlds) != MSPR_OK ||
        api->subscribe(MSPR_EVENT_GAME_FRAME, frame, nullptr, &everyFrame) != MSPR_OK) {
        if (worlds) api->unsubscribe(worlds);
        api->logf(self, "no events of the game, the clock stays empty");
        return 1;
    }
    api->logf(self, "KrinikOblivionHUD 1.0.0 build %u %s API=%u", unsigned(KOMP_BUILD), KOMP_TIME, api->version);
    return 0;
}
