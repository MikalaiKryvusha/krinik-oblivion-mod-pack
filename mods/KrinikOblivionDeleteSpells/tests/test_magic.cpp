// A controlled reflection surface for the real callbacks. Never load a game or delete a spell.
#include "magic.cpp"
#include <cassert>
#include <iostream>

struct MsprUObject { int id{}; };
struct MsprUClass : MsprUObject {};
struct MsprUFunction { const char* name{}; uint32_t size{}; };
struct MsprFProperty { const char* name{}; };
namespace test {
using namespace magic_ui;
MsprUObject objects[10]{{0}, {1}, {2}, {3}, {4}, {5}, {6}, {7}, {8}, {9}};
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
void logfStub(MsprMod*, const char*, ...) {}
bool is(const char* x, const char* y) { return !std::strcmp(x, y); }

MsprStatus lookup(const MsprUClass*, const char* name, MsprUFunction** result) {
    fn.name = name;
    fn.size = is(name, "AddInputHint") ? 40 : is(name, "Get Bound Action Widget") ? 16 :
              is(name, "GetInventoryIndex") ? 4 : 1;
    *result = &fn;
    return MSPR_OK;
}

MsprStatus invoke(MsprUObject*, MsprUFunction* f, void* params, uint32_t size) {
    assert(size == f->size);
    if (is(f->name, "IsActivated")) *static_cast<uint8_t*>(params) = active;
    else if (is(f->name, "GetInventoryIndex")) *static_cast<int*>(params) = inventory;
    else if (is(f->name, "Get Bound Action Widget")) {
        Object* value = mounted ? &objects[5] : nullptr;
        std::memcpy(static_cast<char*>(params) + sizeof value, &value, sizeof value);
    } else if (is(f->name, "AddInputHint")) {
        ++added;
        mounted = true;
    } else if (!is(f->name, "SetVisibility")) return MSPR_E_ARGS;
    return MSPR_OK;
}

MsprStatus readField(const void*, const MsprFProperty* p, uint32_t, void* data, uint32_t size) {
    if (is(p->name, "InventoryIndex")) *static_cast<int*>(data) = inventory;
    else if (is(p->name, "Category")) *static_cast<uint8_t*>(data) = category;
    else if (is(p->name, "Type")) *static_cast<uint8_t*>(data) = type;
    else if (is(p->name, "Name")) *static_cast<MsprFString*>(data) = {};
    else {
        if (size != sizeof(Object*)) return MSPR_E_ARGS;
        *static_cast<Object**>(data) = &objects[is(p->name, "CurrentHoveredItem") ? item :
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
    ue.watchInput = [](uint32_t, int32_t, uint32_t, MsprInputHandler, void*, MsprInputWatch**) -> MsprStatus {
        ++watches; return MSPR_OK;
    };
    ue.watchNewObjectsByPath = [](const char*, uint32_t, MsprNewObjectHandler, void*, MsprObjectWatch**) -> MsprStatus {
        ++watches; return MSPR_OK;
    };
    ue.gameLanguage = [](const char** out) -> MsprStatus { *out = language; return MSPR_OK; };
    ue.classOf = [](const Object*) { return &cls; };
    ue.isA = [](const Object*, const MsprUClass*) { return 1; };
    ue.findClass = [](const char*, MsprUClass** out) -> MsprStatus { *out = &cls; return MSPR_OK; };
    ue.findProperty = [](const MsprUStruct*, const char* n, MsprFProperty** p) -> MsprStatus {
        prop.name = n; *p = &prop; return MSPR_OK;
    };
    ue.propertyInfo = [](const MsprFProperty* p, MsprPropertyInfo* out) -> MsprStatus {
        out->inner = &objects[6]; out->kind = is(p->name, "Name") ? MSPR_PROP_STR : MSPR_PROP_STRUCT;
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
        strcpy_s(buf, cap, "Ясновидение"); return MSPR_OK;
    };
    ue.constructObject = [](const MsprUClass*, Object*, const char*, uint32_t, Object** out) -> MsprStatus {
        *out = &objects[7]; return MSPR_OK;
    };
    ue.textFromUtf8 = [](const char* text, MsprFText*) -> MsprStatus { title = text; return MSPR_OK; };
    ue.textRelease = [](MsprFText*) {};
}

void run() {
    setup();
    assert(MsprSdkModInit(&api, nullptr) == 1 && watches == 0);
    canStart = true;
    assert(MsprSdkModInit(&api, nullptr) == 0 && watches == 2);
    assert(chord(true, false, false) && !chord(true, true, false) && chord(false, false, true));
    MsprCall event{};
    event.function = &fn;
    event.context = &objects[1];
    event.parms = &objects[4];
    enter(nullptr, &event);
    show(nullptr, &event);
    show(nullptr, &event);
    assert(added == 1 && title == "Del  Удалить");
    language = "en";
    mounted = false;
    show(nullptr, &event);
    assert(added == 2 && title == "Del  Delete");
    MsprCall observed = event;
    observed.context = &objects[2];
    observed.result = &objects[6];
    properties(nullptr, &observed);
    assert(currentSpellIndex() == 3 && currentMagicViewModel() == &objects[3]);
    MsprInput input{};
    input.keyText = "Delete";
    input.action = MSPR_KEY_PRESSED;
    assert(key(nullptr, &input) == 1 && requests == 1 && asked == 3 && spelling == "Ясновидение");
    input.action = MSPR_KEY_REPEAT;
    assert(!key(nullptr, &input));
    assert(!clickButton(nullptr, &objects[6], nullptr, nullptr, 0));
    assert(clickButton(nullptr, &objects[5], nullptr, nullptr, 0) == MSPR_PE_SKIP && requests == 2);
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
    assert(cancels == 1 && requests == 4 && !request());
    enter(nullptr, &event);
    assert(!request());
    properties(nullptr, &observed);
    assert(request());
    auto begin = Clock::now();
    for (int i = 0; i < 10000; ++i) properties(nullptr, &observed);
    std::cout << "mock UI passed, 10000 property observations in "
              << std::chrono::duration<double, std::milli>(Clock::now() - begin).count() << " ms\n";
}
}  // namespace test

int main() { test::run(); }
