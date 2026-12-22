// KrinikOblivionSSRFix 1.0.0. First-person models no longer block reflections on water. Oblivion Remastered x64, OBSE64.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "water_trace.hpp"
#include <cstdint>
#include <cstdio>
#include <cwchar>

namespace ssr {
static LONG started=0;
static wchar_t logPath[MAX_PATH*2]{};

static void write(const char* text) {
    FILE* f=nullptr;
    if (!logPath[0] || _wfopen_s(&f,logPath,L"at") || !f) return;
    SYSTEMTIME t; GetLocalTime(&t);
    fprintf(f,"%04d-%02d-%02d %02d:%02d:%02d %s\n",t.wYear,t.wMonth,t.wDay,t.wHour,t.wMinute,t.wSecond,text);
    fclose(f);
}
// Averages since the previous line. File output stays on this thread, away from the game and its renderer.
static DWORD WINAPI report(void*) {
    LARGE_INTEGER f; QueryPerformanceFrequency(&f);
    UINT64 last=0,known=0;
    auto next=GetTickCount64()+60000;
    for (;;) {
#ifdef SSR_DIAGNOSTIC
        preparation.serve(200);
        wchar_t dump[MAX_PATH*2]; wcscpy_s(dump,logPath);
        if (auto dot=wcsrchr(dump,L'.')) { wcscpy_s(dot,8,L".bin"); world.saveDump(dump); wcscpy_s(dot,16,L".trace.bin"); traceOutputs.save(dump); }
#else
        preparation.serve(DWORD(std::max<LONGLONG>(LONGLONG(next)-LONGLONG(GetTickCount64()),1)));
#endif
        if (known!=preparation.prepared) {
            known=preparation.prepared;
            char text[96]; sprintf_s(text,"prepared depth size %llu in %llu ms, away from the renderer",known,preparation.milliseconds.load());
            write(text);
        }
        if (GetTickCount64()<next) continue;
        next=GetTickCount64()+60000;
        const UINT64 traces=stats.traces;
        if (traces==last) continue;
        last=traces;
        auto line=[&](Timing& t,double scale,double& mean,double& worst) {
            const double n=double(t.count.exchange(0));
            mean=n?double(t.ticks.exchange(0))*scale/n:0;
            worst=double(t.worst.exchange(0))*scale;
        };
        double rm,rw,sm,sw,gm,gw;
        const double us=1e6/double(f.QuadPart);
        line(stats.record,us,rm,rw); line(stats.submit,us,sm,sw); line(world.cost,1,gm,gw);
        char text[640];
        sprintf_s(text,"water traces %llu, replaced %llu, with a marked model %llu, model without a mask %llu, mask ended in another list %llu, unresolved %llu, waiting %llu, size mismatch %llu, late %llu, expired %llu | "
                  "CPU us record %.1f worst %.1f, submit %.1f worst %.1f | GPU us %.0f worst %.0f",
                  stats.traces.load(),stats.replaced.load(),stats.masked.load(),stats.missing.load(),stats.split.load(),stats.unresolved.load(),stats.waiting.load(),stats.mismatched.load(),
                  world.busy.load(),stats.expired.load(),rm,rw,sm,sw,gm,gw);
        write(text);
    }
}
static HRESULT WINAPI onCreateDevice(IUnknown* adapter,D3D_FEATURE_LEVEL level,REFIID id,void** out) {
    const auto hr=createDevice(adapter,level,id,out);
    if (SUCCEEDED(hr) && out && *out && !InterlockedCompareExchange(&started,1,0))
        write(hook(*out)?"Direct3D 12 ready":"Direct3D 12 methods are unavailable. The game renders as usual.");
    return hr;
}
static bool start(HMODULE self) {
    const DWORD n=GetModuleFileNameW(self,logPath,_countof(logPath));
    wchar_t* dot=n && n<_countof(logPath)?wcsrchr(logPath,L'.'):nullptr;
    if (!dot || wcscpy_s(dot,_countof(logPath)-(dot-logPath),L".log")) logPath[0]=0;
    auto module=LoadLibraryExW(L"d3d12.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
    auto entry=module?reinterpret_cast<void*>(GetProcAddress(module,"D3D12CreateDevice")):nullptr;
    if (!entry || MH_Initialize()!=MH_OK ||
        MH_CreateHook(entry,reinterpret_cast<void*>(&onCreateDevice),reinterpret_cast<void**>(&createDevice))!=MH_OK ||
        MH_EnableHook(entry)!=MH_OK) {
        write("Direct3D 12 entry point is unavailable. The game renders as usual.");
        return false;
    }
    write("KrinikOblivionSSRFix 1.0.0 build 1 loaded");
    if (auto thread=CreateThread(nullptr,0,&report,nullptr,0,nullptr)) CloseHandle(thread);
    return true;
}
}

static HMODULE module=nullptr;
BOOL WINAPI DllMain(HINSTANCE self,DWORD reason,void*) {
    if (reason==DLL_PROCESS_ATTACH) module=self;
    return TRUE;
}

#ifdef SSR_FIXTURE
// The stand compiles its own trace shader, so it supplies the identifier.
extern "C" __declspec(dllexport) bool startFixture() { return ssr::start(module); }
extern "C" __declspec(dllexport) void traceIdentifier(const unsigned char* id) { std::copy_n(id,16,ssr::traceShader.data()); }
extern "C" __declspec(dllexport) void counters(UINT64* out) {
    out[0]=ssr::stats.traces; out[1]=ssr::stats.replaced; out[2]=ssr::stats.masked; out[3]=ssr::stats.unresolved;
    out[4]=ssr::stats.mismatched; out[5]=ssr::world.busy; out[6]=ssr::stats.expired; out[7]=ssr::notes.pending; out[8]=ssr::stats.split; out[9]=ssr::stats.missing;
}
#else
namespace {
using U=std::uint32_t;
struct VersionData {
    U format,version;
    char name[256],author[256];
    U addresses,structures,games[16],minimum,nonBreaking,breaking;
    unsigned char reserved[512];
};
struct Runtime { U extender,game,editor,isEditor; };
static_assert(sizeof(VersionData)==0x45c);
constexpr U retail=0x12000690,obse022=0x12000660;
}
extern "C" __declspec(dllexport) const VersionData OBSEPlugin_Version{
    1,1,"KrinikOblivionSSRFix","Krinik",2,0,{retail,obse022},0,0,0,{}
};
extern "C" __declspec(dllexport) bool OBSEPlugin_Load(const Runtime* runtime) {
    if (!runtime || runtime->isEditor || (runtime->game!=retail && runtime->game!=obse022)) return false;
    // The shader identifier and the resource states were inspected on exactly this executable.
    auto image=reinterpret_cast<const unsigned char*>(GetModuleHandleW(nullptr));
    auto dos=reinterpret_cast<const IMAGE_DOS_HEADER*>(image);
    auto nt=reinterpret_cast<const IMAGE_NT_HEADERS64*>(image+dos->e_lfanew);
    if (nt->FileHeader.TimeDateStamp!=0xf19077a4 || nt->OptionalHeader.SizeOfImage!=0x9e1e000) return false;
    return ssr::start(module);
}
#endif
