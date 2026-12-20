// BoundaryForge.cpp -- fwk 工具一 GUI（原版游戏 → UE 4.27.2 工程）
// Win32 API，零外部依赖，cl /O2 即可编译。
// 界面：pak 路径 + 导出路径 + 开始按钮 + 进度条 + 日志区，暗色主题。
// 流水线：repak 解包 → PBDeployISM 关卡重建（shell UE4Editor-Cmd）。
#include <windows.h>
#include <shlobj.h>
#include <commctrl.h>
#include <shellapi.h>
#include <stdio.h>
#include <string>
#include <thread>
#include <atomic>

#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "advapi32.lib")
#pragma comment(linker, "\"/manifestdependency:type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")

// ---- control IDs ----
#define IDC_PAK_EDIT    101
#define IDC_PAK_BROWSE  102
#define IDC_OUT_EDIT    103
#define IDC_OUT_BROWSE  104
#define IDC_START       105
#define IDC_PROGRESS    106
#define IDC_LOG         107
#define IDC_STATUS      108

// ---- dark palette (Catppuccin Mocha) ----
static const COLORREF BG      = RGB(30, 30, 46);
static const COLORREF FG      = RGB(205, 214, 244);
static const COLORREF SURFACE = RGB(49, 50, 68);
static const COLORREF ACCENT  = RGB(137, 180, 250);
static const COLORREF GREEN   = RGB(166, 227, 161);
static const COLORREF RED     = RGB(243, 139, 168);

static HWND g_hwnd, g_pakEdit, g_outEdit, g_startBtn, g_prog, g_log, g_status;
static HBRUSH g_bgBrush, g_surfBrush, g_logBrush;
static HFONT g_font, g_boldFont;
static std::atomic<bool> g_running{false};

// ---- helpers ----
static void AppendLog(const wchar_t* fmt, ...) {
    wchar_t buf[512];
    va_list ap;
    va_start(ap, fmt);
    _vsnwprintf_s(buf, _TRUNCATE, fmt, ap);
    va_end(ap);
    int len = GetWindowTextLengthW(g_log);
    SendMessageW(g_log, EM_SETSEL, len, len);
    SendMessageW(g_log, EM_REPLACESEL, FALSE, (LPARAM)buf);
    SendMessageW(g_log, EM_REPLACESEL, FALSE, (LPARAM)L"\r\n");
}

static void SetProgress(int pct, const wchar_t* label) {
    SendMessageW(g_prog, PBM_SETRANGE, 0, MAKELPARAM(0, 100));
    SendMessageW(g_prog, PBM_SETPOS, pct, 0);
    SetWindowTextW(g_status, label);
}

static std::wstring BrowseFolder(HWND parent) {
    wchar_t path[MAX_PATH] = {};
    BROWSEINFOW bi = {};
    bi.hwndOwner = parent;
    bi.lpszTitle = L"选择目录";
    bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
    PIDLIST_ABSOLUTE pidl = SHBrowseForFolderW(&bi);
    if (pidl) {
        SHGetPathFromIDListW(pidl, path);
        CoTaskMemFree(pidl);
        return path;
    }
    return L"";
}

static bool RunProcess(const wchar_t* exe, const wchar_t* args, const wchar_t* cwd) {
    STARTUPINFOW si = {};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi = {};
    std::wstring cmdline = std::wstring(L"\"") + exe + L"\" " + args;
    if (!CreateProcessW(nullptr, cmdline.data(), nullptr, nullptr, FALSE,
                        CREATE_NO_WINDOW, nullptr, cwd, &si, &pi)) {
        return false;
    }
    WaitForSingleObject(pi.hProcess, 600000); // 10 min timeout per step
    DWORD code = 0;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return code == 0;
}

// ---- pipeline worker (runs on background thread) ----
static DWORD WINAPI PipelineThread(LPVOID) {
    wchar_t pakDir[MAX_PATH], outRoot[MAX_PATH];
    GetWindowTextW(g_pakEdit, pakDir, MAX_PATH);
    GetWindowTextW(g_outEdit, outRoot, MAX_PATH);

    SetProgress(0, L"开始…");
    AppendLog(L"[START] pak=%s out=%s", pakDir, outRoot);

    // -- step 1: repak unpack --
    SetProgress(10, L"pak 解包");
    wchar_t repak[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, repak, MAX_PATH);
    wchar_t* slash = wcsrchr(repak, L'\\');
    if (slash) *slash = 0;
    wcscat_s(repak, L"\\repak.exe");

    // auto-locate Paks: <GameRoot>/ProjectBoundary/Content/Paks/*.pak
    std::wstring paksDir = std::wstring(pakDir) + L"\\ProjectBoundary\\Content\\Paks";
    if (GetFileAttributesW(paksDir.c_str()) == INVALID_FILE_ATTRIBUTES) {
        // fallback: try direct path
        paksDir = std::wstring(pakDir) + L"\\Content\\Paks";
    }

    std::wstring unpackDir = std::wstring(outRoot) + L"\\unpacked";
    CreateDirectoryW(unpackDir.c_str(), nullptr);
    WIN32_FIND_DATAW fd;
    wchar_t search[MAX_PATH];
    swprintf_s(search, L"%s\\*.pak", paksDir.c_str());
    HANDLE h = FindFirstFileW(search, &fd);
    if (h == INVALID_HANDLE_VALUE) {
        AppendLog(L"[ERROR] no .pak files found in %s", pakDir);
        SetProgress(0, L"失败：找不到 .pak");
        g_running = false;
        EnableWindow(g_startBtn, TRUE);
        return 1;
    }
    do {
        std::wstring pakName = fd.cFileName;
        std::wstring dst = unpackDir + L"\\" + pakName.substr(0, pakName.rfind(L'.'));
        DWORD attr = GetFileAttributesW(dst.c_str());
        if (attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY)) {
            AppendLog(L"[SKIP] %s already unpacked", pakName.c_str());
            continue;
        }
        AppendLog(L"[UNPACK] %s", pakName.c_str());
        std::wstring args = L"extract \"" + pakDir + L"\\" + pakName + L"\" -o \"" + dst + L"\"";
        if (!RunProcess(repak, args.c_str(), pakDir))
            AppendLog(L"[WARN] repak extract %s returned nonzero", pakName.c_str());
    } while (FindNextFileW(h, &fd));
    FindClose(h);

    // -- step 2: level deploy (PBDeployISM commandlet) --
    SetProgress(50, L"关卡重建 (ISMC + BP ISM)");
    AppendLog(L"[LEVEL] PBDeployISM commandlet");
    wchar_t uecmd[MAX_PATH];
    wchar_t ueRoot[MAX_PATH];
    DWORD sz = GetEnvironmentVariableW(L"UE427_ROOT", ueRoot, MAX_PATH);
    if (!sz || !ueRoot[0]) {
        wcscpy_s(ueRoot, L"C:\\Program Files\\Epic Games\\UE_4.27");
    }
    swprintf_s(uecmd, L"%s\\Engine\\Binaries\\Win64\\UE4Editor-Cmd.exe", ueRoot);

    std::wstring deployArgs = L"'C:\\UEProjects\\PBLevels\\ProjectBoundary.uproject'"
        L" -run=PBDeployISM -unattended -nosplash -log"
        L" -Config=" + std::wstring(outRoot) + L"\\deploy_config.json"
        L" -BPTable=" + std::wstring(outRoot) + L"\\bp_mesh_table.json"
        L" -OutDir=" + std::wstring(outRoot) + L"\\deploy_results";

    AppendLog(L"[LEVEL] launching UE4Editor-Cmd…");
    if (!RunProcess(uecmd, deployArgs.c_str(), outRoot)) {
        AppendLog(L"[WARN] UE4Editor-Cmd exited nonzero (check log)");
    }

    // -- done --
    SetProgress(100, L"完成");
    AppendLog(L"[DONE] pipeline complete -> %s", outRoot);
    EnableWindow(g_startBtn, TRUE);
    g_running = false;
    return 0;
}

// ---- window proc ----
static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_CREATE: {
        g_hwnd = hwnd;
        g_bgBrush = CreateSolidBrush(BG);
        g_surfBrush = CreateSolidBrush(SURFACE);
        g_logBrush = CreateSolidBrush(RGB(17, 17, 27));
        g_font = CreateFontW(-14, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET,
                             0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
        g_boldFont = CreateFontW(-14, 0, 0, 0, FW_BOLD, 0, 0, 0, DEFAULT_CHARSET,
                                 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
        SendMessageW(hwnd, WM_SETFONT, (WPARAM)g_font, TRUE);

        // title
        CreateWindowW(L"STATIC", L"Boundary Forge",
            WS_CHILD | WS_VISIBLE | SS_CENTER, 0, 16, 640, 32,
            hwnd, nullptr, nullptr, nullptr);

        // pak row
        CreateWindowW(L"STATIC", L"游戏本体目录:",
            WS_CHILD | WS_VISIBLE, 24, 72, 120, 20, hwnd, nullptr, nullptr, nullptr);
        g_pakEdit = CreateWindowW(L"EDIT", L"",
            WS_CHILD | WS_VISIBLE | WS_BORDER | ES_AUTOHSCROLL,
            152, 70, 380, 24, hwnd, (HMENU)IDC_PAK_EDIT, nullptr, nullptr);
        CreateWindowW(L"BUTTON", L"浏览",
            WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
            544, 68, 72, 28, hwnd, (HMENU)IDC_PAK_BROWSE, nullptr, nullptr);

        // out row
        CreateWindowW(L"STATIC", L"导出工程目录:",
            WS_CHILD | WS_VISIBLE, 24, 108, 120, 20, hwnd, nullptr, nullptr, nullptr);
        g_outEdit = CreateWindowW(L"EDIT", L"",
            WS_CHILD | WS_VISIBLE | WS_BORDER | ES_AUTOHSCROLL,
            152, 106, 380, 24, hwnd, (HMENU)IDC_OUT_EDIT, nullptr, nullptr);
        CreateWindowW(L"BUTTON", L"浏览",
            WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
            544, 104, 72, 28, hwnd, (HMENU)IDC_OUT_BROWSE, nullptr, nullptr);

        // start button
        g_startBtn = CreateWindowW(L"BUTTON", L"开始",
            WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
            240, 152, 160, 36, hwnd, (HMENU)IDC_START, nullptr, nullptr);

        // progress bar
        InitCommonControls();
        g_prog = CreateWindowW(PROGRESS_CLASSW, nullptr,
            WS_CHILD | WS_VISIBLE | PBS_SMOOTH,
            24, 204, 592, 20, hwnd, (HMENU)IDC_PROGRESS, nullptr, nullptr);

        // status
        g_status = CreateWindowW(L"STATIC", L"待机",
            WS_CHILD | WS_VISIBLE | SS_CENTER, 0, 232, 640, 20,
            hwnd, (HMENU)IDC_STATUS, nullptr, nullptr);

        // log
        g_log = CreateWindowW(L"EDIT", L"",
            WS_CHILD | WS_VISIBLE | WS_BORDER | WS_VSCROLL |
            ES_MULTILINE | ES_AUTOVSCROLL | ES_READONLY,
            24, 264, 592, 200, hwnd, (HMENU)IDC_LOG, nullptr, nullptr);

        // set fonts on all children
        EnumChildWindows(hwnd, [](HWND child, LPARAM font) -> BOOL {
            SendMessageW(child, WM_SETFONT, (WPARAM)font, TRUE);
            return TRUE;
        }, (LPARAM)g_font);
        SendMessageW(g_startBtn, WM_SETFONT, (WPARAM)g_boldFont, TRUE);
        return 0;
    }

    case WM_COMMAND: {
        switch (LOWORD(wp)) {
        case IDC_PAK_BROWSE: {
            std::wstring dir = BrowseFolder(hwnd);
            if (!dir.empty()) SetWindowTextW(g_pakEdit, dir.c_str());
            break;
        }
        case IDC_OUT_BROWSE: {
            std::wstring dir = BrowseFolder(hwnd);
            if (!dir.empty()) SetWindowTextW(g_outEdit, dir.c_str());
            break;
        }
        case IDC_START: {
            if (g_running) break;
            wchar_t pak[MAX_PATH], out[MAX_PATH];
            GetWindowTextW(g_pakEdit, pak, MAX_PATH);
            GetWindowTextW(g_outEdit, out, MAX_PATH);
            DWORD attr = GetFileAttributesW(pak);
            if (attr == INVALID_FILE_ATTRIBUTES || !(attr & FILE_ATTRIBUTE_DIRECTORY)) {
                MessageBoxW(hwnd, L"pak 目录不存在", L"路径错误", MB_OK | MB_ICONWARNING);
                break;
            }
            CreateDirectoryW(out, nullptr);
            g_running = true;
            EnableWindow(g_startBtn, FALSE);
            HANDLE t = CreateThread(nullptr, 0, PipelineThread, nullptr, 0, nullptr);
            CloseHandle(t);
            break;
        }
        }
        break;
    }

    case WM_CTLCOLORSTATIC: {
        HDC dc = (HDC)wp;
        HWND ctrl = (HWND)lp;
        if (ctrl == g_log) {
            SetBkColor(dc, RGB(17, 17, 27));
            SetTextColor(dc, RGB(166, 173, 200));
            return (LRESULT)g_logBrush;
        }
        SetBkColor(dc, BG);
        SetTextColor(dc, FG);
        return (LRESULT)g_bgBrush;
    }

    case WM_CTLCOLORBTN:
        return (LRESULT)g_bgBrush;

    case WM_DESTROY:
        DeleteObject(g_bgBrush);
        DeleteObject(g_surfBrush);
        DeleteObject(g_logBrush);
        DeleteObject(g_font);
        DeleteObject(g_boldFont);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

// ---- entry ----
int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE, LPWSTR, int nCmdShow) {
    INITCOMMONCONTROLSEX icc = { sizeof(icc), ICC_PROGRESS_CLASS | ICC_STANDARD_CLASSES };
    InitCommonControlsEx(&icc);

    WNDCLASSW wc = {};
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInst;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hbrBackground = CreateSolidBrush(BG);
    wc.lpszClassName = L"BoundaryForge";
    wc.hIcon = LoadIcon(nullptr, IDI_APPLICATION);
    RegisterClassW(&wc);

    HWND hwnd = CreateWindowExW(0, L"BoundaryForge", L"Boundary Forge",
        WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
        CW_USEDEFAULT, CW_USEDEFAULT, 640, 500,
        nullptr, nullptr, hInst, nullptr);
    ShowWindow(hwnd, nCmdShow);
    UpdateWindow(hwnd);

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return 0;
}
