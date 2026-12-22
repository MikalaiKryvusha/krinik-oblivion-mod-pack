// KrinikOblivionSSRFix 1.0.0. First-person models no longer block reflections on water. Oblivion Remastered x64, OBSE64.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "submission.hpp"
#include <cstdint>
#include <cstdio>
#include <cwchar>

namespace ssr {
static LONG started=0;
static std::atomic<bool> ready{false};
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
        preparation.serve(100);
        wchar_t dump[MAX_PATH*2]; wcscpy_s(dump,logPath);
        if (auto dot=wcsrchr(dump,L'.')) { wcscpy_s(dot,16,L".frame.bin"); if (known) frameDump.save(dump,lists.completed()); }
#else
        preparation.serve(DWORD(std::max<LONGLONG>(LONGLONG(next)-LONGLONG(GetTickCount64()),1)));
#endif
        if (known!=preparation.prepared) {
            known=preparation.prepared;
            char text[128]; sprintf_s(text,"prepared texture set %llu in %llu ms, away from the renderer, video memory %llu MB",known,preparation.milliseconds.load(),memory.load()>>20);
            write(text);
        }
        if (GetTickCount64()<next) continue;
        next=GetTickCount64()+60000;
        const UINT64 frames=stats.frames;
        if (frames==last) continue;
        last=frames;
        auto line=[&](Timing& t,double scale,double& mean,double& worst) {
            const double n=double(t.count.exchange(0));
            mean=n?double(t.ticks.exchange(0))*scale/n:0;
            worst=double(t.worst.exchange(0))*scale;
        };
        double rm,rw,sm,sw,pm,pw,cm,cw,gm,gw,vm,vw,fm,fw;
        const double us=1e6/double(f.QuadPart);
        line(stats.record,us,rm,rw); line(stats.submit,us,sm,sw);
        line(layers.splitCost,1,pm,pw); line(layers.restoreCost,1,cm,cw); line(world.cost,1,gm,gw);
        line(light.surveyCost,1,vm,vw); line(light.finishCost,1,fm,fw);
        char text[1100];
        sprintf_s(text,"layer: %s, formats %016llx | frames %llu, in the known order %llu, models kept apart %llu, hidden world %llu, finished pictures %llu, late %llu, torn %llu, broken %llu (last %llx), guessed states %llu, waits %llu | "
                  "water traces %llu, replaced %llu, unresolved %llu, waiting %llu, size mismatch %llu, far traces %llu, replaced %llu, alone %llu | "
                  "CPU us trace %.1f worst %.1f, submit %.1f worst %.1f | GPU us split %.0f worst %.0f, restore %.0f worst %.0f, trace depth %.0f worst %.0f, survey %.0f worst %.0f, finish %.0f worst %.0f",
                  stats.layer.load(),stats.formats.load(),frames,stats.ordered.load(),stats.models.load(),stats.hidden.load(),stats.finished.load(),stats.late.load(),stats.torn.load(),stats.broken.load(),stats.retreat.load(),stats.guessed.load(),lists.waits.load(),
                  stats.traces.load(),stats.replaced.load(),stats.unresolved.load(),stats.waiting.load(),stats.mismatched.load(),stats.farTraces.load(),stats.farReplaced.load(),stats.farAlone.load(),
                  rm,rw,sm,sw,pm,pw,cm,cw,gm,gw,vm,vw,fm,fw);
        write(text);
    }
}
static HRESULT WINAPI onCreateDevice(IUnknown* adapter,D3D_FEATURE_LEVEL level,REFIID id,void** out) {
    const auto hr=createDevice(adapter,level,id,out);
    if (SUCCEEDED(hr) && out && *out && !InterlockedCompareExchange(&started,1,0)) {
        ready=hook(*out);
        write(ready?"Direct3D 12 ready":"Direct3D 12 methods are unavailable. The game renders as usual.");
    }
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

// Asked by KrinikFirstPersonMarks.lua, which marks the models only when this plugin uses the marks. The shape is a Lua
// C function without Lua headers: 1 hands the argument of the caller back to him, 0 hands back nothing.
extern "C" __declspec(dllexport) int firstPersonMarks(void*) { return ssr::ready?1:0; }

#ifdef SSR_FIXTURE
// The stand compiles its own shaders, so it supplies the identifiers. It also reads the layer.
extern "C" __declspec(dllexport) bool startFixture() { return ssr::start(module); }
extern "C" __declspec(dllexport) void shaderIdentifier(UINT which,const unsigned char* id) { std::copy_n(id,16,ssr::shaders[which].data()); }
extern "C" __declspec(dllexport) UINT hiddenLayer(ID3D12Resource** depth,ID3D12Resource** colors) {
    auto l=ssr::active.load();
    if (!l) return 0;
    *depth=l->worldDepth.Get();
    for (UINT i=0;i<l->layout.colors;++i) colors[i]=l->color[i].Get();
    colors[l->layout.colors]=l->velocity.Get(); colors[l->layout.colors+1]=l->previous.Get();
    return l->layout.colors;
}
extern "C" __declspec(dllexport) void counters(UINT64* out) {
    auto& s=ssr::stats;
    out[0]=s.frames; out[1]=s.ordered; out[2]=s.models; out[3]=s.hidden; out[4]=s.broken; out[5]=s.guessed; out[6]=s.traces; out[7]=s.replaced;
    out[8]=s.unresolved; out[9]=s.mismatched; out[10]=ssr::lists.waits; out[11]=ssr::notes.pending; out[12]=s.farTraces; out[13]=s.farReplaced; out[14]=s.late; out[15]=s.torn;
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
