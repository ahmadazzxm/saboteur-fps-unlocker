#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <d3d9.h>
#include <cstring>
#include <cstdint>

// ---- XInput forwarding ----
static HMODULE g_xi = nullptr;
typedef DWORD (WINAPI *fn_GetState)(DWORD,void*);
typedef DWORD (WINAPI *fn_SetState)(DWORD,void*);
typedef DWORD (WINAPI *fn_GetCaps) (DWORD,DWORD,void*);
typedef void  (WINAPI *fn_Enable)  (BOOL);
static fn_GetState g_GetState = nullptr;
static fn_SetState g_SetState = nullptr;
static fn_GetCaps  g_GetCaps  = nullptr;
static fn_Enable   g_Enable   = nullptr;
extern "C" {
__declspec(dllexport) DWORD WINAPI XInputGetState(DWORD i,void* s)          {return g_GetState?g_GetState(i,s):0x48F;}
__declspec(dllexport) DWORD WINAPI XInputSetState(DWORD i,void* v)          {return g_SetState?g_SetState(i,v):0x48F;}
__declspec(dllexport) DWORD WINAPI XInputGetCapabilities(DWORD i,DWORD f,void* c){return g_GetCaps?g_GetCaps(i,f,c):0x48F;}
__declspec(dllexport) void  WINAPI XInputEnable(BOOL e)                      {if(g_Enable)g_Enable(e);}
}

// ---- D3D9 hook types ----
typedef IDirect3D9* (WINAPI *fn_Create9)(UINT);
typedef HRESULT     (WINAPI *fn_CrDev)  (IDirect3D9*,UINT,D3DDEVTYPE,HWND,DWORD,D3DPRESENT_PARAMETERS*,IDirect3DDevice9**);
typedef HRESULT     (WINAPI *fn_Reset)  (IDirect3DDevice9*,D3DPRESENT_PARAMETERS*);
typedef HRESULT     (WINAPI *fn_Present)(IDirect3DDevice9*,const RECT*,const RECT*,HWND,const RGNDATA*);
static fn_Create9 g_realCreate9   = nullptr;
static fn_CrDev   g_realCreateDev = nullptr;
static fn_Reset   g_realReset     = nullptr;
static fn_Present g_realPresent   = nullptr;

// ---- IAT / vtable helpers ----
static void* PatchIAT(HMODULE mod, const char* dll, const char* func, void* hook) {
    auto* base=(BYTE*)mod;
    auto* dos=(IMAGE_DOS_HEADER*)base; if(dos->e_magic!=IMAGE_DOS_SIGNATURE) return nullptr;
    auto* nt=(IMAGE_NT_HEADERS*)(base+dos->e_lfanew);
    DWORD irva=nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress;
    if(!irva) return nullptr;
    auto* desc=(IMAGE_IMPORT_DESCRIPTOR*)(base+irva);
    for(;desc->Name;++desc){
        if(_stricmp((char*)(base+desc->Name),dll)!=0) continue;
        auto* orig=(IMAGE_THUNK_DATA*)(base+desc->OriginalFirstThunk);
        auto* thnk=(IMAGE_THUNK_DATA*)(base+desc->FirstThunk);
        for(;orig->u1.AddressOfData;++orig,++thnk){
            if(IMAGE_SNAP_BY_ORDINAL(orig->u1.Ordinal)) continue;
            auto* ibn=(IMAGE_IMPORT_BY_NAME*)(base+orig->u1.AddressOfData);
            if(_stricmp((char*)ibn->Name,func)!=0) continue;
            void* old=(void*)thnk->u1.Function;
            DWORD p; VirtualProtect(&thnk->u1.Function,sizeof(void*),PAGE_READWRITE,&p);
            thnk->u1.Function=(ULONG_PTR)hook;
            VirtualProtect(&thnk->u1.Function,sizeof(void*),p,&p);
            return old;
        }
    }
    return nullptr;
}
static void PatchVtbl(void** vtbl, int idx, void* hook, void** old) {
    DWORD p; VirtualProtect(&vtbl[idx],sizeof(void*),PAGE_READWRITE,&p);
    if(old) *old=vtbl[idx]; vtbl[idx]=hook;
    VirtualProtect(&vtbl[idx],sizeof(void*),p,&p);
}

// ---- frame limiter state ----
static LONGLONG g_ticksPerFrame = 0;
static LONGLONG g_lastTick      = 0;
static int      g_fpsTarget     = 120;

static int ReadConfigInt(const char* key, int def) {
    char path[MAX_PATH];
    GetModuleFileNameA(nullptr, path, MAX_PATH);
    char* sl = strrchr(path, '\\'); if (sl) { sl[1]='\0'; strcat_s(path,"saboteur_config.ini"); }
    return GetPrivateProfileIntA("Settings", key, def, path);
}

// ---- Present hook: sleep-based 120fps cap ----
static HRESULT WINAPI Hook_Present(IDirect3DDevice9* dev,
        const RECT* s, const RECT* d, HWND w, const RGNDATA* r) {
    if (g_ticksPerFrame > 0) {
        LARGE_INTEGER now;
        QueryPerformanceCounter(&now);
        LONGLONG elapsed = now.QuadPart - g_lastTick;
        if (elapsed < g_ticksPerFrame) {
            LONGLONG remain = g_ticksPerFrame - elapsed;
            LARGE_INTEGER freq; QueryPerformanceFrequency(&freq);
            DWORD ms = (DWORD)(remain * 1000 / freq.QuadPart);
            if (ms > 1) Sleep(ms - 1);
            do { QueryPerformanceCounter(&now); }
            while (now.QuadPart - g_lastTick < g_ticksPerFrame);
        }
        g_lastTick = now.QuadPart;
    }
    return g_realPresent(dev,s,d,w,r);
}

// ---- Reset hook: keep VSync off across device resets ----
static HRESULT WINAPI Hook_Reset(IDirect3DDevice9* dev, D3DPRESENT_PARAMETERS* pp) {
    if (pp) pp->PresentationInterval = D3DPRESENT_INTERVAL_IMMEDIATE;
    return g_realReset(dev,pp);
}

static bool g_devHooked = false;
static void HookDevice(IDirect3DDevice9* dev) {
    if (!dev || g_devHooked) return; g_devHooked = true;
    void** vtbl = *reinterpret_cast<void***>(dev);
    PatchVtbl(vtbl, 16, (void*)Hook_Reset,   (void**)&g_realReset);
    PatchVtbl(vtbl, 17, (void*)Hook_Present,  (void**)&g_realPresent);
}

// ---- CreateDevice hook: disable VSync, init frame limiter ----
static HRESULT WINAPI Hook_CreateDevice(IDirect3D9* d3d, UINT adapter, D3DDEVTYPE type,
        HWND focus, DWORD flags, D3DPRESENT_PARAMETERS* pp, IDirect3DDevice9** out) {
    if (pp) pp->PresentationInterval = D3DPRESENT_INTERVAL_IMMEDIATE;
    HRESULT hr = g_realCreateDev(d3d,adapter,type,focus,flags,pp,out);
    if (SUCCEEDED(hr) && out && *out) {
        if (g_ticksPerFrame == 0) {
            LARGE_INTEGER freq; QueryPerformanceFrequency(&freq);
            g_ticksPerFrame = freq.QuadPart / g_fpsTarget;
            LARGE_INTEGER now; QueryPerformanceCounter(&now);
            g_lastTick = now.QuadPart;
        }
        g_devHooked = false;
        HookDevice(*out);
    }
    return hr;
}

static bool g_d3dHooked = false;
static void HookD3D(IDirect3D9* d3d) {
    if (!d3d || g_d3dHooked) return; g_d3dHooked = true;
    void** vtbl = *reinterpret_cast<void***>(d3d);
    PatchVtbl(vtbl, 16, (void*)Hook_CreateDevice, (void**)&g_realCreateDev);
}
static IDirect3D9* WINAPI Hook_Direct3DCreate9(UINT sdk) {
    IDirect3D9* d3d = g_realCreate9(sdk); if (d3d) HookD3D(d3d); return d3d;
}

// ---- .rdata patcher ----
static void PatchFPSCap(float targetFPS) {
    HMODULE exe = GetModuleHandleA(nullptr); if (!exe) return;
    auto* base = (BYTE*)exe;
    auto* dos  = (IMAGE_DOS_HEADER*)base; if (dos->e_magic != IMAGE_DOS_SIGNATURE) return;
    auto* nt   = (IMAGE_NT_HEADERS*)(base + dos->e_lfanew);
    BYTE* rdata = nullptr; DWORD rsize = 0;
    auto* sec = IMAGE_FIRST_SECTION(nt);
    for (WORD i = 0; i < nt->FileHeader.NumberOfSections; i++, sec++)
        if (strncmp((char*)sec->Name,".rdata",6)==0){ rdata=base+sec->VirtualAddress; rsize=sec->Misc.VirtualSize; break; }
    if (!rdata) return;
    static const uint32_t SRC = 0x3C888889u;
    float inv = 1.0f / targetFPS;
    uint32_t DST; memcpy(&DST, &inv, 4);
    for (BYTE* p=rdata; p+4<=rdata+rsize; p+=4) {
        MEMORY_BASIC_INFORMATION mbi;
        if (!VirtualQuery(p,&mbi,sizeof(mbi))) break;
        if (mbi.State!=MEM_COMMIT||(mbi.Protect&(PAGE_NOACCESS|PAGE_GUARD))){ p=(BYTE*)mbi.BaseAddress+mbi.RegionSize-4; continue; }
        uint32_t v; memcpy(&v,p,4);
        if (v==SRC){ DWORD pr; VirtualProtect(p,4,PAGE_READWRITE,&pr); memcpy(p,&DST,4); VirtualProtect(p,4,pr,&pr); }
    }
}

// ---- DllMain ----
BOOL WINAPI DllMain(HINSTANCE, DWORD reason, LPVOID) {
    if (reason != DLL_PROCESS_ATTACH) return TRUE;
    DisableThreadLibraryCalls(nullptr);

    g_fpsTarget = ReadConfigInt("FPSLimit", 120);
    if (g_fpsTarget <= 0) g_fpsTarget = 120;
    PatchFPSCap((float)g_fpsTarget);

    HMODULE exe = GetModuleHandleA(nullptr);
    g_realCreate9 = (fn_Create9)PatchIAT(exe, "d3d9.dll", "Direct3DCreate9", (void*)Hook_Direct3DCreate9);

    char path[MAX_PATH];
    GetSystemDirectoryA(path, MAX_PATH);
    strcat_s(path, "\\XINPUT1_3.dll");
    g_xi = LoadLibraryA(path);
    if (g_xi) {
        g_GetState = (fn_GetState)GetProcAddress(g_xi, "XInputGetState");
        g_SetState = (fn_SetState)GetProcAddress(g_xi, "XInputSetState");
        g_GetCaps  = (fn_GetCaps) GetProcAddress(g_xi, "XInputGetCapabilities");
        g_Enable   = (fn_Enable)  GetProcAddress(g_xi, "XInputEnable");
    }
    return TRUE;
}
