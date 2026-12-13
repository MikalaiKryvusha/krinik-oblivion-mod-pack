// Runtime for the private 1.512.105.0 Full trial. CommonLibOB64 layout references
// RE/T/TESQuest.h, RE/T/TESLevCreature.h, RE/L/LEVELED_OBJECT.h, RE/N/NiTMapBase.h.
// The compiler binds each private selector to its two legal targets. Only the form
// field of these dedicated 100-entry lists may change, never counts or ownership.
#define NOMINMAX
#include <windows.h>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include "choices.hpp"

namespace {
using U = std::uint32_t;
struct Form { void *v; unsigned char kind; unsigned char padding[7]; U id; void* file; };
struct Link { Link* next; U id; Form* form; };
struct Registry { void* v; U capacity; Link** data; };
struct Entry { unsigned short level; Form* form; unsigned short count; };
struct Node { Entry* item; Node* next; };
static_assert(offsetof(Form, id)==0x10 && offsetof(Form, file)==0x18 && offsetof(Entry,count)==0x10);

Form* lookup(Registry* map, U id) {
    if (!map || !map->data || map->capacity < 100 || map->capacity > 10000000) return nullptr;
    auto it=map->data[id % map->capacity];
    for (unsigned step=0; it && step<1024; ++step, it=it->next)
        if (it->id==id && it->form && it->form->id==id) return it->form;
    return nullptr;
}
bool belongs(Form* f, const char* file) {
    return f && f->file && !_strnicmp(static_cast<char*>(f->file)+0x28,file,260);
}
auto list(Form* f) {
    return f && f->kind==0x25 ? reinterpret_cast<Node*>(reinterpret_cast<char*>(f)+0x50) : nullptr;
}
int phase(Registry* map) {
    constexpr U quests[]={0x1e725,0x1e728,0xc20b,0x2a38f};
    for (int i=3;i>=0;--i) {
        auto q=lookup(map, quests[i]);
        if (!q || q->kind!=0x3b) return -1;
        if (*(reinterpret_cast<unsigned char*>(q)+0xb8)>=100) return i+1;
    }
    return 0;
}
struct Change { Entry* slot; Form* target; };
// Validate the complete batch before writing. Each group uses a single count-one entry.
int apply(Registry* map, int stage) {
    auto root=list(lookup(map,0x343DD));
    if (!root || !root->item || !belongs(root->item->form,"KrinikOblivionNPCManager.esp")) return -1;
    const auto index=root->item->form->id & 0xff000000u;
    std::array<Change, std::size(choices)*100> plan;
    size_t used=0;
    for (const auto& spec:choices) {
        auto owner=lookup(map,index | spec.key);
        if (!belongs(owner,"KrinikOblivionNPCManager.esp")) return -2;
        auto node=list(owner);
        Form *normal=nullptr, *guest=nullptr;
        Entry* slots[100];
        unsigned count=0;
        for (;node;node=node->next) {
            auto slot=node->item;
            if (count>=100 || !slot || slot->count!=1 || slot->level!=1 || !slot->form) return -3;
            auto f=slot->form;
            if (f->id==(index|spec.guest) && belongs(f,"KrinikOblivionNPCManager.esp")) guest=f;
            else if (spec.normal>>24==4 && f->id==(index|(spec.normal&0xffffff)) &&
                     belongs(f,"KrinikOblivionNPCManager.esp")) normal=f;
            else if (spec.normal>>24==2 && (f->id&0xffffff)==(spec.normal&0xffffff) &&
                     belongs(f,"ORWOUnleveled.esp")) normal=f;
            else if (spec.normal>>24==0 && f->id==spec.normal) normal=f;
            else return -4;
            slots[count++]=slot;
        }
        if (count!=100 || !guest || !normal) return -5;
        for (unsigned i=0;i<100;++i) {
            auto target=i<rates[stage]?guest:normal;
            if (slots[i]->form!=target) plan[used++]={slots[i],target};
        }
    }
    for (size_t i=0;i<used;++i) plan[i].slot->form=plan[i].target;
    return static_cast<int>(used);
}
void sync(bool reload) {
    static int previous=-1;
    auto exe=reinterpret_cast<unsigned char*>(GetModuleHandleW(nullptr));
    auto header=reinterpret_cast<IMAGE_NT_HEADERS64*>(exe+reinterpret_cast<IMAGE_DOS_HEADER*>(exe)->e_lfanew);
    if (header->FileHeader.TimeDateStamp!=stamp || header->OptionalHeader.SizeOfImage!=imageSize) return;
    auto map=reinterpret_cast<Registry*>(exe+allForms);
    const int stage=phase(map);
    if (reload) previous=-1;
    if (stage<0 || stage==previous) return;
    int changed=apply(map,stage);
    if (changed>=0) previous=stage;
    wchar_t file[MAX_PATH]{};
    auto len=GetModuleFileNameW(nullptr,file,MAX_PATH);
    if (!len || len>=MAX_PATH || !wcsrchr(file,L'\\')) return;
    *(wcsrchr(file,L'\\')+1)=0;
    if (wcscat_s(file,L"KrinikOblivionNPCManager.log")) return;
    FILE* log=nullptr;
    if (!_wfopen_s(&log,file,L"at")) {
        SYSTEMTIME tm{}; GetLocalTime(&tm);
        fprintf(log,"%04d-%02d-%02d %02d:%02d:%02d phase=%d percent=%u selectors=%zu changed=%d\n",
            tm.wYear,tm.wMonth,tm.wDay,tm.wHour,tm.wMinute,tm.wSecond,stage,rates[stage],std::size(choices),changed);
        fclose(log);
    }
}
}
extern "C" __declspec(dllexport) int update(void*) {
    __try { sync(false); }
    __except(EXCEPTION_EXECUTE_HANDLER) { OutputDebugStringW(L"KrinikOblivionNPCManager: unsupported data layout"); }
    return 0;
}
extern "C" __declspec(dllexport) int reload(void*) {
    __try { sync(true); }
    __except(EXCEPTION_EXECUTE_HANDLER) { OutputDebugStringW(L"KrinikOblivionNPCManager: reload unavailable"); }
    return 0;
}
