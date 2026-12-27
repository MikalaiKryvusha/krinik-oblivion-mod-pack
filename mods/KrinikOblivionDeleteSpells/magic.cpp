// Event-driven Magic footer. The confirmation and the TES handoff belong to delete.hpp.
#include "krinik_mspr.hpp"
#include <Xinput.h>
#include <array>
#include "selection.hpp"
#pragma comment(lib, "User32.lib")
#pragma comment(lib, "Xinput.lib")

int currentSpellIndex();
MsprUObject* currentMagicViewModel();
#include "delete.hpp"

MSPR_MOD_EXPORT const MsprModManifest MsprSdkModManifest = {
    sizeof(MsprModManifest), MSPR_MOD_MANIFEST_MAGIC, MSPR_API_VERSION, MSPR_API_VERSION,
    {1,0,0,KOMP_BUILD}, "krinik.oblivion.deletespells", "KrinikOblivionDeleteSpells", "Krinik",
    0,0,0,0, "Ask before removing a spell in the Magic menu.", "", "",
    "Удаление заклинания с подтверждением в меню магии."
};

namespace magic_ui {
constexpr char menuPath[] = "/Game/UI/Modern/GameMenuLayer/magic/WBP_ModernMenu_MagicMenu.WBP_ModernMenu_MagicMenu_C";
constexpr char itemClick[] = "BndEvt__WBP_ModernMenu_MagicMenu_Magic_Spell_List_K2Node_ComponentBoundEvent_8_OnItemClicked__DelegateSignature";
using Object = MsprUObject;
MsprWeak menu{}, footer{}, action{}, button{}, hovered{}, installed{};
MsprCallHandle *onFooter{}, *onExit{}, *onEnter{}, *onProps{};
MsprPeHandle *onItem{}, *onButton{};
MsprObjectWatch* menuWatch{};
MsprInputWatch* inputs{};
Selection selected;
Costs cost{"Magic UI"};
bool requesting{};

Object* live(const MsprWeak& ref) { return sdk->ue->weakGet(&ref); }
bool retain(Object* obj, MsprWeak& ref) {
    ref = {};
    return obj && sdk->ue->weakMake(obj, &ref) == MSPR_OK;
}

MsprUClass* klass(const char* path) {
    MsprUClass* cls{};
    return sdk->ue->findClass(path, &cls) == MSPR_OK ? cls : nullptr;
}

MsprUFunction* function(MsprUClass* cls, const char* name) {
    MsprUFunction* fn{};
    return cls && sdk->ue->findFunction(cls, name, &fn) == MSPR_OK ? fn : nullptr;
}

MsprFProperty* field(const MsprUStruct* type, const char* name) {
    MsprFProperty* p{};
    return type && sdk->ue->findProperty(type, name, &p) == MSPR_OK ? p : nullptr;
}

bool info(MsprFProperty* p, MsprPropertyInfo& result) {
    result.size = sizeof result;
    return p && sdk->ue->propertyInfo(p, &result) == MSPR_OK;
}

template<class T>
bool read(const void* data, MsprFProperty* p, T& out) {
    return data && p && sdk->ue->readProperty(data, p, 0, &out, sizeof out) == MSPR_OK;
}

Object* objectField(Object* obj, const char* name) {
    Object* value{};
    return obj && read(obj, field(layout(sdk->ue->classOf(obj)), name), value) &&
        value && sdk->ue->isValid(value) ? value : nullptr;
}

Object* activeMenu() {
    if (!sdk->ue->isGameThread()) return nullptr;
    auto* widget = live(menu);
    uint8_t active{};
    if (!widget || !call(widget, "IsActivated", &active, sizeof active) || !active) return nullptr;
    return widget;
}

int indexOf(Object* obj) {
    int index{-1};
    return obj && call(obj, "GetInventoryIndex", &index, sizeof index) ? index : -1;
}

std::string utf8(const MsprFString& value) {
    std::array<char, 4096> buffer{};
    uint32_t needed{};
    if (sdk->ue->stringToUtf8(&value, buffer.data(), static_cast<uint32_t>(buffer.size()), &needed) != MSPR_OK)
        return {};
    return buffer.data();
}

std::string localized(const void* data, MsprFProperty* p) {
    MsprPropertyInfo meta{};
    if (!info(p, meta)) return {};
    if (meta.kind == MSPR_PROP_STR) {
        MsprFString borrowed{};
        return read(data, p, borrowed) ? utf8(borrowed) : std::string{};
    }
    // Borrow the input for the synchronous call. Only the returned string belongs to us.
    struct Convert { MsprFText text; MsprFString value; } args{};
    auto* cls = klass("/Script/Engine.KismetTextLibrary");
    if (meta.kind != MSPR_PROP_TEXT || !read(data, p, args.text) || !cls) return {};
    auto* library = sdk->ue->defaultObjectOf(cls);
    const bool ok = library && call(library, "Conv_TextToString", &args, sizeof args);
    auto result = ok ? utf8(args.value) : std::string{};
    if (args.value.data) sdk->ue->stringFree(&args.value);
    return result;
}

void invalidate() {
    selected.clear();
    hovered = {};
}

// Borrow the engine's GetProperties result during the post callback. There is no copy of
// an unknown, potentially owning struct to destroy and no extra GetProperties on every frame.
void properties(void*, const MsprCall* event) {
    if (!sdk->ue->isGameThread() || event->context != objectField(live(menu), "CurrentHoveredItem")) return;
    invalidate();
    MsprPropertyInfo result{};
    auto* ret = field(reinterpret_cast<const MsprUStruct*>(event->function), "ReturnValue");
    if (!event->result || !info(ret, result) || result.kind != MSPR_PROP_STRUCT || !result.inner) return;
    auto* type = reinterpret_cast<const MsprUStruct*>(result.inner);
    uint8_t category{}, kind{};
    int index{-1};
    if (!read(event->result, field(type, "Category"), category) ||
        !read(event->result, field(type, "Type"), kind) ||
        !read(event->result, field(type, "InventoryIndex"), index) || index <= 0 ||
        category != 4 || kind == 8 || index != indexOf(event->context)) return;
    if (selected.capture(index, category, kind, localized(event->result, field(type, "Name"))))
        retain(event->context, hovered);
}

bool request(Object* clicked = nullptr) {
    if (requesting || !sdk->ue->isGameThread()) return false;
    Measure timer{cost};
    Object* widget = activeMenu();
    Object* item = objectField(widget, "CurrentHoveredItem");
    if (!item || (clicked && clicked != item) || !currentMagicViewModel()) return false;
    int wheel = 1;
    auto* p = field(layout(sdk->ue->classOf(widget)), "IsQuickWheelOpen");
    if (!p || sdk->ue->readBool(widget, p, &wheel) != MSPR_OK ||
        !selected.matches(indexOf(item), true, wheel != 0, item == live(hovered))) return false;
    auto snapshot = selected;
    requesting = true;
    requestSpell(snapshot.index, snapshot.name.c_str());
    requesting = false;
    return true;
}

int key(void*, const MsprInput* input) {
    if (input->action != MSPR_KEY_PRESSED || !input->keyText || std::strcmp(input->keyText, "Delete") ||
        (input->flags & (MSPR_INPUT_FLAG_CTRL | MSPR_INPUT_FLAG_ALT | MSPR_INPUT_FLAG_SHIFT))) return 0;
    return request() ? 1 : 0;
}

bool modifier() {
    XINPUT_STATE state{};
    constexpr WORD combo = XINPUT_GAMEPAD_BACK | XINPUT_GAMEPAD_A;
    const bool gamepad = XInputGetState(0, &state) == ERROR_SUCCESS && (state.Gamepad.wButtons & combo) == combo;
    auto down = [](int vk) { return (GetAsyncKeyState(vk) & 0x8000) != 0; };
    return chord(down(VK_LSHIFT), down(VK_CONTROL) || down(VK_MENU) || down(VK_RSHIFT), gamepad);
}

// The Blueprint delegate is invoked through ProcessEvent. A hookCall observer cannot skip
// RegisterSendClickOnItemHandler after the graph has already started evaluating it.
int clickItem(void*, Object* self, MsprUFunction* fn, void* params, uint32_t) {
    if (!sdk->ue->isGameThread() || self != live(menu) || !modifier()) return 0;
    Object* clicked{};
    auto* p = field(reinterpret_cast<const MsprUStruct*>(fn), "SelectedItem");
    if (read(params, p, clicked) && clicked) request(clicked);
    return MSPR_PE_SKIP;
}

int clickButton(void*, Object* self, MsprUFunction*, void*, uint32_t) {
    if (!sdk->ue->isGameThread() || self != live(button)) return 0;
    request();
    return MSPR_PE_SKIP;
}

Object* bound(Object* bar, Object* token) {
    struct Query { Object* input; Object* widget; } args{token, nullptr};
    if (!call(bar, "Get Bound Action Widget", &args, sizeof args) || !args.widget ||
        !sdk->ue->isValid(args.widget)) return nullptr;
    return args.widget;
}

bool append(Object* bar) {
    auto* token = live(action);
    if (!token || live(footer) != bar) {
        auto* cls = klass("/Script/EnhancedInput.InputAction");
        // A private, unmapped action is a widget identity only. Never invoke SaveLoad.Delete.
        if (!cls || sdk->ue->constructObject(cls, bar, nullptr, 0, &token) != MSPR_OK ||
            !retain(token, action) || !retain(bar, footer)) return false;
    }
    if (auto* existing = bound(bar, token)) return retain(existing, button);
    const char* language{};
    if (sdk->ue->gameLanguage(&language) != MSPR_OK || !language) return false;
    const char* title = std::strcmp(language, "ru") == 0 ? "Del  Удалить" : "Del  Delete";
    struct Hint { Object* input; uint8_t hideKeyboard, hideGamepad; uint8_t pad[6]; MsprFText label; };
    Hint hint{token, 0, 0, {}, {}};
    if (sdk->ue->textFromUtf8(title, &hint.label) != MSPR_OK) return false;
    bool ok = call(bar, "AddInputHint", &hint, sizeof hint);
    sdk->ue->textRelease(&hint.label);
    auto* widget = ok ? bound(bar, token) : nullptr;
    if (!widget || !retain(widget, button)) return false;
    uint8_t visible = 0;
    return call(widget, "SetVisibility", &visible, sizeof visible);
}

void show(void*, const MsprCall* event) {
    if (!sdk->ue->isGameThread()) return;
    Measure timer{cost};
    Object* bar{};
    void* data{};
    auto* p = field(reinterpret_cast<const MsprUStruct*>(event->function), "Local_FooterRef");
    if (!p || sdk->ue->callParam(event, p, &data) != MSPR_OK || !read(data, p, bar) ||
        !bar || !sdk->ue->isValid(bar) || !retain(event->context, menu) || !append(bar))
        sdk->log(owner, "Magic footer unavailable. Check Local_FooterRef, AddInputHint and bound action.");
}

void enter(void*, const MsprCall* event) {
    if (!sdk->ue->isGameThread()) return;
    invalidate();
    retain(event->context, menu);
}

void exitMenu(void*, const MsprCall* event) {
    if (!sdk->ue->isGameThread() || event->context != live(menu)) return;
    invalidate();
    menu = {};
    button = {};
    cancelSpell();
}

void detach() {
    for (auto** h : {&onEnter, &onExit, &onFooter, &onProps}) {
        if (*h) sdk->ue->unhookCall(*h);
        *h = nullptr;
    }
    for (auto** h : {&onItem, &onButton}) {
        if (*h) sdk->ue->unhookFunction(*h);
        *h = nullptr;
    }
    installed = {};
}

void install(void*, const MsprNewObject* created) {
    if ((created->flags & MSPR_NEW_OBJECT_NOT_LOADED) || !sdk->ue->isGameThread()) return;
    auto* cls = created->cls;
    auto* id = reinterpret_cast<Object*>(cls);
    if (!cls || live(installed) == id) return;
    detach();
    auto bind = [](MsprUClass* type, const char* name, uint32_t phase, MsprCallHandler cb, MsprCallHandle** out) {
        auto* fn = function(type, name);
        return fn && sdk->ue->hookCall(fn, phase, cb, nullptr, out) == MSPR_OK;
    };
    auto* item = function(cls, itemClick);
    auto* click = function(klass("/Script/CommonUI.CommonButtonBase"), "BP_OnClicked");
    if (!item || !click ||
        !bind(cls, "BP_OnActivated", MSPR_CALL_PRE, enter, &onEnter) ||
        !bind(cls, "BP_OnDeactivated", MSPR_CALL_PRE, exitMenu, &onExit) ||
        !bind(cls, "SetInputForFooter", MSPR_CALL_POST, show, &onFooter) ||
        !bind(klass("/Script/Altar.VLegacyMagicMenuItem"), "GetProperties", MSPR_CALL_POST, properties, &onProps) ||
        sdk->ue->hookFunction(item, MSPR_PE_PRE, clickItem, nullptr, &onItem) != MSPR_OK ||
        sdk->ue->hookFunction(click, MSPR_PE_PRE, clickButton, nullptr, &onButton) != MSPR_OK ||
        !retain(id, installed)) {
        detach();
        sdk->log(owner, "Magic UI hook installation refused");
        return;
    }
    sdk->log(owner, "Magic UI events connected");
}
}  // namespace magic_ui

int currentSpellIndex() {
    using namespace magic_ui;
    auto* item = objectField(activeMenu(), "CurrentHoveredItem");
    return item && item == live(hovered) && indexOf(item) == selected.index ? selected.index : -1;
}

MsprUObject* currentMagicViewModel() {
    using namespace magic_ui;
    auto* vm = objectField(activeMenu(), "VMagicMenuViewModel");
    auto* type = vm ? klass("/Script/Altar.VMagicMenuViewModel") : nullptr;
    return type && sdk->ue->isA(vm, type) ? vm : nullptr;
}

MSPR_MOD_EXPORT int MsprSdkModInit(const MsprSdkApi* api, MsprMod* self) {
    if (!MSPR_API_COMPATIBLE(api) || !MSPR_UE_HAS(api->ue, gameLanguage) || !api->ue->gameLanguage ||
        !api->ue->watchNewObjectsByPath || !api->ue->watchInput || api->gameTimeDateStamp != GAME_BUILD) return 1;
    sdk = api;
    owner = self;
    if (!initDelete()) return 1;
    if (api->ue->watchInput(MSPR_INPUT_KEY, MSPR_INPUT_PRIORITY_WINDOW, 0, magic_ui::key,
                            nullptr, &magic_ui::inputs) != MSPR_OK) return 1;
    if (api->ue->watchNewObjectsByPath(magic_ui::menuPath, MSPR_WATCH_EXACT, magic_ui::install,
                                       nullptr, &magic_ui::menuWatch) != MSPR_OK) {
        api->ue->unwatchInput(magic_ui::inputs);
        return 1;
    }
    api->logf(self, "Magic footer build %u %s", unsigned(KOMP_BUILD), KOMP_TIME);
    return 0;
}
