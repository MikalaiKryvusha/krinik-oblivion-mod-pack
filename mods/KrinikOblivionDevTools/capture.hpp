#pragma once
#include <windows.h>
#include <cstdint>
#include <cwchar>

namespace kt {
using U = std::uint32_t;
using Q = std::uint64_t;
enum Event : U { Reset=1, Close, Submit, Pipeline, Index, Draw, Indexed, Dispatch,
    Indirect, Targets, Stencil, Transition, Copy, Rtv, Dsv, ComputeTable, TextureCopy,
    ViewCopy, ComputeSignature, GraphicsSignature, GraphicsTable, TargetResource,
    PipelineInfo=32, Shader, UnknownStream, Heap, Range };

struct alignas(64) Header {
    U magic, version, pid, bytes;
    volatile LONG active, writers, used, limit, overflow, definitions, lost, status;
    U capacity, maxDefs, reserved[2];
};
struct Row {
    volatile LONG ready;
    U type;
    Q object,a,b,c,d,e,f;
};
constexpr U capacity=1024*1024, maxDefs=131072;
struct Recording {
    Header header;
    Row definitions[maxDefs];
    Row events[capacity];
};
static_assert(sizeof(Row)==64 && sizeof(Header)==64 && sizeof(void*)==8);
inline Recording* shared=nullptr;
inline HANDLE recordingHandle=nullptr;

inline void emit(Event kind, const void* obj, Q a=0,Q b=0,Q c=0,Q d=0,Q e=0,Q f=0) noexcept {
    auto& h=shared->header;
    const bool info=kind>=PipelineInfo;
    const LONG epoch=info ? 1 : h.active;
    if (!epoch) return;
    if (!info) {
        InterlockedIncrement(&h.writers);
        if (epoch!=h.active) { InterlockedDecrement(&h.writers); return; }
    }
    LONG i=InterlockedIncrement(info ? &h.definitions : &h.used)-1;
    auto bound=info ? maxDefs : ((U(h.limit)<capacity) ? U(h.limit) : capacity);
    if (U(i)<bound) {
        auto& r=info ? shared->definitions[i] : shared->events[i];
        r.type=kind; r.object=Q(obj); r.a=a; r.b=b; r.c=c; r.d=d; r.e=e; r.f=f;
        InterlockedExchange(&r.ready,epoch);
    } else if (info) {
        InterlockedExchange(&h.lost,1);
    } else {
        InterlockedExchange(&h.overflow,1);
        InterlockedCompareExchange(&h.active,0,epoch);
    }
    if (!info) InterlockedDecrement(&h.writers);
}

inline bool create() {
    wchar_t name[96];
    swprintf_s(name,L"Local\\KrinikOblivionDevTools.%lu",GetCurrentProcessId());
    HANDLE file=CreateFileMappingW(INVALID_HANDLE_VALUE,nullptr,PAGE_READWRITE,0,sizeof(Recording),name);
    if (!file) return false;
    if (GetLastError()==ERROR_ALREADY_EXISTS) { CloseHandle(file); return false; }
    shared=static_cast<Recording*>(MapViewOfFile(file,FILE_MAP_ALL_ACCESS,0,0,sizeof(Recording)));
    if (!shared) { CloseHandle(file); return false; }
    // Keep the name discoverable by controllers that connect after startup.
    recordingHandle=file;
    auto& h=shared->header;
    h.pid=GetCurrentProcessId(); h.version=2; h.bytes=sizeof(Recording);
    h.reserved[1]=GetTickCount()|1u;
    h.maxDefs=maxDefs; h.capacity=capacity; h.limit=capacity;
    h.magic=0x3154444b;
    return true;
}
}
