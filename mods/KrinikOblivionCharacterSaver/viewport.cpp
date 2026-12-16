// Character Saver, Win64. A user-confirmed request reads only this process's Unreal game
// window. No desktop DC, keyboard hooks or access to any other application's pixels.
#define NOMINMAX
#include <windows.h>
#include <gdiplus.h>
#include <atomic>
#include <new>
#include <cstdio>
#include <algorithm>
#include <cwchar>
#pragma comment(lib,"gdiplus.lib")
#pragma comment(lib,"user32.lib")
#pragma comment(lib,"gdi32.lib")
namespace {
using namespace Gdiplus;
struct Job { HMODULE module; wchar_t path[MAX_PATH]; };
std::atomic<bool> busy{false};
BOOL CALLBACK findWindow(HWND h, LPARAM param) {
    DWORD pid=0;
    GetWindowThreadProcessId(h,&pid);
    if(pid!=GetCurrentProcessId() || !IsWindowVisible(h) || IsIconic(h)) return TRUE;
    wchar_t cls[64]{};
    if(!GetClassNameW(h,cls,64) || wcscmp(cls,L"UnrealWindow")) return TRUE;
    *reinterpret_cast<HWND*>(param)=h;
    return FALSE;
}
bool snapshot(const wchar_t* file) {
    HWND h=nullptr;
    EnumWindows(findWindow,reinterpret_cast<LPARAM>(&h));
    RECT client{},window{};
    POINT pt{};
    if(!h || !GetWindowRect(h,&window) || !GetClientRect(h,&client) || !ClientToScreen(h,&pt)) return false;
    const int w=window.right-window.left, height=window.bottom-window.top;
    const int side=std::min(client.right,client.bottom);
    const int x=pt.x-window.left+(client.right-side)/2, y=pt.y-window.top+(client.bottom-side)/2;
    if(side<256 || w>16384 || height>16384 || x<0 || y<0 || x+side>w || y+side>height) return false;
    Bitmap frame(w,height,PixelFormat32bppRGB);
    if(frame.GetLastStatus()!=Ok) return false;
    {
        Graphics ctx(&frame);
        auto dc=ctx.GetHDC();
        if(!dc) return false;
        DWORD pid=0;
        GetWindowThreadProcessId(h,&pid);
        const bool ok=pid==GetCurrentProcessId() && PrintWindow(h,dc,2);
        ctx.ReleaseHDC(dc);
        if(!ok) return false;
    }
    Bitmap portrait(512,512,PixelFormat24bppRGB);
    {
        Graphics dst(&portrait);
        dst.SetInterpolationMode(InterpolationModeHighQualityBicubic);
        dst.SetPixelOffsetMode(PixelOffsetModeHalf);
        if(dst.DrawImage(&frame,Rect(0,0,512,512),x,y,side,side,UnitPixel)!=Ok) return false;
    }
    int low=255,high=0;
    for(int row=60;row<448;row+=24) for(int col=60;col<448;col+=24) {
        Color sample;
        if(portrait.GetPixel(col,row,&sample)!=Ok) return false;
        low=std::min(low,int(sample.GetRed()));
        high=std::max(high,int(sample.GetRed()));
    }
    if(high-low<12) return false; // Reject black or unavailable swapchains.
    constexpr CLSID png={0x557cf406,0x1a04,0x11d3,{0x9a,0x73,0x00,0x00,0xf8,0x1e,0xf3,0x2e}};
    return portrait.Save(file,&png,nullptr)==Ok;
}
DWORD WINAPI worker(void* opaque) {
    auto job=static_cast<Job*>(opaque);
    SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    auto module=job->module;
    wchar_t tmp[MAX_PATH]{},dst[MAX_PATH]{};
    swprintf_s(tmp,L"%s.part",job->path);
    swprintf_s(dst,L"%s.png",job->path);
    ULONG_PTR token{};
    GdiplusStartupInput input;
    bool ok=false;
    if(GdiplusStartup(&token,&input,nullptr)==Ok) {
        try { ok=snapshot(tmp); } catch(...) { ok=false; }
        GdiplusShutdown(token);
    }
    if(!ok || !MoveFileW(tmp,dst)) {
        DeleteFileW(tmp);
        swprintf_s(dst,L"%s.failed",job->path);
        HANDLE err=CreateFileW(dst,GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
        if(err!=INVALID_HANDLE_VALUE) CloseHandle(err);
    }
    delete job;
    busy=false;
    FreeLibraryAndExitThread(module,0);
}
}
extern "C" __declspec(dllexport) int capture(void*) {
    if(busy.exchange(true)) return 0;
    static constexpr wchar_t folder[]=L"ue4ss\\Mods\\KrinikOblivionCharacterSaver\\Presets\\";
    wchar_t request[MAX_PATH]{};
    swprintf_s(request,L"%scapture.request",folder);
    FILE* f=nullptr;
    unsigned long long id=0;
    if(!_wfopen_s(&f,request,L"rb")) {
        if(fscanf_s(f,"%llu",&id)!=1) id=0;
        fclose(f);
    }
    if(!id) {busy=false;return 0;}
    auto job=new(std::nothrow) Job{};
    if(!job) {busy=false;return 0;}
    swprintf_s(job->path,L"%scapture-%llu",folder,id);
    if(GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS,reinterpret_cast<LPCWSTR>(&worker),&job->module)) {
        auto thread=CreateThread(nullptr,0,worker,job,0,nullptr);
        if(thread){ CloseHandle(thread);return 0; }
        FreeLibrary(job->module);
    }
    delete job;
    busy=false;
    return 0;
}
