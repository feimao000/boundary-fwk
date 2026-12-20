// BoundaryForge.cpp -- fwk 工具一 GUI（原版游戏 → UE 4.27.2 工程）
// Win32 API, zero dependencies. Dark theme (Catppuccin Mocha).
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

#define IDC_PAK_EDIT    101
#define IDC_PAK_BROWSE  102
#define IDC_OUT_EDIT    103
#define IDC_OUT_BROWSE  104
#define IDC_START       105
#define IDC_PROGRESS    106
#define IDC_LOG         107
#define IDC_STATUS      108

static const COLORREF BG    = RGB(30, 30, 46);
static const COLORREF FG    = RGB(205, 214, 244);
static const COLORREF LOGBG = RGB(17, 17, 27);
static const COLORREF ACCENT = RGB(137, 180, 250);

static HWND g_hwnd, g_pakEdit, g_outEdit, g_startBtn, g_prog, g_log, g_status;
static HBRUSH g_bgBrush, g_logBrush;
static HFONT g_font, g_boldFont;
static std::atomic<bool> g_running{false};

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

static bool RunProcess(const std::wstring& exe, const std::wstring& args, const std::wstring& cwd) {
    STARTUPINFOW si = {};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi = {};
    std::wstring cmd = L"\"" + exe + L"\" " + args;
    if (!CreateProcessW(nullptr, &cmd[0], nullptr, nullptr, FALSE,
                        CREATE_NO_WINDOW, nullptr, cwd.c_str(), &si, &pi))
        return false;
    WaitForSingleObject(pi.hProcess, 600000);
    DWORD code = 0;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return code == 0;
}

struct PipelineCtx {
    std::wstring pakDir, outRoot;
};

static DWORD WINAPI PipelineThread(LPVOID param) {
    auto* ctx = (PipelineCtx*)param;
    const std::wstring& pakDir = ctx->pakDir;
    const std::wstring& outRoot = ctx->outRoot;

    SetProgress(0, L"开始…");
    AppendLog(L"[START] pak=%s out=%s", pakDir.c_str(), outRoot.c_str());

    // repak path: next to exe
    wchar_t exe_path[MAX_PATH];
    GetModuleFileNameW(nullptr, exe_path, MAX_PATH);
    std::wstring base(exe_path);
	base = base.substr(0, base.find_last_of(L'\\'));
    std::wstring repak = base + L"\\repak.exe";

    // locate Paks: <GameRoot>/ProjectBoundary/Content/Paks/
    std::wstring paksDir = pakDir + L"\\ProjectBoundary\\Content\\Paks";
    if (GetFileAttributesW(paksDir.c_str()) == INVALID_FILE_ATTRIBUTES)
        paksDir = pakDir + L"\\Content\\Paks";

    std::wstring unpackDir = outRoot + L"\\unpacked";
    CreateDirectoryW(unpackDir.c_str(), nullptr);

    WIN32_FIND_DATAW fd;
    std::wstring search = paksDir + L"\\*.pak";
    HANDLE h = FindFirstFileW(search.c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) {
        AppendLog(L"[ERROR] no .pak in %s", paksDir.c_str());
        SetProgress(0, L"失败");
        EnableWindow(g_startBtn, TRUE);
        g_running = false;
        return 1;
    }
    do {
        std::wstring pakName = fd.cFileName;
        std::wstring dst = unpackDir + L"\\" + pakName.substr(0, pakName.rfind(L'.'));
        DWORD attr = GetFileAttributesW(dst.c_str());
        if (attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY)) {
            AppendLog(L"[SKIP] %s", pakName.c_str());
            continue;
        }
        AppendLog(L"[UNPACK] %s", pakName.c_str());
        std::wstring args = L"extract \"" + pakDir + L"\\" + pakName + L"\" -o \"" + dst + L"\"";
        if (!RunProcess(repak, args, pakDir))
            AppendLog(L"[WARN] repak %s nonzero", pakName.c_str());
    } while (FindNextFileW(h, &fd));
    FindClose(h);

    // level deploy via PBDeployISM
    SetProgress(50, L"关卡重建");
    AppendLog(L"[LEVEL] PBDeployISM");
    wchar_t ueRoot[MAX_PATH];
    DWORD sz = GetEnvironmentVariableW(L"UE427_ROOT", ueRoot, MAX_PATH);
    std::wstring ueDir = (sz && ueRoot[0]) ? ueRoot : L"C:\\Program Files\\Epic Games\\UE_4.27";
    std::wstring uecmd = ueDir + L"\\Engine\\Binaries\\Win64\\UE4Editor-Cmd.exe";
    std::wstring dargs = L"'C:\\UEProjects\\PBLevels\\ProjectBoundary.uproject'"
        L" -run=PBDeployISM -unattended -nosplash -log"
        L" -Config=" + outRoot + L"\\deploy_config.json"
        L" -BPTable=" + base + L"\\bp_mesh_table.json"
        L" -OutDir=" + outRoot + L"\\deploy_results";
    AppendLog(L"[LEVEL] UE4Editor-Cmd…");
    RunProcess(uecmd, dargs, outRoot);

    SetProgress(100, L"完成");
    AppendLog(L"[DONE] -> %s", outRoot.c_str());
    EnableWindow(g_startBtn, TRUE);
    g_running = false;
    return 0;
}

static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_CREATE: {
        g_hwnd = hwnd;
        g_bgBrush = CreateSolidBrush(BG);
        g_logBrush = CreateSolidBrush(LOGBG);
        g_font = CreateFontW(-14, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET,
                             0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
        g_boldFont = CreateFontW(-14, 0, 0, 0, FW_BOLD, 0, 0, 0, DEFAULT_CHARSET,
                                 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");

        auto mk = [&](const wchar_t* text, int x, int y, int w, int h) {
            HWND c = CreateWindowW(L"STATIC", text, WS_CHILD | WS_VISIBLE,
                x, y, w, h, hwnd, nullptr, nullptr, nullptr);
            SendMessageW(c, WM_SETFONT, (WPARAM)g_font, TRUE);
            return c;
        };

        mk(L"Boundary Forge", 0, 16, 640, 32);
        mk(L"游戏本体目录:", 24, 72, 120, 20);
        g_pakEdit = CreateWindowW(L"EDIT", L"",
            WS_CHILD | WS_VISIBLE | WS_BORDER | ES_AUTOHSCROLL,
            152, 70, 380, 24, hwnd, (HMENU)IDC_PAK_EDIT, nullptr, nullptr);
        CreateWindowW(L"BUTTON", L"浏览", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
            544, 68, 72, 28, hwnd, (HMENU)IDC_PAK_BROWSE, nullptr, nullptr);
        mk(L"导出工程目录:", 24, 108, 120, 20);
        g_outEdit = CreateWindowW(L"EDIT", L"",
            WS_CHILD | WS_VISIBLE | WS_BORDER | ES_AUTOHSCROLL,
            152, 106, 380, 24, hwnd, (HMENU)IDC_OUT_EDIT, nullptr, nullptr);
        CreateWindowW(L"BUTTON", L"浏览", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
            544, 104, 72, 28, hwnd, (HMENU)IDC_OUT_BROWSE, nullptr, nullptr);

        INITCOMMONCONTROLSEX icc = { sizeof(icc), ICC_PROGRESS_CLASS };
        InitCommonControlsEx(&icc);
        g_startBtn = CreateWindowW(L"BUTTON", L"开始",
            WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
            240, 152, 160, 36, hwnd, (HMENU)IDC_START, nullptr, nullptr);
        g_prog = CreateWindowW(PROGRESS_CLASSW, nullptr,
            WS_CHILD | WS_VISIBLE | PBS_SMOOTH,
            24, 204, 592, 20, hwnd, (HMENU)IDC_PROGRESS, nullptr, nullptr);
        g_status = mk(L"待机", 0, 232, 640, 20);
        g_log = CreateWindowW(L"EDIT", L"",
            WS_CHILD | WS_VISIBLE | WS_BORDER | WS_VSCROLL |
            ES_MULTILINE | ES_AUTOVSCROLL | ES_READONLY,
            24, 264, 592, 200, hwnd, (HMENU)IDC_LOG, nullptr, nullptr);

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
                MessageBoxW(hwnd, L"游戏目录不存在", L"路径错误", MB_OK | MB_ICONWARNING);
                break;
            }
            CreateDirectoryW(out, nullptr);
            g_running = true;
            EnableWindow(g_startBtn, FALSE);
            static PipelineCtx ctx;
            ctx.pakDir = pak;
            ctx.outRoot = out;
            HANDLE t = CreateThread(nullptr, 0, PipelineThread, &ctx, 0, nullptr);
            CloseHandle(t);
            break;
        }
        }
        break;
    }

    case WM_CTLCOLORSTATIC: {
        HDC dc = (HDC)wp;
        SetBkColor(dc, BG);
        SetTextColor(dc, FG);
        return (LRESULT)g_bgBrush;
    }

    case WM_DESTROY:
        DeleteObject(g_bgBrush);
        DeleteObject(g_logBrush);
        DeleteObject(g_font);
        DeleteObject(g_boldFont);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE, LPWSTR, int nCmdShow) {
    INITCOMMONCONTROLSEX icc = { sizeof(icc), ICC_PROGRESS_CLASS };
    InitCommonControlsEx(&icc);
    WNDCLASSW wc = {};
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInst;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hbrBackground = CreateSolidBrush(BG);
    wc.lpszClassName = L"BoundaryForge";
    RegisterClassW(&wc);
    HWND hwnd = CreateWindowExW(0, L"BoundaryForge", L"Boundary Forge",
        WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
        CW_USEDEFAULT, CW_USEDEFAULT, 640, 500, nullptr, nullptr, hInst, nullptr);
    ShowWindow(hwnd, nCmdShow);
    UpdateWindow(hwnd);
    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return 0;
}
