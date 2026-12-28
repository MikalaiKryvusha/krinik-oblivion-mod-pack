// A controlled reflection surface for the real callbacks. Never load a game or delete a spell.
// Exercise actual click dispatch without consulting a physical keyboard or controller.
#include "krinik_mspr.hpp"
#include <Xinput.h>
static int heldKey;
static WORD padButtons;
static SHORT testKey(int key) { return key == heldKey ? SHORT(-32768) : 0; }
static DWORD testPad(DWORD, XINPUT_STATE* state) {
    state->Gamepad.wButtons = padButtons;
    return ERROR_SUCCESS;
}
#define GetAsyncKeyState testKey
#define XInputGetState testPad
#include "magic.cpp"
#undef GetAsyncKeyState
#undef XInputGetState
#include <cassert>
#include <iostream>
#include <cstdarg>
#include <cstdlib>

// Keep negative controls noninteractive even when testing a broken build.
#undef assert
#define assert(c) do { if (!(c)) { std::cerr << "FAIL " #c << '\n'; std::exit(2); } } while(false)

struct MsprUObject { int id{}; };
struct MsprUClass : MsprUObject {};
struct MsprUFunction { const char* name{}; uint32_t size{}; };
struct MsprFProperty { const char* name{}; };
namespace test {
using namespace magic_ui;
MsprUObject objects[16]{{0}, {1}, {2}, {3}, {4}, {5}, {6}, {7}, {8}, {9}, {10}, {11}, {12}, {13}, {14}, {15}};
// d527first: the page and message occupy different outer chains.
Object instance{16}, engine{17}, package{18}, player{19}, hud{20}, primary{21}, tree{22}, level{23};
Object bodyTree{24}, lineTree{25}, labelTree{26}, foreignHud{27}, foreignTree{28};
int top=10, hidden=0, missing=0;
bool foreignLayout=false, foreignMessage=false, labelRead=false;
void* pendingArg{};
std::string screen, modelText;
MsprUClass cls;
MsprFProperty prop;
MsprUFunction fn;
MsprUeApi ue{};
MsprSdkApi api{};
bool active = true, wheel = false, thread = true, mounted = false;
int inventory = 3, item = 2, added = 0, watches = 0;
uint8_t category = 4, type = 4;
std::string title;
const char* language = "ru";
std::string logLines;
MsprGameThreadTask pending{};
int queueError{}, objectError{}, wrongThread{};
void logfStub(MsprMod*, const char* fmt, ...) {
    char line[512]{};
    va_list args;
    va_start(args, fmt);
    vsnprintf(line, sizeof line, fmt, args);
    va_end(args);
    logLines += std::string(line) + "\n";
}
bool is(const char* x, const char* y) { return !std::strcmp(x, y); }

MsprStatus lookup(const MsprUClass*, const char* name, MsprUFunction** result) {
    fn.name = name;
    fn.size = is(name, "Update Hint Key For Keyboard") ? 0 : is(name, "GetText") ? 24 : is(name, "Conv_TextToString") ? 40 : is(name, "AddInputHint") ? 40 : is(name, "Get Bound Action Widget") ? 16 :
              is(name, "GetOwningPlayer") || is(name, "GetPrimaryGameLayout") ? 8 :
              is(name, "GetInventoryIndex") ? 4 : 1;
    *result = &fn;
    return MSPR_OK;
}

MsprStatus invoke(MsprUObject* object, MsprUFunction* f, void* params, uint32_t size) {
    assert(size == f->size);
    if (is(f->name, "GetOwningPlayer")) {
        assert(object==&objects[1]);
        *static_cast<Object**>(params)=missing==1 ? nullptr : &player;
    } else if (is(f->name, "GetPrimaryGameLayout")) {
        assert(object==&hud);
        *static_cast<Object**>(params)=missing==3 ? nullptr : &primary;
    } else if (is(f->name, "GetText")) {
        assert(object==&objects[13]);
        labelRead=true;
        *static_cast<MsprFText*>(params) = {};
    }
    else if (is(f->name, "IsVisible")) *static_cast<uint8_t*>(params) = object->id!=hidden;
    else if (is(f->name, "IsActivated")) *static_cast<uint8_t*>(params) = active;
    else if (is(f->name, "GetInventoryIndex")) *static_cast<int*>(params) = inventory;
    else if (is(f->name, "Get Bound Action Widget")) {
        Object* value = mounted ? &objects[5] : nullptr;
        std::memcpy(static_cast<char*>(params) + sizeof value, &value, sizeof value);
    } else if (is(f->name, "AddInputHint")) {
        ++added;
        mounted = true;
    } else if (!is(f->name, "Update Hint Key For Keyboard") && !is(f->name, "Conv_TextToString") && !is(f->name, "SetVisibility")) return MSPR_E_ARGS;
    return MSPR_OK;
}

MsprStatus readField(const void* source, const MsprFProperty* p, uint32_t, void* data, uint32_t size) {
    if (is(p->name, "InventoryIndex")) *static_cast<int*>(data) = inventory;
    else if (is(p->name, "Category")) *static_cast<uint8_t*>(data) = category;
    else if (is(p->name, "Type")) *static_cast<uint8_t*>(data) = type;
    else if (is(p->name, "ReturnValue")) *static_cast<MsprFText*>(data) = {};
    else if (is(p->name, "Name")) *static_cast<MsprFString*>(data) = {};
    else {
        if (size != sizeof(Object*)) return MSPR_E_ARGS;
        auto& out=*static_cast<Object**>(data);
        if (is(p->name,"MyHUD")) out=source==&player && missing!=2 ? &hud : nullptr;
        else if (is(p->name,"ModalStack")) out=source==&primary && missing!=4 ? &objects[9] : nullptr;
        else if (is(p->name,"DisplayedWidget")) out=source==&objects[9] && top ? &objects[top] : nullptr;
        else if (is(p->name,"WidgetTree")) {
            out=source==&primary ? &tree : source==&objects[10] ? &bodyTree :
                source==&objects[11] ? &lineTree : source==&objects[12] ? &labelTree : nullptr;
        } else out = &objects[is(p->name,"EnhancedInputAction") ? 7 :
            is(p->name,"WBP_MessageMenuSpecific_Default") ? 11 :
            is(p->name,"message_text") ? 12 : is(p->name,"rich_text_block") ? 13 :
            is(p->name, "SelectedItem") ? 2 :
            is(p->name, "CurrentHoveredItem") ? item :
            is(p->name, "VMagicMenuViewModel") ? 3 : 4];
    }
    return MSPR_OK;
}

void setup() {
    api.size = sizeof api;
    api.version = MSPR_API_VERSION;
    api.gameTimeDateStamp = GAME_BUILD;
    api.logf = logfStub;
    api.ue = &ue;
    ue.size = sizeof ue;
    ue.version = MSPR_API_VERSION;
    ue.isGameThread = [](){ return int(thread); };
    ue.isValid = [](const Object* obj) { return int(obj != nullptr); };
    ue.weakGet = [](const MsprWeak* w) { return w->index ? &objects[w->index] : nullptr; };
    ue.weakMake = [](const Object* obj, MsprWeak* w) -> MsprStatus { w->index = obj->id; return MSPR_OK; };
    ue.runOnGameThread = [](MsprGameThreadTask task, void* arg) -> MsprStatus {
        assert(!pending);
        if (queueError) return queueError;
        pending = task; pendingArg = arg;
        return MSPR_OK;
    };
    // A keyboard watcher would restore the global Delete shortcut.
    ue.watchInput = nullptr;
    ue.unwatchInput = nullptr;
    ue.watchNewObjectsByPath = [](const char* path, uint32_t flags, MsprNewObjectHandler, void*, MsprObjectWatch** out) -> MsprStatus {
        if (!thread) { ++wrongThread; return MSPR_E_STATE; }
        assert(is(path, menuPath) && flags == MSPR_WATCH_EXACT);
        if (objectError) return objectError;
        *out = reinterpret_cast<MsprObjectWatch*>(&objectError);
        ++watches; return MSPR_OK;
    };
    ue.unwatchNewObjects = [](MsprObjectWatch* h) -> MsprStatus {
        assert(thread && h == reinterpret_cast<MsprObjectWatch*>(&objectError));
        --watches; return MSPR_OK;
    };
    ue.gameLanguage = [](const char** out) -> MsprStatus { *out = language; return MSPR_OK; };
    ue.classOf = [](const Object*) { return &cls; };
    ue.outerOf = [](const Object* obj) -> Object* {
        if (obj==&objects[1]) return &instance;
        if (obj==&instance) return &engine;
        if (obj==&engine) return &package;
        if (obj==&objects[10] || obj==&objects[15]) return foreignMessage ? &foreignTree : &tree;
        if (obj==&tree) return &primary;
        if (obj==&primary) return foreignLayout ? &foreignHud : &hud;
        if (obj==&hud) return &level;
        if (obj==&objects[11]) return &bodyTree;
        if (obj==&objects[12]) return &lineTree;
        if (obj==&objects[13]) return &labelTree;
        return nullptr;
    };
    ue.isA = [](const Object*, const MsprUClass*) { return 1; };
    ue.findClass = [](const char*, MsprUClass** out) -> MsprStatus { *out = &cls; return MSPR_OK; };
    ue.findProperty = [](const MsprUStruct*, const char* n, MsprFProperty** p) -> MsprStatus {
        prop.name = n; *p = &prop; return MSPR_OK;
    };
    ue.propertyInfo = [](const MsprFProperty* p, MsprPropertyInfo* out) -> MsprStatus {
        out->inner = &objects[6]; out->kind = is(p->name, "Name") ? MSPR_PROP_STR : MSPR_PROP_STRUCT;
        if ((promptActive || (fn.name && is(fn.name,"GetInputActionKeyText"))) && is(p->name, "ReturnValue")) {
            out->kind = MSPR_PROP_TEXT;
            out->elementSize = sizeof(MsprFText);
        }
        return MSPR_OK;
    };
    ue.readProperty = readField;
    ue.readBool = [](const void*, const MsprFProperty*, int* out) -> MsprStatus { *out = wheel; return MSPR_OK; };
    ue.callParam = [](const MsprCall* e, MsprFProperty*, void** out) -> MsprStatus { *out = e->parms; return MSPR_OK; };
    ue.findFunction = lookup;
    ue.functionInfo = [](const MsprUFunction* f, MsprFunctionInfo* out) -> MsprStatus {
        out->parmsSize = f->size; return MSPR_OK;
    };
    ue.callFunction = invoke;
    ue.stringToUtf8 = [](const MsprFString*, char* buf, uint32_t cap, uint32_t*) -> MsprStatus {
        strcpy_s(buf, cap, labelRead ? screen.c_str() : promptActive ? modelText.c_str() : "Ясновидение");
        labelRead=false;
        return MSPR_OK;
    };
    ue.constructObject = [](const MsprUClass*, Object*, const char*, uint32_t, Object** out) -> MsprStatus {
        *out = &objects[7]; return MSPR_OK;
    };
    ue.textFromUtf8 = [](const char* text, MsprFText*) -> MsprStatus { title = text; return MSPR_OK; };
    ue.textRelease = [](MsprFText*) {};
    ue.defaultObjectOf = [](const MsprUClass*) -> Object* { return &objects[4]; };
}

void rollback() {
    static int entries{}, handles[24]{}, left{};
    static bool refuse=true;
    api.log=[](MsprMod*,const char*) {};
    ue.hookCall=[](MsprUFunction*,uint32_t,MsprCallHandler,void*,MsprCallHandle** out)->MsprStatus {
        if (entries==1 && refuse) return MSPR_E_LIMIT;
        *out=reinterpret_cast<MsprCallHandle*>(&handles[entries++]); ++left; return MSPR_OK;
    };
    ue.hookFunction=[](MsprUFunction*,uint32_t,MsprPeHandler,void*,MsprPeHandle** out)->MsprStatus {
        *out=reinterpret_cast<MsprPeHandle*>(&handles[entries++]); ++left; return MSPR_OK;
    };
    ue.unhookCall=[](MsprCallHandle*)->MsprStatus {
        if (refuse) return MSPR_E_FREEZE;
        --left; return MSPR_OK;
    };
    ue.unhookFunction=[](MsprPeHandle*)->MsprStatus { --left;return MSPR_OK; };
    MsprNewObject made{};
    made.cls=&cls;
    install(nullptr,&made);
    install(nullptr,&made);
    const bool held=onEnter!=nullptr && entries==1 && left==1;
    refuse=false;
    install(nullptr,&made);
    const int before=left;
    detach();
    std::cout<<"UI release retained="<<held<<" before detach="<<before<<" after="<<left<<'\n';
    assert(held && before==9 && !left);
    // E_STATE can mean a dead handle. Consult the SDK before counting it as still live.
    onEnter=reinterpret_cast<MsprCallHandle*>(&handles[0]);
    api.handlerState=[](const void*,uint32_t*)->MsprStatus {return MSPR_E_STATE;};
    ue.unhookCall=[](MsprCallHandle*)->MsprStatus {return MSPR_E_STATE;};
    detach();
    assert(!onEnter);
    install(nullptr,&made);
    assert(left==9);
}

void run() {
    setup();
    assert(MsprSdkModInit(&api, nullptr) == 1 && watches == 0);
    canStart = true;
    thread = false;
    auto dispatch = [] {
        assert(pending);
        auto task = pending;
        pending = nullptr;
        thread = true;
        task(pendingArg);
        thread = false;
    };
    // At load time a direct new-object watch returns MSPR_E_STATE.
    const int first = MsprSdkModInit(&api, nullptr);
    std::cout << "init=" << first << " off-thread watches=" << wrongThread
              << " native starts=" << nativeStarts << '\n';
    assert(!first && pending && !wrongThread && !nativeStarts);
    objectError = MSPR_E_STATE;
    dispatch();
    assert(!watches && !menuWatch && !nativeStarts);
    assert(logLines.find("watchNewObjectsByPath status=2") != std::string::npos);
    objectError = 0;
    queueError = MSPR_E_NOT_READY;
    assert(MsprSdkModInit(&api, nullptr) == 1 && !watches && !pending && !nativeStarts);
    assert(logLines.find("runOnGameThread status=18") != std::string::npos);
    queueError = 0;
    nativeOK = false;
    assert(!MsprSdkModInit(&api, nullptr));
    dispatch();
    assert(!watches && !menuWatch && nativeStarts == 1);
    nativeOK = true;
    assert(!MsprSdkModInit(&api, nullptr));
    dispatch();
    assert(watches == 1 && nativeStarts == 2 && !wrongThread);
    std::cout << logLines;
    thread = true;
    rollback();
    assert(chord(true, false, false) && !chord(true, true, false) && chord(false, false, true));
    MsprCall event{};
    event.function = &fn;
    event.context = &objects[1];
    event.parms = &objects[4];
    MsprFText slot{};
    event.result = &slot;
    message(nullptr, &event);
    assert(observedPrompt.empty());
    enter(nullptr, &event);
    auto present = [&](bool delayed=false) {
        promptActive=true; ++promptId; permitted=0; top=delayed ? 0 : 10; hidden=0;
        event.context=&objects[14];
        event.result=&slot;
        observedPrompt.clear();
        modelText.clear();
        message(nullptr,&event);
        assert(promptActive && !permitted && observedPrompt.empty());
        modelText="KrinikSpellPrompt";
        message(nullptr,&event);
        if (delayed) {
            assert(!shown.bound && pending && !permitted);
            top=10;
            dispatch();
            thread=true;
        }
        assert(observedPrompt==modelText && shown.bound && !permitted);
        screen=expectedText; // The VM still contains the marker.
    };
    for (auto* q : {"Удалить заклинание «Звездный свет»?", "Delete the spell “Star Light”?"}) {
        expectedText=q;
        present(); answer(nullptr,&event); assert(permitted==promptId);
        modelText="?"; message(nullptr,&event); assert(!permitted && !promptActive);
        present(); answer(nullptr,&event); event.result=nullptr; message(nullptr,&event); assert(!permitted);
        present(); screen="?"; answer(nullptr,&event); assert(!permitted);
        present(true); answer(nullptr,&event); assert(permitted==promptId);
        for (int id : {1,2,3,4}) {
            present(); missing=id; answer(nullptr,&event); assert(!permitted && !promptActive); missing=0;
        }
        present(); foreignLayout=true; answer(nullptr,&event); assert(!permitted); foreignLayout=false;
        present(); foreignMessage=true; answer(nullptr,&event); assert(!permitted); foreignMessage=false;
        present(); top=0; answer(nullptr,&event); assert(!permitted);
        present(); screen="KrinikSpellPrompt"; answer(nullptr,&event); assert(!permitted);
        present(); answer(nullptr,&event); assert(permitted==promptId);
        present(); top=15; answer(nullptr,&event); assert(!permitted);
        present(); event.context=&objects[15]; answer(nullptr,&event); assert(!permitted);
        for (int h : {10,11,12,13}) { present(); hidden=h; answer(nullptr,&event); assert(!permitted); }
        present(); top=15; modelText="KrinikSpellPrompt"; message(nullptr,&event); assert(!promptActive);
    }
    top=10; hidden=0; promptActive=false; event.context=&objects[1];
    event.result = nullptr;
    enter(nullptr, &event);
    show(nullptr, &event);
    show(nullptr, &event);
    assert(added == 1 && title == "Удалить");
    MsprCall hintEvent{};
    hintEvent.function=&fn;
    hintEvent.context=&objects[6];
    hintEvent.result=&slot;
    fn.name="GetInputActionKeyText";
    keyText(nullptr,&hintEvent);
    assert(title=="Удалить");
    hintEvent.context=&objects[5];
    keyText(nullptr,&hintEvent);
    assert(title=="Shift + ЛКМ");
    language = "en";
    mounted = false;
    show(nullptr, &event);
    assert(added == 2 && title == "Delete");
    fn.name="GetInputActionKeyText";
    keyText(nullptr,&hintEvent);
    assert(title=="Shift + LMB");
    fn.name=nullptr;
    MsprCall observed = event;
    observed.context = &objects[2];
    observed.result = &objects[6];
    properties(nullptr, &observed);
    assert(currentSpellIndex() == 3 && currentMagicViewModel() == &objects[3]);
    auto click = [&] { return clickItem(nullptr,&objects[1],&fn,&objects[2],0); };
    assert(!click() && !requests);
    heldKey = VK_DELETE;
    assert(!click() && !requests);
    heldKey = VK_LSHIFT;
    assert(click() == MSPR_PE_SKIP && requests == 1 && asked == 3 && spelling == "Ясновидение");
    heldKey = 0;
    padButtons = XINPUT_GAMEPAD_A;
    assert(!click() && requests == 1);
    padButtons |= XINPUT_GAMEPAD_BACK;
    assert(click() == MSPR_PE_SKIP && requests == 2 && asked == 3);
    padButtons = 0;
    assert(!click() && requests == 2);
    assert(!clickButton(nullptr, &objects[6], nullptr, nullptr, 0));
    assert(clickButton(nullptr, &objects[5], nullptr, nullptr, 0) == MSPR_PE_SKIP && requests == 3);
    item = 8;
    assert(!request() && currentSpellIndex() == -1);
    item = 2;
    inventory = 2;
    assert(!request());
    properties(nullptr, &observed);
    assert(!request(&objects[8]) && request(&objects[2]) && asked == 2);
    for (auto c : {1, 2, 8, 18}) {
        category = static_cast<uint8_t>(c);
        properties(nullptr, &observed);
        assert(!request());
    }
    category = 4; type = 8;
    properties(nullptr, &observed);
    assert(!request());
    type = 1; inventory = 0;
    properties(nullptr, &observed);
    assert(!request());
    inventory = 1;
    properties(nullptr, &observed);
    assert(request() && asked == 1);
    wheel = true; assert(!request()); wheel = false;
    active = false; assert(!request() && !currentMagicViewModel()); active = true;
    thread = false; assert(!request() && currentSpellIndex() == -1); thread = true;
    exitMenu(nullptr, &event);
    assert(cancels == 1 && requests == 5 && !request());
    enter(nullptr, &event);
    assert(!request());
    properties(nullptr, &observed);
    assert(request());
    auto begin = Clock::now();
    for (int i = 0; i < 10000; ++i) properties(nullptr, &observed);
    std::cout << "mock UI passed, 10000 property observations in "
              << std::chrono::duration<double, std::milli>(Clock::now() - begin).count() << " ms\n";
    const int previous=cancels;
    MsprCall next=event;
    next.context=&objects[9];
    enter(nullptr,&next);
    exitMenu(nullptr,&event);
    assert(cancels==previous+1 && live(menu)==next.context);
    exitMenu(nullptr,&next);
    assert(cancels==previous+2);
}
}  // namespace test

int main() { test::run(); }
