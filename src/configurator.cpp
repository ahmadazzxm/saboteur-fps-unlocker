#define WIN32_LEAN_AND_MEAN
#define UNICODE
#define _UNICODE
#include <windows.h>
#include <commctrl.h>
#include <shellapi.h>
#include <cstdio>
#include <cstring>
#pragma comment(lib, "comctl32.lib")

// Control IDs
#define IDC_FPS_LABEL       101
#define IDC_FPS_COMBO       102
#define IDC_BORDERLESS_CHK  103
#define IDC_FOV_CHK         104
#define IDC_SAVE_BTN        105
#define IDC_LAUNCH_BTN      106
#define IDC_STATUS          107

static const int FPS_OPTIONS[] = {60, 120, 144, 180, 200, 240};
static const int FPS_COUNT = 6;

// Paths (resolved at startup)
static wchar_t g_gameDir[MAX_PATH];
static wchar_t g_iniPath[MAX_PATH];       // saboteur_config.ini
static wchar_t g_fusionIni[MAX_PATH];     // scripts\TheSaboteur.FusionFix.ini
static wchar_t g_exePath[MAX_PATH];       // Saboteur.exe

static HWND g_hwnd;

// ---- INI helpers (ANSI, since GetPrivateProfileInt is ANSI on the paths we use) ----
static int ReadInt(const wchar_t* path, const wchar_t* sec, const wchar_t* key, int def) {
    return (int)GetPrivateProfileIntW(sec, key, def, path);
}
static void WriteInt(const wchar_t* path, const wchar_t* sec, const wchar_t* key, int val) {
    wchar_t buf[32]; _snwprintf_s(buf, 32, _TRUNCATE, L"%d", val);
    WritePrivateProfileStringW(sec, key, buf, path);
}

// ---- Read current settings ----
static int  ReadFPSLimit()    { return ReadInt(g_iniPath,    L"Settings", L"FPSLimit",         120); }
static int  ReadBorderless()  { return ReadInt(g_fusionIni,  L"MAIN",     L"BorderlessWindowed", 1); }
static int  ReadFOVFix()      { return ReadInt(g_fusionIni,  L"MAIN",     L"FixFOV",             1); }

// ---- Write settings ----
static void SaveSettings(int fps, bool borderless, bool fov) {
    WriteInt(g_iniPath,   L"Settings", L"FPSLimit",           fps);
    WriteInt(g_fusionIni, L"MAIN",     L"BorderlessWindowed", borderless ? 1 : 0);
    WriteInt(g_fusionIni, L"MAIN",     L"FixFOV",             fov ? 1 : 0);
}

static void SetStatus(const wchar_t* msg) {
    SetWindowTextW(GetDlgItem(g_hwnd, IDC_STATUS), msg);
}

static void OnSave(bool launch) {
    HWND combo = GetDlgItem(g_hwnd, IDC_FPS_COMBO);
    int sel = (int)SendMessageW(combo, CB_GETCURSEL, 0, 0);
    if (sel < 0 || sel >= FPS_COUNT) sel = 1;
    int fps = FPS_OPTIONS[sel];

    bool borderless = (SendMessageW(GetDlgItem(g_hwnd, IDC_BORDERLESS_CHK), BM_GETCHECK, 0, 0) == BST_CHECKED);
    bool fov        = (SendMessageW(GetDlgItem(g_hwnd, IDC_FOV_CHK),        BM_GETCHECK, 0, 0) == BST_CHECKED);

    SaveSettings(fps, borderless, fov);
    SetStatus(L"Settings saved.");

    if (launch) {
        SHELLEXECUTEINFOW sei = {};
        sei.cbSize = sizeof(sei);
        sei.fMask  = SEE_MASK_NOCLOSEPROCESS;
        sei.lpVerb = L"open";
        sei.lpFile = g_exePath;
        sei.lpDirectory = g_gameDir;
        sei.nShow  = SW_SHOWNORMAL;
        if (ShellExecuteExW(&sei))
            PostQuitMessage(0);
        else
            SetStatus(L"Saved. Could not launch Saboteur.exe.");
    }
}

static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case IDC_SAVE_BTN:   OnSave(false); break;
        case IDC_LAUNCH_BTN: OnSave(true);  break;
        }
        break;
    case WM_DESTROY:
        PostQuitMessage(0);
        break;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

int WINAPI WinMain(HINSTANCE hInst, HINSTANCE, LPSTR, int) {
    // Build paths
    GetModuleFileNameW(nullptr, g_exePath, MAX_PATH); // this EXE
    wchar_t* sl = wcsrchr(g_exePath, L'\\');
    if (sl) { sl[1] = L'\0'; wcscpy_s(g_gameDir, g_exePath); sl[0] = L'\0'; }
    else    { wcscpy_s(g_gameDir, L".\\"); }

    // game dir is now g_gameDir (with trailing backslash)
    swprintf_s(g_iniPath,    MAX_PATH, L"%ssaboteur_config.ini",                    g_gameDir);
    swprintf_s(g_fusionIni,  MAX_PATH, L"%sscripts\\TheSaboteur.FusionFix.ini",     g_gameDir);
    swprintf_s(g_exePath,    MAX_PATH, L"%sSaboteur.exe",                            g_gameDir);

    // Load current values
    int curFPS        = ReadFPSLimit();
    bool curBorderless = ReadBorderless() != 0;
    bool curFOV       = ReadFOVFix() != 0;

    // Init common controls
    INITCOMMONCONTROLSEX icc = { sizeof(icc), ICC_STANDARD_CLASSES };
    InitCommonControlsEx(&icc);

    // Register window class
    WNDCLASSEXW wc = {};
    wc.cbSize        = sizeof(wc);
    wc.lpfnWndProc   = WndProc;
    wc.hInstance     = hInst;
    wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    wc.hCursor       = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = L"SabCfg";
    wc.hIcon         = LoadIconW(nullptr, IDI_APPLICATION);
    RegisterClassExW(&wc);

    const int W = 340, H = 220;
    RECT rc = {0, 0, W, H};
    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    AdjustWindowRect(&rc, style, FALSE);

    g_hwnd = CreateWindowExW(0, L"SabCfg", L"The Saboteur — Configuration",
        style, CW_USEDEFAULT, CW_USEDEFAULT,
        rc.right - rc.left, rc.bottom - rc.top,
        nullptr, nullptr, hInst, nullptr);

    // FPS label + combo
    CreateWindowExW(0, L"STATIC", L"FPS Limit:", WS_CHILD | WS_VISIBLE,
        20, 20, 90, 20, g_hwnd, (HMENU)IDC_FPS_LABEL, hInst, nullptr);

    HWND combo = CreateWindowExW(0, L"COMBOBOX", nullptr,
        WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | WS_TABSTOP,
        115, 17, 100, 200, g_hwnd, (HMENU)IDC_FPS_COMBO, hInst, nullptr);

    int selIdx = 1; // default 120
    for (int i = 0; i < FPS_COUNT; i++) {
        wchar_t buf[16]; _snwprintf_s(buf, 16, _TRUNCATE, L"%d", FPS_OPTIONS[i]);
        SendMessageW(combo, CB_ADDSTRING, 0, (LPARAM)buf);
        if (FPS_OPTIONS[i] == curFPS) selIdx = i;
    }
    SendMessageW(combo, CB_SETCURSEL, selIdx, 0);

    // Checkboxes
    HWND chkBorderless = CreateWindowExW(0, L"BUTTON", L"Borderless Window (FusionFix)",
        WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX | WS_TABSTOP,
        20, 60, 290, 22, g_hwnd, (HMENU)IDC_BORDERLESS_CHK, hInst, nullptr);
    SendMessageW(chkBorderless, BM_SETCHECK, curBorderless ? BST_CHECKED : BST_UNCHECKED, 0);

    HWND chkFOV = CreateWindowExW(0, L"BUTTON", L"FOV Fix (FusionFix)",
        WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX | WS_TABSTOP,
        20, 90, 290, 22, g_hwnd, (HMENU)IDC_FOV_CHK, hInst, nullptr);
    SendMessageW(chkFOV, BM_SETCHECK, curFOV ? BST_CHECKED : BST_UNCHECKED, 0);

    // Separator line (static with SS_ETCHEDHORZ)
    CreateWindowExW(0, L"STATIC", nullptr,
        WS_CHILD | WS_VISIBLE | SS_ETCHEDHORZ,
        20, 130, 290, 2, g_hwnd, nullptr, hInst, nullptr);

    // Buttons
    CreateWindowExW(0, L"BUTTON", L"Save",
        WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON | WS_TABSTOP,
        20, 145, 90, 28, g_hwnd, (HMENU)IDC_SAVE_BTN, hInst, nullptr);

    CreateWindowExW(0, L"BUTTON", L"Save && Launch",
        WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON | WS_TABSTOP,
        120, 145, 130, 28, g_hwnd, (HMENU)IDC_LAUNCH_BTN, hInst, nullptr);

    // Status bar
    CreateWindowExW(0, L"STATIC", L"",
        WS_CHILD | WS_VISIBLE | SS_LEFT,
        20, 183, 290, 18, g_hwnd, (HMENU)IDC_STATUS, hInst, nullptr);

    ShowWindow(g_hwnd, SW_SHOWNORMAL);
    UpdateWindow(g_hwnd);

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return 0;
}
