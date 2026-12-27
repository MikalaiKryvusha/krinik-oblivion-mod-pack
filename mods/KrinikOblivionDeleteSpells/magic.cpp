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

#include "krinik_manifest.hpp"
KRINIK_MANIFEST("krinik.oblivion.deletespells", "KrinikOblivionDeleteSpells", 1, 0, 0, Magic,
    "Ask before removing a spell in the Magic menu.", "", "",
    "Удаление заклинания с подтверждением в меню магии.");

namespace magic_ui {
constexpr char menuPath[] = "/Game/UI/Modern/GameMenuLayer/magic/WBP_ModernMenu_MagicMenu.WBP_ModernMenu_MagicMenu_C";
constexpr char itemClick[] = "BndEvt__WBP_ModernMenu_MagicMenu_Magic_Spell_List_K2Node_ComponentBoundEvent_8_OnItemClicked__DelegateSignature";
using Object = MsprUObject;
MsprWeak menu{}, footer{}, action{}, button{}, hovered{}, installed{};
MsprCallHandle *onFooter{}, *onExit{}, *onEnter{}, *onProps{}, *onMessage{}, *onAnswer{}, *onKeyText{};
MsprPeHandle *onItem{}, *onButton{};
MsprObjectWatch* menuWatch{};
MsprInputWatch* inputs{};
Selection selected;
Costs cost{"Magic UI"};
Costs propertyCost{"Magic properties"};
bool requesting{};
bool connected{};  // Written and read only by Unreal game-thread callbacks.
bool bindingsReady{}, hasMenu{};
std::atomic_bool starting{};

Object* live(const MsprWeak& ref) { return sdk->ue->weakGet(&ref); }
bool retain(Object* obj, MsprWeak& ref) {
    ref = {};
    return obj && sdk->ue->weakMake(obj, &ref) == MSPR_OK;
}

MsprUClass* klass(const char* path) {
    MsprUClass* cls{};
    return sdk->ue->findClass(path, &cls) == MSPR_OK ? cls : nullptr;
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

// The Magic page belongs to GameInstance. Only the player's HUD owns the
// primary layout. Resolve it again on presentation and on every answer.
Object* currentDialog() {
    auto* page=live(menu);
    Object* controller{};
    if (!page || !call(page,"GetOwningPlayer",&controller,sizeof controller) ||
        !controller || !sdk->ue->isValid(controller)) return nullptr;
    auto* hud=objectField(controller,"MyHUD");
    Object* root{};
    if (!hud || !call(hud,"GetPrimaryGameLayout",&root,sizeof root) ||
        !root || !sdk->ue->isValid(root) || sdk->ue->outerOf(root)!=hud) return nullptr;
    auto* stack=objectField(root,"ModalStack");
    auto* dialog=objectField(stack,"DisplayedWidget");
    if (!dialog) return nullptr;
    auto* type=klass("/Game/UI/Modern/ModalLayer/Messages/WBP_ModernMenu_Message.WBP_ModernMenu_Message_C");
    if (!type || !sdk->ue->isA(dialog,type)) return nullptr;
    auto* tree=objectField(root,"WidgetTree");
    return tree && sdk->ue->outerOf(dialog)==tree ? dialog : nullptr;
}

bool visible(Object* obj) {
    uint8_t shown{};
    return obj && call(obj,"IsVisible",&shown,sizeof shown) && shown;
}

Object* childWidget(Object* parent, const char* name) {
    if (!parent) return nullptr;
    auto* tree=objectField(parent,"WidgetTree");
    if (!tree) return nullptr;
    auto* child=objectField(parent,name);
    if (!child && sdk->ue->findObject(nullptr,tree,name,0,&child)!=MSPR_OK) return nullptr;
    return child && sdk->ue->isValid(child) && sdk->ue->outerOf(child)==tree ? child : nullptr;
}

// A modal can be reused. Bind the actual instance and the model for this
// ticket during presentation, never for the first time on a button click.
struct Presentation {
    int ticket{};
    MsprWeak model{}, dialog{};
    bool bound{};
};
Presentation shown;

void captureDialog(void* arg) {
    const auto ticket=static_cast<int>(reinterpret_cast<uintptr_t>(arg));
    if (!bindingsReady || !ticket || ticket!=questionTicket() || ticket!=shown.ticket || shown.bound) return;
    auto* dialog=currentDialog();
    if (!dialog || !retain(dialog,shown.dialog)) {
        revokeQuestion("no active message instance");
        return;
    }
    shown.bound=true;
}

void observeModel(Object* model) {
    const int ticket=questionTicket();
    if (!ticket) return;
    if (shown.ticket==ticket) {
        if (!model || live(shown.model)!=model ||
            (shown.bound && (!live(shown.dialog) || live(shown.dialog)!=currentDialog())))
            revokeQuestion("replaced message or view model");
        return;
    }
    shown={};
    shown.ticket=ticket;
    if (!retain(model,shown.model)) return revokeQuestion("missing message model");
    if (auto* dialog=currentDialog()) {
        if (!retain(dialog,shown.dialog)) return revokeQuestion("missing message instance");
        shown.bound=true;
    } else {
        // The first getter may precede the stack switch. One deferred check only.
        if (sdk->ue->runOnGameThread(captureDialog,reinterpret_cast<void*>(static_cast<uintptr_t>(ticket)))!=MSPR_OK)
            revokeQuestion("message capture dispatch failed");
    }
}

std::string readLabel(Object* label) {
    MsprFText text{};
    if (!call(label,"GetText",&text,sizeof text)) return {};
    struct Convert { MsprFText text; MsprFString value; } args{text,{}};
    auto* cls=klass("/Script/Engine.KismetTextLibrary");
    auto* library=cls ? sdk->ue->defaultObjectOf(cls) : nullptr;
    const bool ok=library && call(library,"Conv_TextToString",&args,sizeof args);
    sdk->ue->textRelease(&text);
    auto result=ok ? utf8(args.value) : std::string{};
    if (args.value.data) sdk->ue->stringFree(&args.value);
    return result;
}

// This event precedes the TES button dispatch. A verified presentation is
// necessary but never sufficient: only the game's explicit Yes can consume it.
void answer(void*, const MsprCall* event) {
    if (!sdk->ue->isGameThread() || !bindingsReady || !wantsQuestion()) return;
    Measure timer{cost};
    const int token=questionTicket();
    auto* dialog=currentDialog();
    if (!token || token!=shown.ticket || !shown.bound || !dialog || live(shown.dialog)!=dialog ||
        !event->context || live(shown.model)!=event->context)
        return revokeQuestion("button outside bound message");
    if (!visible(dialog)) return revokeQuestion("invisible message");
    auto* body=childWidget(dialog,"WBP_MessageMenuSpecific_Default");
    if (!visible(body)) return revokeQuestion("no visible default message");
    auto* line=childWidget(body,"message_text");
    if (!visible(line)) return revokeQuestion("no visible question line");
    auto* label=childWidget(line,"rich_text_block");
    if (!visible(label)) return revokeQuestion("no visible question text");
    const auto actual=readLabel(label);
    if (token!=questionTicket()) return;
    if (currentDialog()!=dialog || live(shown.dialog)!=dialog || live(shown.model)!=event->context ||
        !visible(label) || !authorizeQuestion(token,actual))
        return revokeQuestion("unverified question at click");
    sdk->logf(owner,"Magic visible prompt checked ticket=%d",token);
}

// GetMessage returns its own FText (4654550 copies the value at VM+D0).
// Only our exact ASCII ticket may be replaced. Do not modify the VM itself.
void message(void*, const MsprCall* event) {
    if (!sdk->ue->isGameThread() || !bindingsReady || !wantsQuestion()) return;
    Measure timer{cost};
    auto* ret = field(reinterpret_cast<const MsprUStruct*>(event->function), "ReturnValue");
    MsprPropertyInfo meta{};
    if (!event->result || !info(ret, meta) || meta.kind != MSPR_PROP_TEXT ||
        meta.offset != 0 || meta.elementSize != sizeof(MsprFText)) {
        revokeQuestion("GetMessage result layout");
        return;
    }
    const auto value = localized(event->result, ret);
    // A cold model can return empty before the marker arrives. Request owns
    // the distinction between that and loss of text after presentation.
    if (!renderQuestion(value, *static_cast<MsprFText*>(event->result))) return;
    observeModel(event->context);
}

void invalidate() {
    selected.clear();
    hovered = {};
}

// Borrow the engine's GetProperties result during the post callback. There is no copy of
// an unknown, potentially owning struct to destroy and no extra GetProperties on every frame.
void properties(void*, const MsprCall* event) {
    if (!sdk->ue->isGameThread() || !bindingsReady) return;
    Measure timer{propertyCost};
    if (event->context != objectField(live(menu), "CurrentHoveredItem")) return;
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
    if (shown.ticket && shown.ticket==questionTicket() && shown.bound &&
        (!live(shown.dialog) || currentDialog()!=live(shown.dialog)))
        revokeQuestion("previous dialog disappeared");
    Object* widget = activeMenu();
    Object* item = objectField(widget, "CurrentHoveredItem");
    if (!item) { sdk->log(owner, "Magic request refused: no hovered item"); return false; }
    if (clicked && clicked != item) { sdk->log(owner, "Magic request refused: wrong item"); return false; }
    if (!currentMagicViewModel()) { sdk->log(owner, "Magic request refused: no model"); return false; }
    int wheel = 1;
    auto* p = field(layout(sdk->ue->classOf(widget)), "IsQuickWheelOpen");
    if (!p || sdk->ue->readBool(widget, p, &wheel) != MSPR_OK) {
        sdk->log(owner, "Magic request refused: wheel state");
        return false;
    }
    const int current = indexOf(item);
    const bool retained = item == live(hovered);
    if (!selected.matches(current, true, wheel != 0, retained)) {
        sdk->logf(owner, "Magic request refused: selected=%d current=%d retained=%d wheel=%d",
                  selected.index, current, int(retained), wheel);
        return false;
    }
    auto snapshot = selected;
    requesting = true;
    requestSpell(snapshot.index, snapshot.name.c_str());
    requesting = false;
    return true;
}

int key(void*, const MsprInput* input) {
    if (input->action != MSPR_KEY_PRESSED || !input->keyText || std::strcmp(input->keyText, "Delete") ||
        !sdk->ue->isGameThread() || !connected || !bindingsReady ||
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
    if (!sdk->ue->isGameThread() || !bindingsReady || self != live(menu) || !modifier()) return 0;
    Object* clicked{};
    auto* p = field(reinterpret_cast<const MsprUStruct*>(fn), "SelectedItem");
    if (read(params, p, clicked) && clicked) request(clicked);
    return MSPR_PE_SKIP;
}

int clickButton(void*, Object* self, MsprUFunction*, void*, uint32_t) {
    if (!sdk->ue->isGameThread() || !bindingsReady || self != live(button)) return 0;
    request();
    return MSPR_PE_SKIP;
}

Object* bound(Object* bar, Object* token) {
    struct Query { Object* input; Object* widget; } args{token, nullptr};
    if (!call(bar, "Get Bound Action Widget", &args, sizeof args) || !args.widget ||
        !sdk->ue->isValid(args.widget)) return nullptr;
    return args.widget;
}

// Let the existing BoundAction blueprint choose keyboard/controller mode,
// style, frame and visibility. Supply the key only for our own Magic action.
void keyText(void*, const MsprCall* event) {
    if (!sdk->ue->isGameThread() || !bindingsReady || !event->context || event->context!=live(button)) return;
    auto* token=live(action);
    auto* input=objectField(event->context,"InputActionWidget");
    if (!token || objectField(input,"EnhancedInputAction")!=token) return;
    auto* ret=field(reinterpret_cast<const MsprUStruct*>(event->function),"ReturnValue");
    MsprPropertyInfo meta{};
    if (!event->result || !info(ret,meta) || meta.kind!=MSPR_PROP_TEXT ||
        meta.elementSize!=sizeof(MsprFText)) return;
    MsprFText keyLabel{};
    if (sdk->ue->textFromUtf8("Del",&keyLabel)!=MSPR_OK) return;
    auto* result=static_cast<MsprFText*>(event->result);
    sdk->ue->textRelease(result);
    *result=keyLabel;
}

bool bindFooterButton(Object* widget) {
    if (!widget || !retain(widget,button)) return false;
    // The first Update may have run inside AddInputHint before the weak binding existed.
    if (!call(widget,"Update Hint Key For Keyboard",nullptr,0)) return false;
    uint8_t visibleMode=0;
    return call(widget,"SetVisibility",&visibleMode,sizeof visibleMode);
}

bool append(Object* bar) {
    auto* token = live(action);
    if (!token || live(footer) != bar) {
        auto* cls = klass("/Script/EnhancedInput.InputAction");
        // A private, unmapped action is a widget identity only. Never invoke SaveLoad.Delete.
        if (!cls || sdk->ue->constructObject(cls, bar, nullptr, 0, &token) != MSPR_OK ||
            !retain(token, action) || !retain(bar, footer)) return false;
    }
    if (auto* existing = bound(bar, token)) return bindFooterButton(existing);
    const char* language{};
    if (sdk->ue->gameLanguage(&language) != MSPR_OK || !language) return false;
    const char* title = std::strcmp(language, "ru") == 0 ? "Удалить" : "Delete";
    struct Hint { Object* input; uint8_t hideKeyboard, hideGamepad; uint8_t pad[6]; MsprFText label; };
    Hint hint{token, 0, 0, {}, {}};
    if (sdk->ue->textFromUtf8(title, &hint.label) != MSPR_OK) return false;
    bool ok = call(bar, "AddInputHint", &hint, sizeof hint);
    sdk->ue->textRelease(&hint.label);
    return ok && bindFooterButton(bound(bar, token));
}

void forgetMenu() {
    invalidate();
    menu = {};
    button = {};
    if (hasMenu) cancelSpell();
    hasMenu = false;
}

bool rememberMenu(Object* next) {
    // A replacement may activate before the old window sends its exit.
    if (hasMenu && live(menu) != next) forgetMenu();
    if (!hasMenu) hasMenu = retain(next, menu);
    return hasMenu;
}

void show(void*, const MsprCall* event) {
    if (!sdk->ue->isGameThread() || !bindingsReady) return;
    Measure timer{cost};
    Object* bar{};
    void* data{};
    auto* p = field(reinterpret_cast<const MsprUStruct*>(event->function), "Local_FooterRef");
    if (!p || sdk->ue->callParam(event, p, &data) != MSPR_OK || !read(data, p, bar) ||
        !bar || !sdk->ue->isValid(bar) || !rememberMenu(event->context) || !append(bar))
        sdk->log(owner, "Magic footer unavailable. Check Local_FooterRef, AddInputHint and bound action.");
}

void enter(void*, const MsprCall* event) {
    if (!sdk->ue->isGameThread() || !bindingsReady) return;
    invalidate();
    rememberMenu(event->context);
}

void exitMenu(void*, const MsprCall* event) {
    if (!sdk->ue->isGameThread() || event->context != live(menu)) return;
    forgetMenu();
}

bool accepted(const char* step, MsprStatus status) {
    if (status == MSPR_OK) return true;
    sdk->logf(owner, "Magic %s status=%d (%s)", step, int(status),
              sdk->statusName ? sdk->statusName(status) : "SDK");
    return false;
}

// A stale handle is never reused. E_STATE can also mean wrong thread, so
// only discard it when the SDK separately confirms that it is dead.
template<class T>
bool release(const char* step, T*& handle, MsprStatus (*remove)(T*)) {
    if (!handle) return true;
    const auto status = remove(handle);
    uint32_t state{};
    if (status != MSPR_OK && !(status == MSPR_E_STATE && sdk->handlerState &&
                              sdk->handlerState(handle, &state) == MSPR_E_STATE))
        return accepted(step, status);
    handle = nullptr;
    return true;
}

bool detach() {
    bindingsReady = false;
    forgetMenu();
    bool clean = true;
    for (auto** h : {&onEnter, &onExit, &onFooter, &onProps, &onMessage, &onAnswer, &onKeyText}) {
        if (!release("unhookCall", *h, sdk->ue->unhookCall)) clean = false;
    }
    for (auto** h : {&onItem, &onButton}) {
        if (!release("unhookFunction", *h, sdk->ue->unhookFunction)) clean = false;
    }
    installed = {};
    return clean;
}

void install(void*, const MsprNewObject* created) {
    if ((created->flags & MSPR_NEW_OBJECT_NOT_LOADED) || !sdk->ue->isGameThread() || !connected) return;
    auto* cls = created->cls;
    auto* id = reinterpret_cast<Object*>(cls);
    if (!cls || live(installed) == id) return;
    if (!detach()) return;
    auto bind = [](MsprUClass* type, const char* name, uint32_t phase, MsprCallHandler cb, MsprCallHandle** out) {
        MsprUFunction* fn{};
        return accepted(name, type ? sdk->ue->findFunction(type, name, &fn) : MSPR_E_NOT_FOUND) &&
               accepted(name, fn ? sdk->ue->hookCall(fn, phase, cb, nullptr, out) : MSPR_E_NOT_FOUND);
    };
    MsprUFunction *item{}, *click{};
    MsprUClass *buttons{}, *items{};
    if (!accepted(itemClick, sdk->ue->findFunction(cls, itemClick, &item)) ||
        !accepted("CommonButtonBase", sdk->ue->findClass("/Script/CommonUI.CommonButtonBase", &buttons)) ||
        !accepted("BP_OnClicked", sdk->ue->findFunction(buttons, "BP_OnClicked", &click)) ||
        !accepted("VLegacyMagicMenuItem", sdk->ue->findClass("/Script/Altar.VLegacyMagicMenuItem", &items)) ||
        !bind(cls, "BP_OnActivated", MSPR_CALL_PRE, enter, &onEnter) ||
        !bind(cls, "BP_OnDeactivated", MSPR_CALL_PRE, exitMenu, &onExit) ||
        !bind(cls, "SetInputForFooter", MSPR_CALL_POST, show, &onFooter) ||
        !bind(items, "GetProperties", MSPR_CALL_POST, properties, &onProps) ||
        !bind(klass("/Script/Altar.VMessageMenuViewModel"), "GetMessage", MSPR_CALL_POST, message, &onMessage) ||
        !bind(klass("/Script/Altar.VMessageMenuViewModel"), "RegisterSendClickedButton", MSPR_CALL_PRE, answer, &onAnswer) ||
        !bind(klass("/Script/Altar.VAltarBoundActionButton"), "GetInputActionKeyText", MSPR_CALL_POST, keyText, &onKeyText) ||
        !accepted("hookFunction item", sdk->ue->hookFunction(item, MSPR_PE_PRE, clickItem, nullptr, &onItem)) ||
        !accepted("hookFunction button", sdk->ue->hookFunction(click, MSPR_PE_PRE, clickButton, nullptr, &onButton)) ||
        !accepted("weakMake menu class", sdk->ue->weakMake(id, &installed))) {
        detach();
        sdk->log(owner, "Magic UI hook installation refused");
        return;
    }
    bindingsReady = true;
    sdk->log(owner, "Magic UI events connected");
}

void failedStart() {
    release("unwatchInput", inputs, sdk->ue->unwatchInput);
    starting.store(false);
}

// SDK 39 requires the Unreal game thread for both object watch operations.
// Install the native pair last. No watch refusal can leave an installed TES hook.
void start(void*) {
    if (!release("unwatchNewObjects", menuWatch, sdk->ue->unwatchNewObjects)) return failedStart();
    MsprObjectWatch* watch{};
    if (!accepted("watchNewObjectsByPath", sdk->ue->watchNewObjectsByPath(
            menuPath, MSPR_WATCH_EXACT, install, nullptr, &watch))) {
        return failedStart();
    }
    menuWatch = watch;
    if (!initDelete()) {
        release("unwatchNewObjects", menuWatch, sdk->ue->unwatchNewObjects);
        return failedStart();
    }
    connected = true;
    sdk->logf(owner, "Magic footer build %u %s watches and TES hooks ready", unsigned(KOMP_BUILD), KOMP_TIME);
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
    if (!MSPR_API_COMPATIBLE(api)) {
        if (MSPR_API_HAS(api, logf) && api->logf)
            api->logf(self, "Magic SDK compatibility status=%d", int(MSPR_E_ARGS));
        return 1;
    }
    if (magic_ui::starting.exchange(true)) {
        api->logf(self, "Magic duplicate startup status=%d", int(MSPR_E_STATE));
        return 1;
    }
    sdk = api;
    owner = self;
    if (!api->ue->gameLanguage || !api->ue->watchNewObjectsByPath || !api->ue->unwatchNewObjects ||
        !api->ue->watchInput || !api->ue->unwatchInput || !api->ue->runOnGameThread) {
        magic_ui::accepted("UE API", MSPR_E_ARGS);
        magic_ui::starting.store(false);
        return 1;
    }
    if (!magic_ui::release("unwatchInput", magic_ui::inputs, api->ue->unwatchInput) || !checkDeleteBuild()) {
        magic_ui::starting.store(false);
        return 1;
    }
    MsprInputWatch* input{};
    if (!magic_ui::accepted("watchInput", api->ue->watchInput(MSPR_INPUT_KEY, MSPR_INPUT_PRIORITY_WINDOW,
                                                              0, magic_ui::key, nullptr, &input))) {
        magic_ui::starting.store(false);
        return 1;
    }
    magic_ui::inputs = input;
    if (!magic_ui::accepted("runOnGameThread", api->ue->runOnGameThread(magic_ui::start, nullptr))) {
        magic_ui::failedStart();
        return 1;
    }
    api->logf(self, "Magic footer startup queued build %u", unsigned(KOMP_BUILD));
    return 0;
}
