// WinLocker ULTRA v2 — максимум user-mode + автозапуск + SHA-256 пароль
// Сборка: cl /std:c++17 /EHsc locker_ultra.cpp /Fe:locker_ultra.exe user32.lib gdi32.lib advapi32.lib crypt32.lib
// Запуск: от админа. Пароль: "nyx". Откат: locker_ultra.exe /restore

#include <windows.h>
#include <tlhelp32.h>
#include <wincrypt.h>
#include <string>
#include <cstdio>

#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "crypt32.lib")

static const wchar_t* PASS_HASH = L"a2db5f9450ca648058ac2ba537eba084a2f122139d3abcf6b19f998f2ee31e10";
static const int W = 1920, H = 1080;
static std::wstring g_in;
static bool g_ok = false, g_err = false;
static DWORD g_errT = 0;
static wchar_t g_self[MAX_PATH];

std::wstring Sha256Hex(const std::wstring& input) {
    HCRYPTPROV hProv = 0;
    HCRYPTHASH hHash = 0;
    if (!CryptAcquireContext(&hProv, nullptr, nullptr, PROV_RSA_AES, CRYPT_VERIFYCONTEXT)) return L"";
    if (!CryptCreateHash(hProv, CALG_SHA_256, 0, 0, &hHash)) { CryptReleaseContext(hProv, 0); return L""; }
    std::string utf8;
    for (wchar_t c : input) {
        if (c < 128) utf8 += (char)c;
        else if (c < 2048) { utf8 += (char)(0xC0 | (c >> 6)); utf8 += (char)(0x80 | (c & 0x3F)); }
        else { utf8 += (char)(0xE0 | (c >> 12)); utf8 += (char)(0x80 | ((c >> 6) & 0x3F)); utf8 += (char)(0x80 | (c & 0x3F)); }
    }
    CryptHashData(hHash, (BYTE*)utf8.data(), (DWORD)utf8.size(), 0);
    BYTE hash[32]; DWORD len = 32;
    CryptGetHashParam(hHash, HP_HASHVAL, hash, &len, 0);
    CryptDestroyHash(hHash); CryptReleaseContext(hProv, 0);
    std::wstring out;
    for (int i = 0; i < 32; i++) {
        wchar_t buf[3];
        swprintf(buf, 3, L"%02x", hash[i]);
        out += buf;
    }
    return out;
}

void SetReg(const wchar_t* path, const wchar_t* name, DWORD val) {
    HKEY k;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, path, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &k, nullptr) == ERROR_SUCCESS) {
        RegSetValueExW(k, name, 0, REG_DWORD, (BYTE*)&val, sizeof(val));
        RegCloseKey(k);
    }
}

void SetRegStr(const wchar_t* path, const wchar_t* name, const wchar_t* val) {
    HKEY k;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, path, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &k, nullptr) == ERROR_SUCCESS) {
        RegSetValueExW(k, name, 0, REG_SZ, (BYTE*)val, (DWORD)((wcslen(val) + 1) * sizeof(wchar_t)));
        RegCloseKey(k);
    }
}

void ApplyLock() {
    const wchar_t* sys = L"Software\\Microsoft\\Windows\\CurrentVersion\\Policies\\System";
    const wchar_t* exp = L"Software\\Microsoft\\Windows\\CurrentVersion\\Policies\\Explorer";
    SetReg(sys, L"DisableTaskMgr", 1);
    SetReg(sys, L"DisableLockWorkstation", 1);
    SetReg(sys, L"DisableChangePassword", 1);
    SetReg(sys, L"HideFastUserSwitching", 1);
    SetReg(sys, L"DisableCAD", 1);
    SetReg(exp, L"NoWinKeys", 1);
    SetReg(exp, L"NoRun", 1);
    SetReg(exp, L"NoClose", 1);
    SetReg(exp, L"NoLogoff", 1);
    SetReg(exp, L"NoShutdown", 1);
    SetRegStr(L"Software\\Microsoft\\Windows NT\\CurrentVersion\\Winlogon", L"Shell", g_self);
    SetRegStr(L"Software\\Microsoft\\Windows\\CurrentVersion\\Run", L"WinLocker", g_self);
}

void RestoreAll() {
    const wchar_t* sys = L"Software\\Microsoft\\Windows\\CurrentVersion\\Policies\\System";
    const wchar_t* exp = L"Software\\Microsoft\\Windows\\CurrentVersion\\Policies\\Explorer";
    SetReg(sys, L"DisableTaskMgr", 0);
    SetReg(sys, L"DisableLockWorkstation", 0);
    SetReg(sys, L"DisableChangePassword", 0);
    SetReg(sys, L"HideFastUserSwitching", 0);
    SetReg(sys, L"DisableCAD", 0);
    SetReg(exp, L"NoWinKeys", 0);
    SetReg(exp, L"NoRun", 0);
    SetReg(exp, L"NoClose", 0);
    SetReg(exp, L"NoLogoff", 0);
    SetReg(exp, L"NoShutdown", 0);
    SetRegStr(L"Software\\Microsoft\\Windows NT\\CurrentVersion\\Winlogon", L"Shell", L"explorer.exe");
    HKEY k;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Run", 0, KEY_SET_VALUE, &k) == ERROR_SUCCESS) {
        RegDeleteValueW(k, L"WinLocker");
        RegCloseKey(k);
    }
}

void KillByName(const wchar_t* name) {
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return;
    PROCESSENTRY32W pe{sizeof(pe)};
    if (Process32FirstW(snap, &pe)) {
        do {
            if (_wcsicmp(pe.szExeFile, name) == 0) {
                HANDLE p = OpenProcess(PROCESS_TERMINATE, FALSE, pe.th32ProcessID);
                if (p) { TerminateProcess(p, 1); CloseHandle(p); }
            }
        } while (Process32NextW(snap, &pe));
    }
    CloseHandle(snap);
}

DWORD WINAPI Watchdog(LPVOID) {
    while (true) {
        Sleep(1500);
        if (FindWindowW(L"WUClass", nullptr) == nullptr) {
            STARTUPINFOW si{sizeof(si)};
            PROCESS_INFORMATION pi{};
            CreateProcessW(g_self, nullptr, nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi);
            CloseHandle(pi.hProcess); CloseHandle(pi.hThread);
        }
        KillByName(L"Taskmgr.exe");
        KillByName(L"cmd.exe");
        KillByName(L"powershell.exe");
        KillByName(L"regedit.exe");
    }
    return 0;
}

LRESULT CALLBACK Proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_KEYDOWN) {
        if (g_ok) return 0;
        if (w == VK_RETURN) {
            std::wstring hash = Sha256Hex(g_in);
            if (_wcsicmp(hash.c_str(), PASS_HASH) == 0) { g_ok = true; PostQuitMessage(0); }
            else { g_err = true; g_errT = GetTickCount(); g_in.clear(); }
            InvalidateRect(h, nullptr, TRUE);
        } else if (w == VK_BACK) {
            if (!g_in.empty()) g_in.pop_back();
            InvalidateRect(h, nullptr, TRUE);
        } else if (w >= 'A' && w <= 'Z') {
            bool sh = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
            if (g_in.size() < 64) g_in.push_back(sh ? (wchar_t)w : (wchar_t)(w + 32));
            InvalidateRect(h, nullptr, TRUE);
        } else if (w >= '0' && w <= '9') {
            if (g_in.size() < 64) g_in.push_back((wchar_t)w);
            InvalidateRect(h, nullptr, TRUE);
        } else if (w == VK_SPACE) {
            if (g_in.size() < 64) g_in.push_back(L' ');
            InvalidateRect(h, nullptr, TRUE);
        }
        return 0;
    }
    if (m == WM_PAINT) {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps);
        RECT r{0, 0, W, H};
        HBRUSH bg = CreateSolidBrush(RGB(4, 4, 8));
        FillRect(dc, &r, bg);
        DeleteObject(bg);
        SetBkMode(dc, TRANSPARENT);

        HFONT f1 = CreateFontW(84, 0, 0, 0, FW_BOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
        SelectObject(dc, f1);
        SetTextColor(dc, RGB(255, 255, 255));
        RECT tr{0, H / 2 - 200, W, H / 2 - 100};
        DrawTextW(dc, L"СИСТЕМА ЗАБЛОКИРОВАНА", -1, &tr, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

        HFONT f2 = CreateFontW(22, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
        SelectObject(dc, f2);
        SetTextColor(dc, RGB(120, 120, 130));
        RECT hr{0, H / 2 - 80, W, H / 2 - 45};
        DrawTextW(dc, L"введи пароль и нажми Enter", -1, &hr, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

        RECT fr{W / 2 - 220, H / 2, W / 2 + 220, H / 2 + 56};
        HBRUSH fb = CreateSolidBrush(RGB(14, 14, 22));
        FillRect(dc, &fr, fb);
        DeleteObject(fb);

        HPEN pen = CreatePen(PS_SOLID, 2, g_err ? RGB(255, 50, 50) : RGB(60, 60, 80));
        SelectObject(dc, pen);
        SelectObject(dc, GetStockObject(NULL_BRUSH));
        Rectangle(dc, fr.left, fr.top, fr.right, fr.bottom);
        DeleteObject(pen);

        SetTextColor(dc, RGB(255, 255, 255));
        RECT ir = fr; ir.left += 14;
        std::wstring d = g_in + L"|";
        DrawTextW(dc, d.c_str(), -1, &ir, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

        if (g_err && GetTickCount() - g_errT < 2000) {
            SetTextColor(dc, RGB(255, 50, 50));
            RECT er{0, H / 2 + 70, W, H / 2 + 100};
            DrawTextW(dc, L"неверный пароль", -1, &er, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        }

        DeleteObject(f1); DeleteObject(f2);
        EndPaint(h, &ps);
        return 0;
    }
    if (m == WM_DESTROY) { PostQuitMessage(0); return 0; }
    return DefWindowProcW(h, m, w, l);
}

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR cmd, int) {
    GetModuleFileNameW(nullptr, g_self, MAX_PATH);

    if (cmd && wcsstr(cmd, L"/restore")) {
        RestoreAll();
        MessageBoxW(nullptr, L"Всё восстановлено. Shell = explorer.exe.", L"WinLocker", MB_OK);
        return 0;
    }

    ApplyLock();
    CreateThread(nullptr, 0, Watchdog, nullptr, 0, nullptr);

    WNDCLASSEXW wc{sizeof(wc)};
    wc.lpfnWndProc = Proc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.lpszClassName = L"WUClass";
    RegisterClassExW(&wc);

    HWND h = CreateWindowExW(WS_EX_TOPMOST | WS_EX_LAYERED, L"WUClass", L"WL",
        WS_POPUP | WS_VISIBLE, 0, 0, W, H, nullptr, nullptr, inst, nullptr);
    if (!h) return 1;
    SetLayeredWindowAttributes(h, 0, 255, LWA_ALPHA);

    HHOOK hook = SetWindowsHookExW(WH_KEYBOARD_LL, [](int n, WPARAM w, LPARAM l) -> LRESULT {
        if (n == HC_ACTION && !g_ok) {
            KBDLLHOOKSTRUCT* k = (KBDLLHOOKSTRUCT*)l;
            bool alt = (GetAsyncKeyState(VK_MENU) & 0x8000) != 0;
            bool ctrl = (GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0;
            if (k->vkCode == VK_TAB && alt) return 1;
            if (k->vkCode == VK_F4 && alt) return 1;
            if (k->vkCode == VK_ESCAPE) return 1;
            if (k->vkCode == VK_LWIN || k->vkCode == VK_RWIN) return 1;
            if (k->vkCode == VK_DELETE && ctrl && alt) return 1;
        }
        return CallNextHookEx(nullptr, n, w, l);
    }, GetModuleHandle(nullptr), 0);

    ShowWindow(h, SW_SHOW);
    SetForegroundWindow(h);
    SetFocus(h);

    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    UnhookWindowsHookEx(hook);
    RestoreAll();
    return 0;
}
