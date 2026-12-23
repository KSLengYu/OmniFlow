// Copyright (c) 2026 KSLengYu
// SPDX-License-Identifier: GPL-3.0-only

#define _CRT_SECURE_NO_WARNINGS
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <commctrl.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <shellapi.h>
#include <setupapi.h>
#include <winhttp.h>
#include <objidl.h>
#include <gdiplus.h>
#include <objbase.h>
#include <tlhelp32.h>

#include <string>
#include <vector>
#include <atomic>
#include <cstdio>

#pragma comment(lib, "gdiplus.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "setupapi.lib")
#pragma comment(lib, "winhttp.lib")
#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "shlwapi.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "uuid.lib")

#ifndef DWMWA_USE_IMMUTABLE_DARK_MODE
#define DWMWA_USE_IMMUTABLE_DARK_MODE 20
#endif

#ifndef DWMWA_WINDOW_CORNER_PREFERENCE
#define DWMWA_WINDOW_CORNER_PREFERENCE 33
#endif

#ifndef CLEARTYPE_NATURAL_QUALITY
#define CLEARTYPE_NATURAL_QUALITY 6
#endif

static const int IDR_MANIFEST_ID = 1;
static const int IDI_APP_ICON    = 101;
static const int IDR_AVATAR_JPG  = 102;
static const int IDR_PAYLOAD_CAB = 103;

static const wchar_t* GITHUB_URL = L"https://github.com/KSLengYu/OmniFlow";
static const wchar_t* DOTNET10_DL_URL = L"https://dotnet.microsoft.com/en-us/download/dotnet/10.0";

#if defined(_M_ARM64) || defined(__aarch64__)
static const wchar_t* ARCH_LABEL = L"Windows ARM64";
static const wchar_t* DOTNET_ARCH_LABEL = L"Arm64";
#else
static const wchar_t* ARCH_LABEL = L"Windows x64";
static const wchar_t* DOTNET_ARCH_LABEL = L"x64";
#endif

enum CtrlId {
    IDC_PATH_EDIT = 1001,
    IDC_BROWSE_BTN = 1002,
    IDC_INSTALL_BTN = 1006,
    IDC_DOTNET_BTN = 1007
};

static const UINT WM_GITHUB_SYNCED        = WM_APP + 1;
static const UINT WM_INSTALL_PROGRESS     = WM_APP + 2;
static const UINT WM_INSTALL_DONE         = WM_APP + 3;
static const UINT WM_GITHUB_AVATAR_SYNCED = WM_APP + 4;

struct AppState {
    HWND hwnd = nullptr;
    HWND pathEdit = nullptr;
    HWND browseBtn = nullptr;
    HWND installBtn = nullptr;
    HWND dotnetBtn = nullptr;

    HFONT fontEdit = nullptr;
    HBRUSH brBg = nullptr;
    HBRUSH brEdit = nullptr;

    Gdiplus::Bitmap* avatarImg = nullptr;
    Gdiplus::Image* appIconImg = nullptr;

    bool isEnglish = false;
    bool dotnetReady = false;
    bool installing = false;
    bool installedOk = false;
    bool launchOnExit = true;
    bool createDesktopShortcut = true;
    int progressPct = 0;
    int dpi = 96;

    std::wstring authorName = L"\u695E\u5B87"; // "楞宇"
    std::wstring authorHandle = L"@KSLengYu";
    std::wstring statusText;
    std::wstring installDir;

    RECT rcLangZh{};
    RECT rcLangEn{};
    RECT rcAuthorCard{};
    RECT rcChkDesktop{};
    RECT rcChkLaunch{};
    bool hoverAuthor = false;
    bool hoverLangZh = false;
    bool hoverLangEn = false;
    bool hoverChkDesktop = false;
    bool hoverChkLaunch = false;
    bool pathFocused = false;
    int hoverBtnId = 0;
};

static AppState g;

static inline int S(int px) {
    return MulDiv(px, g.dpi, 96);
}

static inline float SF(float px) {
    return px * (float)g.dpi / 96.0f;
}

static inline std::wstring T(const wchar_t* zh, const wchar_t* en) {
    return g.isEnglish ? std::wstring(en) : std::wstring(zh);
}

static void EnableDarkTitleBar(HWND hwnd) {
    HMODULE hDwm = LoadLibraryW(L"dwmapi.dll");
    if (!hDwm) return;
    typedef HRESULT(WINAPI* PFN_DwmSetWindowAttribute)(HWND, DWORD, LPCVOID, DWORD);
    auto fn = (PFN_DwmSetWindowAttribute)GetProcAddress(hDwm, "DwmSetWindowAttribute");
    if (fn) {
        BOOL val = TRUE;
        fn(hwnd, DWMWA_USE_IMMUTABLE_DARK_MODE, &val, sizeof(val));
        DWORD cornerPref = 2; // DWMWCP_ROUND
        fn(hwnd, DWMWA_WINDOW_CORNER_PREFERENCE, &cornerPref, sizeof(cornerPref));
    }
    FreeLibrary(hDwm);
}

static Gdiplus::Bitmap* DecodeBitmapFromMemory(const void* data, size_t sz) {
    if (!data || sz == 0 || sz > 2 * 1024 * 1024) return nullptr;
    HGLOBAL copyMem = GlobalAlloc(GMEM_MOVEABLE, sz);
    if (!copyMem) return nullptr;
    void* dst = GlobalLock(copyMem);
    if (!dst) {
        GlobalFree(copyMem);
        return nullptr;
    }
    memcpy(dst, data, sz);
    GlobalUnlock(copyMem);

    IStream* stream = nullptr;
    if (CreateStreamOnHGlobal(copyMem, TRUE, &stream) != S_OK || !stream) {
        GlobalFree(copyMem);
        return nullptr;
    }

    Gdiplus::Image* decoded = Gdiplus::Image::FromStream(stream);
    Gdiplus::Bitmap* baked = nullptr;
    if (decoded && decoded->GetLastStatus() == Gdiplus::Ok) {
        UINT iw = decoded->GetWidth();
        UINT ih = decoded->GetHeight();
        if (iw > 0 && ih > 0 && iw <= 4096 && ih <= 4096) {
            auto* tmp = new Gdiplus::Bitmap((INT)iw, (INT)ih, PixelFormat32bppPARGB);
            if (tmp->GetLastStatus() == Gdiplus::Ok) {
                Gdiplus::Graphics g2(tmp);
                g2.SetCompositingMode(Gdiplus::CompositingModeSourceCopy);
                g2.DrawImage(decoded, 0, 0, (INT)iw, (INT)ih);
                baked = tmp;
            } else {
                delete tmp;
            }
        }
    }
    delete decoded;
    stream->Release();
    return baked;
}

static Gdiplus::Bitmap* LoadImageFromResource(int resId, const wchar_t* resType) {
    HRSRC hr = FindResourceW(nullptr, MAKEINTRESOURCEW(resId), resType);
    if (!hr) return nullptr;
    DWORD sz = SizeofResource(nullptr, hr);
    HGLOBAL hg = LoadResource(nullptr, hr);
    if (!hg || sz == 0) return nullptr;
    void* ptr = LockResource(hg);
    if (!ptr) return nullptr;
    return DecodeBitmapFromMemory(ptr, (size_t)sz);
}

static bool CheckDotNet10DesktopRuntime() {
    wchar_t progFiles[MAX_PATH]{};
    if (SHGetFolderPathW(nullptr, CSIDL_PROGRAM_FILES, nullptr, 0, progFiles) != S_OK)
        wcscpy_s(progFiles, L"C:\\Program Files");

    std::wstring searchDir = std::wstring(progFiles) + L"\\dotnet\\shared\\Microsoft.WindowsDesktop.App\\10.*";
    WIN32_FIND_DATAW fd{};
    HANDLE h = FindFirstFileW(searchDir.c_str(), &fd);
    if (h != INVALID_HANDLE_VALUE) {
        FindClose(h);
        return true;
    }

    wchar_t dotnetRoot[MAX_PATH]{};
    DWORD n = GetEnvironmentVariableW(L"DOTNET_ROOT", dotnetRoot, MAX_PATH);
    if (n > 0 && n < MAX_PATH) {
        std::wstring customDir = std::wstring(dotnetRoot) + L"\\shared\\Microsoft.WindowsDesktop.App\\10.*";
        h = FindFirstFileW(customDir.c_str(), &fd);
        if (h != INVALID_HANDLE_VALUE) {
            FindClose(h);
            return true;
        }
    }
    return false;
}

static std::string ExtractJsonStringField(const std::string& body, const char* fieldName) {
    std::string needle = std::string("\"") + fieldName + "\"";
    size_t pos = body.find(needle);
    if (pos == std::string::npos) return {};
    size_t colon = body.find(':', pos + needle.size());
    if (colon == std::string::npos) return {};
    size_t valStart = colon + 1;
    while (valStart < body.size() && (body[valStart] == ' ' || body[valStart] == '\t' || body[valStart] == '\r' || body[valStart] == '\n')) {
        ++valStart;
    }
    if (valStart >= body.size() || body[valStart] != '"') return {};

    std::string raw;
    for (size_t i = valStart + 1; i < body.size(); ++i) {
        if (body[i] == '"') break;
        if (body[i] == '\\' && i + 1 < body.size()) {
            char esc = body[i + 1];
            if (esc == '"' || esc == '\\' || esc == '/') {
                raw.push_back(esc);
                ++i;
                continue;
            }
            if (esc == 'u' && i + 5 < body.size()) {
                unsigned int cp = 0;
                if (sscanf(body.c_str() + i + 2, "%4x", &cp) == 1) {
                    wchar_t wc = (wchar_t)cp;
                    char utf8[4]{};
                    int ulen = WideCharToMultiByte(CP_UTF8, 0, &wc, 1, utf8, sizeof(utf8), nullptr, nullptr);
                    raw.append(utf8, ulen);
                    i += 5;
                    continue;
                }
            }
        }
        raw.push_back(body[i]);
    }
    return raw;
}

static DWORD WINAPI GitHubSyncThread(LPVOID) {
    HINTERNET hSession = WinHttpOpen(L"OmniFlow-Setup/1.0", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!hSession) return 0;
    WinHttpSetTimeouts(hSession, 3000, 3000, 3500, 3500);

    std::string avatarUrl;
    HINTERNET hConn = WinHttpConnect(hSession, L"api.github.com", INTERNET_DEFAULT_HTTPS_PORT, 0);
    if (hConn) {
        HINTERNET hReq = WinHttpOpenRequest(hConn, L"GET", L"/users/KSLengYu", nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
        if (hReq) {
            LPCWSTR hdrs = L"Accept: application/vnd.github+json\r\n";
            if (WinHttpSendRequest(hReq, hdrs, (DWORD)-1L, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
                WinHttpReceiveResponse(hReq, nullptr)) {
                DWORD status = 0, ssz = sizeof(status);
                WinHttpQueryHeaders(hReq, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &status, &ssz, nullptr);
                if (status >= 200 && status < 300) {
                    std::string body;
                    char buf[2048];
                    DWORD avail = 0, readBytes = 0;
                    while (WinHttpQueryDataAvailable(hReq, &avail) && avail > 0 && body.size() < 262144) {
                        DWORD chunk = avail < sizeof(buf) ? avail : (DWORD)sizeof(buf);
                        if (!WinHttpReadData(hReq, buf, chunk, &readBytes) || readBytes == 0) break;
                        body.append(buf, readBytes);
                    }
                    std::string rawName = ExtractJsonStringField(body, "name");
                    if (!rawName.empty()) {
                        int wlen = MultiByteToWideChar(CP_UTF8, 0, rawName.c_str(), (int)rawName.size(), nullptr, 0);
                        if (wlen > 0) {
                            auto* synced = new std::wstring(wlen, L'\0');
                            MultiByteToWideChar(CP_UTF8, 0, rawName.c_str(), (int)rawName.size(), &(*synced)[0], wlen);
                            if (!PostMessageW(g.hwnd, WM_GITHUB_SYNCED, 0, (LPARAM)synced)) {
                                delete synced;
                            }
                        }
                    }
                    avatarUrl = ExtractJsonStringField(body, "avatar_url");
                }
            }
            WinHttpCloseHandle(hReq);
        }
        WinHttpCloseHandle(hConn);
    }

    const std::string avPrefix = "https://avatars.githubusercontent.com/";
    if (avatarUrl.compare(0, avPrefix.size(), avPrefix) == 0) {
        std::string pathUtf8 = avatarUrl.substr(avPrefix.size() - 1);
        if (pathUtf8.find("s=") == std::string::npos) {
            pathUtf8 += (pathUtf8.find('?') == std::string::npos) ? "?s=256" : "&s=256";
        }
        int wplen = MultiByteToWideChar(CP_UTF8, 0, pathUtf8.c_str(), (int)pathUtf8.size(), nullptr, 0);
        if (wplen > 0) {
            std::wstring wpath(wplen, L'\0');
            MultiByteToWideChar(CP_UTF8, 0, pathUtf8.c_str(), (int)pathUtf8.size(), &wpath[0], wplen);
            HINTERNET hAvConn = WinHttpConnect(hSession, L"avatars.githubusercontent.com", INTERNET_DEFAULT_HTTPS_PORT, 0);
            if (hAvConn) {
                HINTERNET hAvReq = WinHttpOpenRequest(hAvConn, L"GET", wpath.c_str(), nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
                if (hAvReq) {
                    if (WinHttpSendRequest(hAvReq, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
                        WinHttpReceiveResponse(hAvReq, nullptr)) {
                        DWORD status = 0, ssz = sizeof(status);
                        WinHttpQueryHeaders(hAvReq, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &status, &ssz, nullptr);
                        if (status >= 200 && status < 300) {
                            std::vector<unsigned char> imgBytes;
                            imgBytes.reserve(32768);
                            unsigned char buf[4096];
                            DWORD avail = 0, readBytes = 0;
                            while (WinHttpQueryDataAvailable(hAvReq, &avail) && avail > 0) {
                                if (imgBytes.size() + avail > 2 * 1024 * 1024) {
                                    imgBytes.clear();
                                    break;
                                }
                                DWORD chunk = avail < sizeof(buf) ? avail : (DWORD)sizeof(buf);
                                if (!WinHttpReadData(hAvReq, buf, chunk, &readBytes) || readBytes == 0) break;
                                imgBytes.insert(imgBytes.end(), buf, buf + readBytes);
                            }
                            if (!imgBytes.empty()) {
                                Gdiplus::Bitmap* bmp = DecodeBitmapFromMemory(imgBytes.data(), imgBytes.size());
                                if (bmp) {
                                    if (!PostMessageW(g.hwnd, WM_GITHUB_AVATAR_SYNCED, 0, (LPARAM)bmp)) {
                                        delete bmp;
                                    }
                                }
                            }
                        }
                    }
                    WinHttpCloseHandle(hAvReq);
                }
                WinHttpCloseHandle(hAvConn);
            }
        }
    }

    WinHttpCloseHandle(hSession);
    return 0;
}

static bool CreateShortcutLnk(const std::wstring& lnkPath, const std::wstring& targetExe, const std::wstring& args, const std::wstring& workDir, const std::wstring& desc) {
    IShellLinkW* psl = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_IShellLinkW, (void**)&psl);
    if (FAILED(hr) || !psl) return false;

    psl->SetPath(targetExe.c_str());
    if (!args.empty()) psl->SetArguments(args.c_str());
    psl->SetWorkingDirectory(workDir.c_str());
    psl->SetDescription(desc.c_str());
    psl->SetIconLocation(targetExe.c_str(), 0);

    IPersistFile* ppf = nullptr;
    bool ok = false;
    if (SUCCEEDED(psl->QueryInterface(IID_IPersistFile, (void**)&ppf)) && ppf) {
        ok = SUCCEEDED(ppf->Save(lnkPath.c_str(), TRUE));
        ppf->Release();
    }
    psl->Release();
    return ok;
}

static void EnsureDirectoryRecursive(const std::wstring& dir) {
    SHCreateDirectoryExW(nullptr, dir.c_str(), nullptr);
}

static void RunSystem32Tool(const wchar_t* exeName, const std::wstring& args, DWORD timeoutMs) {
    wchar_t sysDir[MAX_PATH]{};
    UINT n = GetSystemDirectoryW(sysDir, MAX_PATH);
    if (n == 0 || n >= MAX_PATH) return;
    std::wstring exePath = std::wstring(sysDir) + L"\\" + exeName;
    std::wstring cmdLine = L"\"" + exePath + L"\" " + args;
    std::vector<wchar_t> cmdBuf(cmdLine.begin(), cmdLine.end());
    cmdBuf.push_back(L'\0');

    STARTUPINFOW si{};
    PROCESS_INFORMATION pi{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    if (CreateProcessW(exePath.c_str(), cmdBuf.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, sysDir, &si, &pi)) {
        WaitForSingleObject(pi.hProcess, timeoutMs);
        CloseHandle(pi.hProcess);
        CloseHandle(pi.hThread);
    }
}

static bool IsSafeInstallDirectory(const std::wstring& rawPath, std::wstring& normalizedDir) {
    normalizedDir.clear();
    if (rawPath.empty()) return false;

    wchar_t fullBuf[MAX_PATH]{};
    DWORD n = GetFullPathNameW(rawPath.c_str(), MAX_PATH, fullBuf, nullptr);
    if (n == 0 || n >= MAX_PATH) return false;

    std::wstring full = fullBuf;
    while (full.size() > 3 && (full.back() == L'\\' || full.back() == L'/')) {
        full.pop_back();
    }
    if (full.size() < 4) return false;
    if (full.size() == 3 && full[1] == L':' && full[2] == L'\\') return false;

    const int forbiddenCsidls[] = {
        CSIDL_WINDOWS, CSIDL_SYSTEM, CSIDL_SYSTEMX86,
        CSIDL_PROGRAM_FILES, CSIDL_PROGRAM_FILESX86, CSIDL_COMMON_APPDATA,
        CSIDL_PROFILE, CSIDL_DESKTOPDIRECTORY, CSIDL_COMMON_DESKTOPDIRECTORY,
        CSIDL_PERSONAL
    };
    for (int csidl : forbiddenCsidls) {
        wchar_t folder[MAX_PATH]{};
        if (SHGetFolderPathW(nullptr, csidl, nullptr, 0, folder) == S_OK) {
            std::wstring p = folder;
            while (!p.empty() && (p.back() == L'\\' || p.back() == L'/')) p.pop_back();
            if (!p.empty() && _wcsicmp(full.c_str(), p.c_str()) == 0) return false;
        }
    }

    DWORD attrs = GetFileAttributesW(full.c_str());
    if (attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_REPARSE_POINT) != 0) {
        return false;
    }

    normalizedDir = full;
    return true;
}

static void DeleteDirectoryRecursiveSafe(const std::wstring& dir) {
    DWORD attrs = GetFileAttributesW(dir.c_str());
    if (attrs == INVALID_FILE_ATTRIBUTES || (attrs & FILE_ATTRIBUTE_REPARSE_POINT) != 0) return;
    WIN32_FIND_DATAW fd{};
    HANDLE hFind = FindFirstFileW((dir + L"\\*").c_str(), &fd);
    if (hFind != INVALID_HANDLE_VALUE) {
        do {
            if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0) continue;
            std::wstring sub = dir + L"\\" + fd.cFileName;
            if ((fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0) continue;
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                DeleteDirectoryRecursiveSafe(sub);
            } else {
                SetFileAttributesW(sub.c_str(), FILE_ATTRIBUTE_NORMAL);
                DeleteFileW(sub.c_str());
            }
        } while (FindNextFileW(hFind, &fd));
        FindClose(hFind);
    }
    RemoveDirectoryW(dir.c_str());
}

static void StopUsbProcessesGracefully() {
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap != INVALID_HANDLE_VALUE) {
        PROCESSENTRY32W pe{};
        pe.dwSize = sizeof(pe);
        if (Process32FirstW(snap, &pe)) {
            do {
                if (_wcsicmp(pe.szExeFile, L"omniflow-usb.exe") == 0) {
                    wchar_t evName[64]{};
                    swprintf_s(evName, L"Local\\MacBridgeStop_%lu", pe.th32ProcessID);
                    HANDLE hEv = OpenEventW(EVENT_MODIFY_STATE, FALSE, evName);
                    if (hEv) {
                        SetEvent(hEv);
                        CloseHandle(hEv);
                        HANDLE hProc = OpenProcess(SYNCHRONIZE, FALSE, pe.th32ProcessID);
                        if (hProc) {
                            WaitForSingleObject(hProc, 2200);
                            CloseHandle(hProc);
                        }
                    }
                }
            } while (Process32NextW(snap, &pe));
        }
        CloseHandle(snap);
    }
    RunSystem32Tool(L"taskkill.exe", L"/IM OmniFlow.exe /F", 2500);
    RunSystem32Tool(L"taskkill.exe", L"/IM omniflow-usb.exe /F", 2000);
}

static void RemoveFirewallRules() {
    const wchar_t* rules[] = {
        L"OmniFlow USB-Control-In",
        L"OmniFlow USB-Discovery-In",
        L"MacBridge SMB-In",
        L"MacBridge Ping-In",
        L"MacBridge SpeedTest 19876"
    };
    for (const auto* r : rules) {
        RunSystem32Tool(L"netsh.exe", std::wstring(L"advfirewall firewall delete rule name=\"") + r + L"\"", 4000);
    }
}

struct CabCtx {
    std::wstring destDir;
    int count = 0;
};

static UINT CALLBACK CabNotifyCallback(PVOID context, UINT notification, UINT_PTR param1, UINT_PTR param2) {
    CabCtx* ctx = (CabCtx*)context;
    if (notification == SPFILENOTIFY_FILEINCABINET) {
        auto* info = (FILE_IN_CABINET_INFO_W*)param1;
        std::wstring target = ctx->destDir + L"\\" + info->NameInCabinet;
        wcscpy_s(info->FullTargetName, MAX_PATH, target.c_str());
        ctx->count++;
        int pct = 30 + (ctx->count * 7);
        if (pct > 82) pct = 82;
        PostMessageW(g.hwnd, WM_INSTALL_PROGRESS, (WPARAM)pct, 0);
        return FILEOP_DOIT;
    }
    return NO_ERROR;
}

static bool ExtractCabToDir(const std::wstring& destDir, bool postProgress) {
    HRSRC hr = FindResourceW(nullptr, MAKEINTRESOURCEW(IDR_PAYLOAD_CAB), RT_RCDATA);
    if (!hr) return false;
    DWORD cabSz = SizeofResource(nullptr, hr);
    HGLOBAL hg = LoadResource(nullptr, hr);
    void* cabPtr = hg ? LockResource(hg) : nullptr;
    if (!cabPtr || cabSz == 0) return false;

    wchar_t tempDir[MAX_PATH]{};
    GetTempPathW(MAX_PATH, tempDir);
    wchar_t tempCab[MAX_PATH]{};
    swprintf_s(tempCab, L"%somniflow_setup_%lu.cab", tempDir, GetCurrentProcessId());

    HANDLE hFile = CreateFileW(tempCab, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hFile == INVALID_HANDLE_VALUE) return false;
    DWORD written = 0;
    WriteFile(hFile, cabPtr, cabSz, &written, nullptr);
    CloseHandle(hFile);

    CabCtx ctx{ destDir, 0 };
    BOOL cabOk = SetupIterateCabinetW(tempCab, 0, postProgress ? CabNotifyCallback : [](PVOID c, UINT n, UINT_PTR p1, UINT_PTR) -> UINT {
        if (n == SPFILENOTIFY_FILEINCABINET) {
            auto* ctx2 = (CabCtx*)c;
            auto* info = (FILE_IN_CABINET_INFO_W*)p1;
            wcscpy_s(info->FullTargetName, MAX_PATH, (ctx2->destDir + L"\\" + info->NameInCabinet).c_str());
            ctx2->count++;
            return FILEOP_DOIT;
        }
        return NO_ERROR;
    }, &ctx);
    DeleteFileW(tempCab);
    return cabOk && ctx.count > 0;
}

static DWORD WINAPI InstallWorkerThread(LPVOID param) {
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    std::wstring* pDir = (std::wstring*)param;
    std::wstring destDir = *pDir;
    delete pDir;

    auto reportFail = [](const std::wstring& msg) {
        PostMessageW(g.hwnd, WM_INSTALL_DONE, 0, (LPARAM)(new std::wstring(msg)));
    };

    PostMessageW(g.hwnd, WM_INSTALL_PROGRESS, 12, 0);
    StopUsbProcessesGracefully();
    Sleep(250);

    EnsureDirectoryRecursive(destDir);
    if (GetFileAttributesW(destDir.c_str()) == INVALID_FILE_ATTRIBUTES) {
        reportFail(T(L"\u65E0\u6CD5\u521B\u5EFA\u5B89\u88C5\u76EE\u5F55", L"Failed to create target directory."));
        CoUninitialize();
        return 0;
    }

    PostMessageW(g.hwnd, WM_INSTALL_PROGRESS, 22, 0);
    if (!ExtractCabToDir(destDir, true)) {
        reportFail(T(L"\u89E3\u538B\u5B89\u88C5\u6587\u4EF6\u5931\u8D25\uFF0C\u8BF7\u68C0\u67E5\u76EE\u5F55\u6743\u9650", L"Failed to extract files. Check directory permissions."));
        CoUninitialize();
        return 0;
    }

    PostMessageW(g.hwnd, WM_INSTALL_PROGRESS, 88, 0);
    wchar_t selfExe[MAX_PATH]{};
    GetModuleFileNameW(nullptr, selfExe, MAX_PATH);
    std::wstring uninstExe = destDir + L"\\OmniFlow-Uninstall.exe";
    CopyFileW(selfExe, uninstExe.c_str(), FALSE);

    std::wstring appExe = destDir + L"\\OmniFlow.exe";
    std::wstring uninstCmd = L"\"" + uninstExe + L"\" --uninstall \"" + destDir + L"\"";

    HKEY hKey = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\OmniFlow",
                        0, nullptr, 0, KEY_WRITE, nullptr, &hKey, nullptr) == ERROR_SUCCESS) {
        auto setReg = [&](const wchar_t* name, const std::wstring& val) {
            RegSetValueExW(hKey, name, 0, REG_SZ, (const BYTE*)val.c_str(), (DWORD)((val.size() + 1) * sizeof(wchar_t)));
        };
        setReg(L"DisplayName", L"OmniFlow");
        setReg(L"DisplayVersion", L"1.0.0");
        setReg(L"Publisher", g.authorName + L" (@KSLengYu)");
        setReg(L"URLInfoAbout", GITHUB_URL);
        setReg(L"DisplayIcon", appExe);
        setReg(L"InstallLocation", destDir);
        setReg(L"UninstallString", uninstCmd);
        DWORD noModify = 1;
        RegSetValueExW(hKey, L"NoModify", 0, REG_DWORD, (const BYTE*)&noModify, sizeof(noModify));
        RegSetValueExW(hKey, L"NoRepair", 0, REG_DWORD, (const BYTE*)&noModify, sizeof(noModify));
        RegCloseKey(hKey);
    }

    PostMessageW(g.hwnd, WM_INSTALL_PROGRESS, 94, 0);
    wchar_t programsPath[MAX_PATH]{};
    if (SHGetFolderPathW(nullptr, CSIDL_PROGRAMS, nullptr, 0, programsPath) == S_OK) {
        std::wstring smDir = std::wstring(programsPath) + L"\\OmniFlow";
        EnsureDirectoryRecursive(smDir);
        CreateShortcutLnk(smDir + L"\\OmniFlow.lnk", appExe, L"", destDir, L"OmniFlow Cross-OS Flow");
        CreateShortcutLnk(smDir + L"\\Uninstall OmniFlow.lnk", uninstExe, L"--uninstall \"" + destDir + L"\"", destDir, L"Uninstall OmniFlow");
    }

    if (g.createDesktopShortcut) {
        wchar_t deskPath[MAX_PATH]{};
        if (SHGetFolderPathW(nullptr, CSIDL_DESKTOPDIRECTORY, nullptr, 0, deskPath) == S_OK) {
            CreateShortcutLnk(std::wstring(deskPath) + L"\\OmniFlow.lnk", appExe, L"", destDir, L"OmniFlow Cross-OS Flow");
        }
    }

    PostMessageW(g.hwnd, WM_INSTALL_PROGRESS, 100, 0);
    PostMessageW(g.hwnd, WM_INSTALL_DONE, 1, 0);
    CoUninitialize();
    return 0;
}

// --- Modern GDI+ Rounded Helpers & Typography ---

static void AddRoundRectPath(Gdiplus::GraphicsPath& path, Gdiplus::RectF r, float radius) {
    float d = radius * 2.0f;
    if (d > r.Width) d = r.Width;
    if (d > r.Height) d = r.Height;
    path.AddArc(r.X, r.Y, d, d, 180.0f, 90.0f);
    path.AddArc(r.X + r.Width - d, r.Y, d, d, 270.0f, 90.0f);
    path.AddArc(r.X + r.Width - d, r.Y + r.Height - d, d, d, 0.0f, 90.0f);
    path.AddArc(r.X, r.Y + r.Height - d, d, d, 90.0f, 90.0f);
    path.CloseFigure();
}

static void FillRoundRect(Gdiplus::Graphics& gfx, Gdiplus::RectF r, float radius, Gdiplus::Color fill) {
    Gdiplus::GraphicsPath p;
    AddRoundRectPath(p, r, radius);
    Gdiplus::SolidBrush br(fill);
    gfx.FillPath(&br, &p);
}

static void DrawRoundCard(Gdiplus::Graphics& gfx, Gdiplus::RectF r, float radius, Gdiplus::Color fill, Gdiplus::Color border, float strokeW = 1.0f) {
    Gdiplus::GraphicsPath p;
    AddRoundRectPath(p, r, radius);
    Gdiplus::SolidBrush br(fill);
    Gdiplus::Pen pen(border, strokeW);
    gfx.FillPath(&br, &p);
    gfx.DrawPath(&pen, &p);
}

static Gdiplus::FontFamily* MakeUiFontFamily() {
    auto* f = new Gdiplus::FontFamily(L"Microsoft YaHei UI");
    if (f->IsAvailable()) return f;
    delete f;
    f = new Gdiplus::FontFamily(L"Segoe UI");
    if (f->IsAvailable()) return f;
    delete f;
    return Gdiplus::FontFamily::GenericSansSerif()->Clone();
}

static void DrawTextGdip(
    Gdiplus::Graphics& gfx,
    const Gdiplus::FontFamily* ff,
    const std::wstring& text,
    float pxSize,
    INT style,
    Gdiplus::RectF rect,
    Gdiplus::Color col,
    Gdiplus::StringAlignment hAlign = Gdiplus::StringAlignmentNear,
    Gdiplus::StringAlignment vAlign = Gdiplus::StringAlignmentCenter)
{
    Gdiplus::Font font(ff, pxSize, style, Gdiplus::UnitPixel);
    Gdiplus::SolidBrush br(col);
    Gdiplus::StringFormat fmt(Gdiplus::StringFormatFlagsNoWrap);
    fmt.SetAlignment(hAlign);
    fmt.SetLineAlignment(vAlign);
    fmt.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
    gfx.DrawString(text.c_str(), (INT)text.size(), &font, rect, &fmt, &br);
}

static float MeasureTextWidthGdip(
    Gdiplus::Graphics& gfx,
    const Gdiplus::FontFamily* ff,
    const std::wstring& text,
    float pxSize,
    INT style)
{
    Gdiplus::Font font(ff, pxSize, style, Gdiplus::UnitPixel);
    Gdiplus::StringFormat fmt(Gdiplus::StringFormatFlagsNoWrap | Gdiplus::StringFormatFlagsMeasureTrailingSpaces);
    Gdiplus::RectF layout(0.0f, 0.0f, 2000.0f, 100.0f);
    Gdiplus::RectF bounds;
    gfx.MeasureString(text.c_str(), (INT)text.size(), &font, layout, &fmt, &bounds);
    return bounds.Width;
}

static void DrawCircularAvatar(
    Gdiplus::Graphics& gfx,
    Gdiplus::Image* img,
    Gdiplus::RectF dest,
    Gdiplus::Color borderCol)
{
    Gdiplus::GraphicsState st = gfx.Save();
    gfx.SetSmoothingMode(Gdiplus::SmoothingModeHighQuality);
    gfx.SetCompositingQuality(Gdiplus::CompositingQualityHighQuality);
    gfx.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
    gfx.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHighQuality);

    Gdiplus::GraphicsPath clip;
    clip.AddEllipse(dest);
    gfx.SetClip(&clip);

    if (img && img->GetWidth() > 0 && img->GetHeight() > 0) {
        Gdiplus::REAL srcW = (Gdiplus::REAL)img->GetWidth();
        Gdiplus::REAL srcH = (Gdiplus::REAL)img->GetHeight();
        Gdiplus::REAL side = (srcW < srcH) ? srcW : srcH;
        Gdiplus::REAL srcX = (srcW - side) * 0.5f;
        Gdiplus::REAL srcY = (srcH - side) * 0.5f;
        gfx.DrawImage(img, dest, srcX, srcY, side, side, Gdiplus::UnitPixel);
    } else {
        Gdiplus::SolidBrush brFallback(Gdiplus::Color(255, 0x26, 0x2C, 0x38));
        gfx.FillEllipse(&brFallback, dest);
    }
    gfx.Restore(st);

    Gdiplus::Pen ring(borderCol, 1.0f);
    gfx.DrawEllipse(&ring, dest);
}

static void DrawCheckCircleIcon(Gdiplus::Graphics& gfx, float x, float y, float sz, Gdiplus::Color col) {
    Gdiplus::SolidBrush br(col);
    gfx.FillEllipse(&br, x, y, sz, sz);
    Gdiplus::Pen ck(Gdiplus::Color(255, 0x0E, 0x11, 0x16), SF(1.6f));
    ck.SetStartCap(Gdiplus::LineCapRound);
    ck.SetEndCap(Gdiplus::LineCapRound);
    ck.SetLineJoin(Gdiplus::LineJoinRound);
    Gdiplus::PointF pts[3] = {
        {x + sz * 0.27f, y + sz * 0.52f},
        {x + sz * 0.44f, y + sz * 0.69f},
        {x + sz * 0.74f, y + sz * 0.34f}
    };
    gfx.DrawLines(&ck, pts, 3);
}

static void DrawWarningTriangleIcon(Gdiplus::Graphics& gfx, float x, float y, float sz, Gdiplus::Color col) {
    Gdiplus::Pen tri(col, SF(1.4f));
    tri.SetLineJoin(Gdiplus::LineJoinRound);
    Gdiplus::PointF pts[3] = {
        {x + sz * 0.50f, y + sz * 0.12f},
        {x + sz * 0.90f, y + sz * 0.86f},
        {x + sz * 0.10f, y + sz * 0.86f}
    };
    gfx.DrawPolygon(&tri, pts, 3);
    Gdiplus::Pen stem(col, SF(1.4f));
    stem.SetStartCap(Gdiplus::LineCapRound);
    stem.SetEndCap(Gdiplus::LineCapRound);
    gfx.DrawLine(&stem, x + sz * 0.50f, y + sz * 0.39f, x + sz * 0.50f, y + sz * 0.61f);
    Gdiplus::SolidBrush dot(col);
    gfx.FillEllipse(&dot, x + sz * 0.43f, y + sz * 0.70f, sz * 0.14f, sz * 0.14f);
}

static void DrawExternalArrowIcon(Gdiplus::Graphics& gfx, float x, float y, float sz, Gdiplus::Color col) {
    Gdiplus::Pen pen(col, SF(1.25f));
    pen.SetStartCap(Gdiplus::LineCapRound);
    pen.SetEndCap(Gdiplus::LineCapRound);
    pen.SetLineJoin(Gdiplus::LineJoinRound);
    gfx.DrawLine(&pen, x + sz * 0.20f, y + sz * 0.80f, x + sz * 0.82f, y + sz * 0.18f);
    Gdiplus::PointF head[3] = {
        {x + sz * 0.34f, y + sz * 0.18f},
        {x + sz * 0.82f, y + sz * 0.18f},
        {x + sz * 0.82f, y + sz * 0.66f}
    };
    gfx.DrawLines(&pen, head, 3);
}

static void DrawOwnerButton(const DRAWITEMSTRUCT* dis) {
    if (!dis) return;
    RECT rc = dis->rcItem;
    int w = rc.right - rc.left;
    int h = rc.bottom - rc.top;
    if (w <= 0 || h <= 0) return;

    HDC memDc = CreateCompatibleDC(dis->hDC);
    HBITMAP memBmp = CreateCompatibleBitmap(dis->hDC, w, h);
    HGDIOBJ oldBmp = SelectObject(memDc, memBmp);

    Gdiplus::Graphics gfx(memDc);
    gfx.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    gfx.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);

    bool disabled = (dis->itemState & ODS_DISABLED) != 0;
    bool pressed = (dis->itemState & ODS_SELECTED) != 0;
    bool focused = (dis->itemState & ODS_FOCUS) != 0 && !disabled;
    bool isPrimary = (dis->CtlID == IDC_INSTALL_BTN);
    bool hovered = (g.hoverBtnId == (int)dis->CtlID) && !disabled;

    // Match parent surface behind button corners
    Gdiplus::Color backdrop = (dis->CtlID == IDC_INSTALL_BTN)
        ? Gdiplus::Color(255, 0x15, 0x18, 0x1E)
        : Gdiplus::Color(255, 0x18, 0x1B, 0x21);
    Gdiplus::SolidBrush brBack(backdrop);
    gfx.FillRectangle(&brBack, 0, 0, w, h);

    Gdiplus::Color fill, border, textCol;
    if (isPrimary) {
        if (disabled) {
            fill = Gdiplus::Color(255, 0x1F, 0x35, 0x50);
            border = Gdiplus::Color(255, 0x29, 0x45, 0x67);
            textCol = Gdiplus::Color(255, 0x9B, 0xA8, 0xBA);
        } else if (pressed) {
            fill = Gdiplus::Color(255, 0x07, 0x62, 0xBE);
            border = Gdiplus::Color(255, 0x09, 0x74, 0xDF);
            textCol = Gdiplus::Color(255, 255, 255, 255);
        } else if (hovered) {
            fill = Gdiplus::Color(255, 0x15, 0x83, 0xEE);
            border = Gdiplus::Color(255, 0x3B, 0x9A, 0xF5);
            textCol = Gdiplus::Color(255, 255, 255, 255);
        } else {
            fill = Gdiplus::Color(255, 0x09, 0x74, 0xDF);
            border = Gdiplus::Color(255, 0x1B, 0x82, 0xE8);
            textCol = Gdiplus::Color(255, 255, 255, 255);
        }
    } else {
        if (disabled) {
            fill = Gdiplus::Color(255, 0x1A, 0x1E, 0x25);
            border = Gdiplus::Color(255, 0x24, 0x29, 0x33);
            textCol = Gdiplus::Color(255, 0x6C, 0x74, 0x82);
        } else if (pressed) {
            fill = Gdiplus::Color(255, 0x1C, 0x21, 0x2A);
            border = Gdiplus::Color(255, 0x3D, 0x45, 0x54);
            textCol = Gdiplus::Color(255, 0xF3, 0xF5, 0xF8);
        } else if (hovered) {
            fill = Gdiplus::Color(255, 0x26, 0x2C, 0x37);
            border = Gdiplus::Color(255, 0x40, 0x48, 0x57);
            textCol = Gdiplus::Color(255, 0xF3, 0xF5, 0xF8);
        } else {
            fill = Gdiplus::Color(255, 0x20, 0x25, 0x2E);
            border = Gdiplus::Color(255, 0x32, 0x38, 0x45);
            textCol = Gdiplus::Color(255, 0xE2, 0xE6, 0xEC);
        }
    }

    DrawRoundCard(gfx, Gdiplus::RectF(0.5f, 0.5f, (float)w - 1.5f, (float)h - 1.5f), SF(7.0f), fill, border, 1.0f);
    if (focused) {
        Gdiplus::GraphicsPath fp;
        AddRoundRectPath(fp, Gdiplus::RectF(2.0f, 2.0f, (float)w - 4.5f, (float)h - 4.5f), SF(5.5f));
        Gdiplus::Pen fpen(isPrimary ? Gdiplus::Color(210, 255, 255, 255) : Gdiplus::Color(220, 0x0A, 0x84, 0xFF), 1.0f);
        gfx.DrawPath(&fpen, &fp);
    }

    wchar_t buf[128]{};
    GetWindowTextW(dis->hwndItem, buf, 128);
    Gdiplus::FontFamily* ff = MakeUiFontFamily();
    DrawTextGdip(
        gfx, ff, buf,
        SF(isPrimary ? 13.0f : 12.0f),
        isPrimary ? Gdiplus::FontStyleBold : Gdiplus::FontStyleRegular,
        Gdiplus::RectF(4.0f, 0.0f, (float)w - 8.0f, (float)h),
        textCol,
        Gdiplus::StringAlignmentCenter,
        Gdiplus::StringAlignmentCenter);
    delete ff;

    BitBlt(dis->hDC, 0, 0, w, h, memDc, 0, 0, SRCCOPY);
    SelectObject(memDc, oldBmp);
    DeleteObject(memBmp);
    DeleteDC(memDc);
}

static void RefreshUiLanguageStrings() {
    if (!g.hwnd) return;
    SetWindowTextW(g.hwnd, T(L"OmniFlow \u5B89\u88C5\u5668", L"OmniFlow Installer").c_str());
    SetWindowTextW(g.browseBtn, T(L"\u6D4F\u89C8...", L"Browse...").c_str());

    if (g.installedOk) {
        SetWindowTextW(g.installBtn, T(L"\u5B8C\u6210", L"Finish").c_str());
    } else if (g.installing) {
        SetWindowTextW(g.installBtn, T(L"\u6B63\u5728\u5B89\u88C5...", L"Installing...").c_str());
    } else {
        SetWindowTextW(g.installBtn, T(L"\u5B89\u88C5", L"Install").c_str());
    }

    if (!g.dotnetReady && g.dotnetBtn) {
        SetWindowTextW(g.dotnetBtn, T(L"\u4E0B\u8F7D .NET 10", L"Get .NET 10").c_str());
    }
    InvalidateRect(g.hwnd, nullptr, FALSE);
    InvalidateRect(g.browseBtn, nullptr, FALSE);
    InvalidateRect(g.installBtn, nullptr, FALSE);
    if (g.dotnetBtn) InvalidateRect(g.dotnetBtn, nullptr, FALSE);
}

static void DrawCheckboxRow(
    Gdiplus::Graphics& gfx,
    const Gdiplus::FontFamily* ff,
    const RECT& rcRow,
    bool checked,
    bool hovered,
    bool disabled,
    bool isTopHalf,
    float radius,
    const std::wstring& label)
{
    if (hovered && !disabled) {
        Gdiplus::GraphicsPath hp;
        Gdiplus::RectF rf((float)rcRow.left, (float)rcRow.top,
            (float)(rcRow.right - rcRow.left), (float)(rcRow.bottom - rcRow.top));
        float d = radius * 2.0f;
        if (isTopHalf) {
            hp.AddArc(rf.X, rf.Y, d, d, 180.0f, 90.0f);
            hp.AddArc(rf.X + rf.Width - d, rf.Y, d, d, 270.0f, 90.0f);
            hp.AddLine(rf.X + rf.Width, rf.Y + rf.Height, rf.X, rf.Y + rf.Height);
            hp.CloseFigure();
        } else {
            hp.AddLine(rf.X, rf.Y, rf.X + rf.Width, rf.Y);
            hp.AddArc(rf.X + rf.Width - d, rf.Y + rf.Height - d, d, d, 0.0f, 90.0f);
            hp.AddArc(rf.X, rf.Y + rf.Height - d, d, d, 90.0f, 90.0f);
            hp.CloseFigure();
        }
        Gdiplus::SolidBrush hbr(Gdiplus::Color(255, 0x20, 0x25, 0x2E));
        gfx.FillPath(&hbr, &hp);
    }

    float boxSz = SF(16.0f);
    float bx = (float)rcRow.left + SF(16.0f);
    float by = (float)rcRow.top + ((rcRow.bottom - rcRow.top) - boxSz) * 0.5f;
    Gdiplus::RectF boxR(bx, by, boxSz, boxSz);

    if (checked) {
        Gdiplus::Color fill = disabled ? Gdiplus::Color(255, 0x26, 0x4E, 0x7A) : Gdiplus::Color(255, 0x0A, 0x84, 0xFF);
        Gdiplus::Color bd = disabled ? Gdiplus::Color(255, 0x31, 0x5B, 0x89) : Gdiplus::Color(255, 0x28, 0x95, 0xFF);
        DrawRoundCard(gfx, boxR, SF(4.5f), fill, bd, 1.0f);
        Gdiplus::Pen ck(disabled ? Gdiplus::Color(255, 0xC8, 0xD2, 0xDF) : Gdiplus::Color(255, 255, 255, 255), SF(1.8f));
        ck.SetStartCap(Gdiplus::LineCapRound);
        ck.SetEndCap(Gdiplus::LineCapRound);
        ck.SetLineJoin(Gdiplus::LineJoinRound);
        Gdiplus::PointF pts[3] = {
            {bx + boxSz * 0.24f, by + boxSz * 0.52f},
            {bx + boxSz * 0.44f, by + boxSz * 0.72f},
            {bx + boxSz * 0.77f, by + boxSz * 0.30f}
        };
        gfx.DrawLines(&ck, pts, 3);
    } else {
        Gdiplus::Color bd = hovered && !disabled
            ? Gdiplus::Color(255, 0x52, 0x5B, 0x6B)
            : Gdiplus::Color(255, 0x3A, 0x41, 0x4F);
        DrawRoundCard(gfx, boxR, SF(4.5f),
            Gdiplus::Color(255, 0x0E, 0x10, 0x14), bd, 1.1f);
    }

    Gdiplus::Color lblCol = disabled
        ? Gdiplus::Color(255, 0x74, 0x7D, 0x8C)
        : Gdiplus::Color(255, 0xEC, 0xEF, 0xF4);
    Gdiplus::RectF lblR(bx + boxSz + SF(11.0f), (float)rcRow.top,
        (float)(rcRow.right - rcRow.left) - boxSz - SF(42.0f), (float)(rcRow.bottom - rcRow.top));
    DrawTextGdip(gfx, ff, label, SF(12.5f), Gdiplus::FontStyleRegular, lblR, lblCol);
}

static void PaintWindow(HWND hwnd) {
    PAINTSTRUCT ps{};
    HDC hdc = BeginPaint(hwnd, &ps);
    RECT rc{};
    GetClientRect(hwnd, &rc);

    HDC memDc = CreateCompatibleDC(hdc);
    HBITMAP memBmp = CreateCompatibleBitmap(hdc, rc.right, rc.bottom);
    HGDIOBJ oldBmp = SelectObject(memDc, memBmp);

    Gdiplus::Graphics gfx(memDc);
    gfx.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    gfx.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
    gfx.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);

    Gdiplus::FontFamily* ff = MakeUiFontFamily();

    // Neutral Fluent Dark Canvas (#111317)
    Gdiplus::SolidBrush brCanvas(Gdiplus::Color(255, 0x11, 0x13, 0x17));
    gfx.FillRectangle(&brCanvas, 0, 0, rc.right, rc.bottom);

    // 1. Header
    if (g.appIconImg) {
        gfx.DrawImage(g.appIconImg, S(24), S(19), S(42), S(42));
    }
    const std::wstring titleStr = L"OmniFlow";
    float titleW = MeasureTextWidthGdip(gfx, ff, titleStr, SF(19.0f), Gdiplus::FontStyleBold);
    DrawTextGdip(gfx, ff, titleStr, SF(19.0f), Gdiplus::FontStyleBold,
        Gdiplus::RectF((float)S(78), (float)S(17), titleW + SF(8.0f), (float)S(26)),
        Gdiplus::Color(255, 0xF3, 0xF5, 0xF8));

    std::wstring verArch = std::wstring(L"v1.0.0  ") + ARCH_LABEL;
    float pillW = MeasureTextWidthGdip(gfx, ff, verArch, SF(10.5f), Gdiplus::FontStyleRegular) + SF(14.0f);
    float pillX = (float)S(78) + titleW + SF(10.0f);
    DrawRoundCard(gfx, Gdiplus::RectF(pillX, (float)S(21), pillW, (float)S(19)), SF(9.5f),
        Gdiplus::Color(255, 0x1C, 0x20, 0x28), Gdiplus::Color(255, 0x2B, 0x31, 0x3D), 1.0f);
    DrawTextGdip(gfx, ff, verArch, SF(10.5f), Gdiplus::FontStyleRegular,
        Gdiplus::RectF(pillX, (float)S(21), pillW, (float)S(19)),
        Gdiplus::Color(255, 0x9B, 0xA3, 0xB0), Gdiplus::StringAlignmentCenter, Gdiplus::StringAlignmentCenter);

    std::wstring sub = T(
        L"\u8DE8\u8BBE\u5907\u952E\u9F20\u5171\u4EAB\u3001\u8FB9\u7F18\u4F20\u9001\u5E26\u4E0E USB-C \u76F4\u8FDE",
        L"Cross-OS KVM, file portal, clipboard sync, and USB-C bridge");
    DrawTextGdip(gfx, ff, sub, SF(12.0f), Gdiplus::FontStyleRegular,
        Gdiplus::RectF((float)S(78), (float)S(44), (float)(rc.right - S(190)), (float)S(20)),
        Gdiplus::Color(255, 0x9B, 0xA3, 0xB0));

    // Segmented Language Toggle (neutral elevated active segment)
    int langRight = rc.right - S(24);
    g.rcLangEn = { langRight - S(38), S(24), langRight - S(2), S(48) };
    g.rcLangZh = { langRight - S(74), S(24), langRight - S(38), S(48) };
    DrawRoundCard(gfx, Gdiplus::RectF((float)(langRight - S(76)), (float)S(22), (float)S(76), (float)S(28)), SF(7.0f),
        Gdiplus::Color(255, 0x18, 0x1B, 0x21), Gdiplus::Color(255, 0x25, 0x2A, 0x34), 1.0f);
    RECT activeR = g.isEnglish ? g.rcLangEn : g.rcLangZh;
    DrawRoundCard(gfx,
        Gdiplus::RectF((float)activeR.left, (float)activeR.top, (float)(activeR.right - activeR.left), (float)(activeR.bottom - activeR.top)),
        SF(5.5f), Gdiplus::Color(255, 0x2A, 0x30, 0x3C), Gdiplus::Color(255, 0x3B, 0x43, 0x52), 1.0f);
    Gdiplus::Color zhCol = !g.isEnglish
        ? Gdiplus::Color(255, 0xF3, 0xF5, 0xF8)
        : (g.hoverLangZh ? Gdiplus::Color(255, 0xD1, 0xD7, 0xE0) : Gdiplus::Color(255, 0x8F, 0x97, 0xA6));
    Gdiplus::Color enCol = g.isEnglish
        ? Gdiplus::Color(255, 0xF3, 0xF5, 0xF8)
        : (g.hoverLangEn ? Gdiplus::Color(255, 0xD1, 0xD7, 0xE0) : Gdiplus::Color(255, 0x8F, 0x97, 0xA6));
    DrawTextGdip(gfx, ff, L"\u4E2D", SF(11.5f), !g.isEnglish ? Gdiplus::FontStyleBold : Gdiplus::FontStyleRegular,
        Gdiplus::RectF((float)g.rcLangZh.left, (float)g.rcLangZh.top, (float)(g.rcLangZh.right - g.rcLangZh.left), (float)(g.rcLangZh.bottom - g.rcLangZh.top)),
        zhCol, Gdiplus::StringAlignmentCenter, Gdiplus::StringAlignmentCenter);
    DrawTextGdip(gfx, ff, L"EN", SF(11.5f), g.isEnglish ? Gdiplus::FontStyleBold : Gdiplus::FontStyleRegular,
        Gdiplus::RectF((float)g.rcLangEn.left, (float)g.rcLangEn.top, (float)(g.rcLangEn.right - g.rcLangEn.left), (float)(g.rcLangEn.bottom - g.rcLangEn.top)),
        enCol, Gdiplus::StringAlignmentCenter, Gdiplus::StringAlignmentCenter);

    // 2. Section 1: Install Location (Task-First)
    DrawRoundCard(gfx, Gdiplus::RectF((float)S(24), (float)S(88), (float)(rc.right - S(48)), (float)S(96)),
        SF(10.0f), Gdiplus::Color(255, 0x18, 0x1B, 0x21), Gdiplus::Color(255, 0x25, 0x2A, 0x34), 1.0f);

    DrawTextGdip(gfx, ff, T(L"\u5B89\u88C5\u76EE\u5F55", L"Install Location"), SF(12.5f), Gdiplus::FontStyleBold,
        Gdiplus::RectF((float)S(40), (float)S(100), (float)S(140), (float)S(22)),
        Gdiplus::Color(255, 0xF3, 0xF5, 0xF8));

    std::wstring dnText = g.dotnetReady
        ? T(L".NET 10 \u684C\u9762\u8FD0\u884C\u65F6\u5DF2\u5C31\u7EEA", L".NET 10 Desktop Runtime Ready")
        : (g.isEnglish
            ? (std::wstring(L"Needs .NET 10 ") + DOTNET_ARCH_LABEL)
            : (std::wstring(L"\u9700\u8981 .NET 10 ") + DOTNET_ARCH_LABEL + L" \u8FD0\u884C\u65F6"));
    Gdiplus::Color dnCol = g.dotnetReady
        ? Gdiplus::Color(255, 0x2E, 0xB8, 0x72)
        : Gdiplus::Color(255, 0xE5, 0xA9, 0x3B);
    float dnRight = (float)(g.dotnetReady ? (rc.right - S(40)) : (rc.right - S(138)));
    float dnTextW = MeasureTextWidthGdip(gfx, ff, dnText, SF(11.5f), Gdiplus::FontStyleRegular);
    float iconSz = SF(13.0f);
    float iconX = dnRight - dnTextW - iconSz - SF(6.0f);
    if (iconX < (float)S(180)) iconX = (float)S(180);
    if (g.dotnetReady) {
        DrawCheckCircleIcon(gfx, iconX, (float)S(104), iconSz, dnCol);
    } else {
        DrawWarningTriangleIcon(gfx, iconX, (float)S(104), iconSz, dnCol);
    }
    DrawTextGdip(gfx, ff, dnText, SF(11.5f), Gdiplus::FontStyleRegular,
        Gdiplus::RectF(iconX + iconSz + SF(5.0f), (float)S(100), dnRight - (iconX + iconSz + SF(5.0f)), (float)S(22)),
        dnCol, Gdiplus::StringAlignmentFar, Gdiplus::StringAlignmentCenter);

    // Recessed path input container with focus ring
    Gdiplus::Color inputBd = g.pathFocused
        ? Gdiplus::Color(255, 0x0A, 0x84, 0xFF)
        : Gdiplus::Color(255, 0x2A, 0x30, 0x3B);
    DrawRoundCard(gfx, Gdiplus::RectF((float)S(40), (float)S(132), (float)(rc.right - S(172)), (float)S(34)),
        SF(7.0f), Gdiplus::Color(255, 0x0E, 0x10, 0x14), inputBd, g.pathFocused ? 1.4f : 1.0f);

    // 3. Section 2: Install Options (Grouped Rows with Hairline Divider)
    DrawRoundCard(gfx, Gdiplus::RectF((float)S(24), (float)S(198), (float)(rc.right - S(48)), (float)S(90)),
        SF(10.0f), Gdiplus::Color(255, 0x18, 0x1B, 0x21), Gdiplus::Color(255, 0x25, 0x2A, 0x34), 1.0f);

    g.rcChkDesktop = { S(25), S(199), rc.right - S(25), S(243) };
    g.rcChkLaunch  = { S(25), S(244), rc.right - S(25), S(287) };

    DrawCheckboxRow(gfx, ff, g.rcChkDesktop, g.createDesktopShortcut, g.hoverChkDesktop,
        (g.installing || g.installedOk), true, SF(9.0f),
        T(L"\u521B\u5EFA\u684C\u9762\u5FEB\u6377\u65B9\u5F0F (OmniFlow)", L"Create Desktop shortcut (OmniFlow)"));

    Gdiplus::Pen divPen(Gdiplus::Color(255, 0x25, 0x2A, 0x34), 1.0f);
    gfx.DrawLine(&divPen, (float)S(40), (float)S(243) + 0.5f, (float)(rc.right - S(40)), (float)S(243) + 0.5f);

    DrawCheckboxRow(gfx, ff, g.rcChkLaunch, g.launchOnExit, g.hoverChkLaunch,
        g.installedOk, false, SF(9.0f),
        T(L"\u5B89\u88C5\u5B8C\u6210\u540E\u7ACB\u5373\u542F\u52A8 OmniFlow", L"Launch OmniFlow after installing"));

    // 4. Status & Progress
    if (!g.statusText.empty()) {
        float stX = (float)S(24);
        Gdiplus::Color stCol = g.installedOk
            ? Gdiplus::Color(255, 0x2E, 0xB8, 0x72)
            : Gdiplus::Color(255, 0xB4, 0xBC, 0xC9);
        if (g.installedOk) {
            DrawCheckCircleIcon(gfx, stX, (float)S(308), SF(14.0f), stCol);
            stX += SF(20.0f);
        }
        float pctReserve = (g.installing || g.installedOk) ? (float)S(50) : 0.0f;
        DrawTextGdip(gfx, ff, g.statusText, SF(12.0f), Gdiplus::FontStyleRegular,
            Gdiplus::RectF(stX, (float)S(304), (float)rc.right - stX - (float)S(24) - pctReserve, (float)S(22)),
            stCol);
    }

    if (g.installing || g.installedOk) {
        int clamped = g.progressPct < 0 ? 0 : (g.progressPct > 100 ? 100 : g.progressPct);
        wchar_t pctBuf[16]{};
        swprintf_s(pctBuf, L"%d%%", clamped);
        DrawTextGdip(gfx, ff, pctBuf, SF(12.0f), Gdiplus::FontStyleRegular,
            Gdiplus::RectF((float)(rc.right - S(72)), (float)S(304), (float)S(48), (float)S(22)),
            Gdiplus::Color(255, 0x9B, 0xA3, 0xB0), Gdiplus::StringAlignmentFar, Gdiplus::StringAlignmentCenter);
    }

    Gdiplus::RectF trackR((float)S(24), (float)S(334), (float)(rc.right - S(48)), (float)S(6));
    FillRoundRect(gfx, trackR, SF(3.0f), Gdiplus::Color(255, 0x1E, 0x23, 0x2D));
    if (g.progressPct > 0) {
        int clamped = g.progressPct > 100 ? 100 : g.progressPct;
        float fillW = trackR.Width * (float)clamped / 100.0f;
        if (fillW < SF(6.0f)) fillW = SF(6.0f);
        FillRoundRect(gfx, Gdiplus::RectF(trackR.X, trackR.Y, fillW, trackR.Height), SF(3.0f),
            g.installedOk ? Gdiplus::Color(255, 0x2E, 0xB8, 0x72) : Gdiplus::Color(255, 0x0A, 0x84, 0xFF));
    }

    // 5. Unified Footer Bar (#15181E) with Quiet Interactive Author Chip
    int footerTop = S(368);
    Gdiplus::SolidBrush brFooter(Gdiplus::Color(255, 0x15, 0x18, 0x1E));
    gfx.FillRectangle(&brFooter, 0, footerTop, rc.right, rc.bottom - footerTop);
    Gdiplus::Pen fDiv(Gdiplus::Color(255, 0x23, 0x28, 0x33), 1.0f);
    gfx.DrawLine(&fDiv, 0.0f, (float)footerTop + 0.5f, (float)rc.right, (float)footerTop + 0.5f);

    g.rcAuthorCard = { S(18), S(382), rc.right - S(184), S(430) };
    if (g.hoverAuthor) {
        DrawRoundCard(gfx,
            Gdiplus::RectF((float)g.rcAuthorCard.left, (float)g.rcAuthorCard.top,
                (float)(g.rcAuthorCard.right - g.rcAuthorCard.left), (float)(g.rcAuthorCard.bottom - g.rcAuthorCard.top)),
            SF(8.0f), Gdiplus::Color(255, 0x1E, 0x23, 0x2D), Gdiplus::Color(255, 0x30, 0x38, 0x46), 1.0f);
    }

    Gdiplus::RectF avRect((float)S(26), (float)S(390), (float)S(32), (float)S(32));
    Gdiplus::Color avBorder = g.hoverAuthor
        ? Gdiplus::Color(180, 0x3B, 0x9A, 0xF5)
        : Gdiplus::Color(60, 255, 255, 255);
    DrawCircularAvatar(gfx, g.avatarImg, avRect, avBorder);

    float tx = (float)S(68);
    float nameW = MeasureTextWidthGdip(gfx, ff, g.authorName, SF(12.5f), Gdiplus::FontStyleBold);
    DrawTextGdip(gfx, ff, g.authorName, SF(12.5f), Gdiplus::FontStyleBold,
        Gdiplus::RectF(tx, (float)S(388), nameW + SF(6.0f), (float)S(18)),
        Gdiplus::Color(255, 0xF3, 0xF5, 0xF8));
    DrawTextGdip(gfx, ff, g.authorHandle, SF(11.0f), Gdiplus::FontStyleRegular,
        Gdiplus::RectF(tx + nameW + SF(6.0f), (float)S(389), (float)g.rcAuthorCard.right - (tx + nameW + SF(12.0f)), (float)S(17)),
        Gdiplus::Color(255, 0x9B, 0xA3, 0xB0));

    const std::wstring repoText = L"github.com/KSLengYu/OmniFlow";
    float repoW = MeasureTextWidthGdip(gfx, ff, repoText, SF(10.5f), Gdiplus::FontStyleRegular);
    Gdiplus::Color repoCol = g.hoverAuthor
        ? Gdiplus::Color(255, 0x60, 0xA5, 0xFA)
        : Gdiplus::Color(255, 0x7D, 0x87, 0x96);
    DrawTextGdip(gfx, ff, repoText, SF(10.5f), Gdiplus::FontStyleRegular,
        Gdiplus::RectF(tx, (float)S(407), repoW + SF(4.0f), (float)S(16)),
        repoCol);
    DrawExternalArrowIcon(gfx, tx + repoW + SF(3.0f), (float)S(410), SF(9.5f), repoCol);

    delete ff;

    BitBlt(hdc, 0, 0, rc.right, rc.bottom, memDc, 0, 0, SRCCOPY);
    SelectObject(memDc, oldBmp);
    DeleteObject(memBmp);
    DeleteDC(memDc);
    EndPaint(hwnd, &ps);
}

static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_CREATE: {
        EnableDarkTitleBar(hwnd);
        g.hwnd = hwnd;

        g.fontEdit = CreateFontW(-S(14), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, 0, 0, CLEARTYPE_NATURAL_QUALITY, 0, L"Microsoft YaHei UI");

        g.brBg = CreateSolidBrush(RGB(0x11, 0x13, 0x17));
        g.brEdit = CreateSolidBrush(RGB(0x0E, 0x10, 0x14));

        g.avatarImg = LoadImageFromResource(IDR_AVATAR_JPG, RT_RCDATA);
        HICON hIco = (HICON)LoadImageW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(IDI_APP_ICON), IMAGE_ICON, S(48), S(48), 0);
        if (hIco) {
            g.appIconImg = Gdiplus::Bitmap::FromHICON(hIco);
            SendMessageW(hwnd, WM_SETICON, ICON_BIG, (LPARAM)hIco);
            SendMessageW(hwnd, WM_SETICON, ICON_SMALL, (LPARAM)hIco);
        }

        LANGID lang = GetUserDefaultUILanguage();
        g.isEnglish = ((lang & 0x3FF) != LANG_CHINESE);
        g.dotnetReady = CheckDotNet10DesktopRuntime();

        wchar_t localApp[MAX_PATH]{};
        if (GetFileAttributesW(L"C:\\OmniFlow\\OmniFlow.exe") != INVALID_FILE_ATTRIBUTES) {
            g.installDir = L"C:\\OmniFlow";
        } else if (SHGetFolderPathW(nullptr, CSIDL_LOCAL_APPDATA, nullptr, 0, localApp) == S_OK) {
            g.installDir = std::wstring(localApp) + L"\\Programs\\OmniFlow";
        } else {
            g.installDir = L"C:\\OmniFlow";
        }

        RECT crc{};
        GetClientRect(hwnd, &crc);
        int cw = crc.right;

        // Borderless modern EDIT centered vertically inside rounded #0E1014 container (top 132, h 34)
        g.pathEdit = CreateWindowExW(0, L"EDIT", g.installDir.c_str(),
                                     WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL,
                                     S(50), S(140), cw - S(192), S(19), hwnd, (HMENU)IDC_PATH_EDIT, nullptr, nullptr);
        SendMessageW(g.pathEdit, WM_SETFONT, (WPARAM)g.fontEdit, TRUE);

        g.browseBtn = CreateWindowW(L"BUTTON", L"...", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
                                    cw - S(122), S(132), S(82), S(34), hwnd, (HMENU)IDC_BROWSE_BTN, nullptr, nullptr);

        if (!g.dotnetReady) {
            g.dotnetBtn = CreateWindowW(L"BUTTON", L"Get .NET 10", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
                                        cw - S(130), S(98), S(90), S(24), hwnd, (HMENU)IDC_DOTNET_BTN, nullptr, nullptr);
        }

        g.installBtn = CreateWindowW(L"BUTTON", L"Install", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
                                     cw - S(168), S(388), S(144), S(36), hwnd, (HMENU)IDC_INSTALL_BTN, nullptr, nullptr);

        g.statusText = T(L"\u51C6\u5907\u5C31\u7EEA", L"Ready to install.");
        RefreshUiLanguageStrings();
        CreateThread(nullptr, 0, GitHubSyncThread, nullptr, 0, nullptr);
        return 0;
    }

    case WM_DRAWITEM: {
        DrawOwnerButton((const DRAWITEMSTRUCT*)lParam);
        return TRUE;
    }

    case WM_CTLCOLOREDIT: {
        HDC hdc = (HDC)wParam;
        SetTextColor(hdc, RGB(0xF3, 0xF5, 0xF8));
        SetBkColor(hdc, RGB(0x0E, 0x10, 0x14));
        return (LRESULT)g.brEdit;
    }

    case WM_MOUSEMOVE: {
        TRACKMOUSEEVENT tme{ sizeof(tme), TME_LEAVE, hwnd, 0 };
        TrackMouseEvent(&tme);

        POINT pt{ (short)LOWORD(lParam), (short)HIWORD(lParam) };
        bool nowAuthor = PtInRect(&g.rcAuthorCard, pt) != FALSE;
        bool nowZh = PtInRect(&g.rcLangZh, pt) != FALSE;
        bool nowEn = PtInRect(&g.rcLangEn, pt) != FALSE;
        bool nowDesk = PtInRect(&g.rcChkDesktop, pt) != FALSE;
        bool nowLaunch = PtInRect(&g.rcChkLaunch, pt) != FALSE;

        if (nowAuthor != g.hoverAuthor) {
            g.hoverAuthor = nowAuthor;
            InvalidateRect(hwnd, &g.rcAuthorCard, FALSE);
        }
        if (nowZh != g.hoverLangZh || nowEn != g.hoverLangEn) {
            g.hoverLangZh = nowZh;
            g.hoverLangEn = nowEn;
            RECT rcLang{ g.rcLangZh.left - 4, g.rcLangZh.top - 4, g.rcLangEn.right + 4, g.rcLangEn.bottom + 4 };
            InvalidateRect(hwnd, &rcLang, FALSE);
        }
        if (nowDesk != g.hoverChkDesktop) {
            g.hoverChkDesktop = nowDesk;
            InvalidateRect(hwnd, &g.rcChkDesktop, FALSE);
        }
        if (nowLaunch != g.hoverChkLaunch) {
            g.hoverChkLaunch = nowLaunch;
            InvalidateRect(hwnd, &g.rcChkLaunch, FALSE);
        }
        return 0;
    }

    case WM_MOUSELEAVE: {
        if (g.hoverAuthor) {
            g.hoverAuthor = false;
            InvalidateRect(hwnd, &g.rcAuthorCard, FALSE);
        }
        if (g.hoverLangZh || g.hoverLangEn) {
            g.hoverLangZh = false;
            g.hoverLangEn = false;
            RECT rcLang{ g.rcLangZh.left - 4, g.rcLangZh.top - 4, g.rcLangEn.right + 4, g.rcLangEn.bottom + 4 };
            InvalidateRect(hwnd, &rcLang, FALSE);
        }
        if (g.hoverChkDesktop) {
            g.hoverChkDesktop = false;
            InvalidateRect(hwnd, &g.rcChkDesktop, FALSE);
        }
        if (g.hoverChkLaunch) {
            g.hoverChkLaunch = false;
            InvalidateRect(hwnd, &g.rcChkLaunch, FALSE);
        }
        if (g.hoverBtnId != 0) {
            int prev = g.hoverBtnId;
            g.hoverBtnId = 0;
            if (prev == IDC_INSTALL_BTN) InvalidateRect(g.installBtn, nullptr, FALSE);
            else if (prev == IDC_BROWSE_BTN) InvalidateRect(g.browseBtn, nullptr, FALSE);
            else if (prev == IDC_DOTNET_BTN && g.dotnetBtn) InvalidateRect(g.dotnetBtn, nullptr, FALSE);
        }
        return 0;
    }

    case WM_SETCURSOR: {
        HWND target = (HWND)wParam;
        int prevHover = g.hoverBtnId;
        if (target == g.installBtn) g.hoverBtnId = IDC_INSTALL_BTN;
        else if (target == g.browseBtn) g.hoverBtnId = IDC_BROWSE_BTN;
        else if (target == g.dotnetBtn && g.dotnetBtn != nullptr) g.hoverBtnId = IDC_DOTNET_BTN;
        else g.hoverBtnId = 0;

        if (prevHover != g.hoverBtnId) {
            if (prevHover == IDC_INSTALL_BTN) InvalidateRect(g.installBtn, nullptr, FALSE);
            else if (prevHover == IDC_BROWSE_BTN) InvalidateRect(g.browseBtn, nullptr, FALSE);
            else if (prevHover == IDC_DOTNET_BTN && g.dotnetBtn) InvalidateRect(g.dotnetBtn, nullptr, FALSE);
            if (g.hoverBtnId == IDC_INSTALL_BTN) InvalidateRect(g.installBtn, nullptr, FALSE);
            else if (g.hoverBtnId == IDC_BROWSE_BTN) InvalidateRect(g.browseBtn, nullptr, FALSE);
            else if (g.hoverBtnId == IDC_DOTNET_BTN && g.dotnetBtn) InvalidateRect(g.dotnetBtn, nullptr, FALSE);
        }

        if (target == hwnd && LOWORD(lParam) == HTCLIENT) {
            POINT pt{};
            GetCursorPos(&pt);
            ScreenToClient(hwnd, &pt);
            bool overChkDesk = !g.installing && !g.installedOk && PtInRect(&g.rcChkDesktop, pt);
            bool overChkLaunch = !g.installedOk && PtInRect(&g.rcChkLaunch, pt);
            if (PtInRect(&g.rcAuthorCard, pt) || PtInRect(&g.rcLangZh, pt) || PtInRect(&g.rcLangEn, pt) ||
                overChkDesk || overChkLaunch) {
                SetCursor(LoadCursorW(nullptr, IDC_HAND));
                return TRUE;
            }
        }
        break;
    }

    case WM_LBUTTONDOWN: {
        POINT pt{ (short)LOWORD(lParam), (short)HIWORD(lParam) };
        if (PtInRect(&g.rcLangZh, pt)) {
            g.isEnglish = false;
            if (!g.installing && !g.installedOk)
                g.statusText = T(L"\u51C6\u5907\u5C31\u7EEA", L"Ready to install.");
            RefreshUiLanguageStrings();
            return 0;
        }
        if (PtInRect(&g.rcLangEn, pt)) {
            g.isEnglish = true;
            if (!g.installing && !g.installedOk)
                g.statusText = T(L"\u51C6\u5907\u5C31\u7EEA", L"Ready to install.");
            RefreshUiLanguageStrings();
            return 0;
        }
        if (PtInRect(&g.rcAuthorCard, pt)) {
            ShellExecuteW(hwnd, L"open", GITHUB_URL, nullptr, nullptr, SW_SHOWNORMAL);
            return 0;
        }
        if (!g.installing && !g.installedOk && PtInRect(&g.rcChkDesktop, pt)) {
            g.createDesktopShortcut = !g.createDesktopShortcut;
            InvalidateRect(hwnd, &g.rcChkDesktop, FALSE);
            return 0;
        }
        if (!g.installedOk && PtInRect(&g.rcChkLaunch, pt)) {
            g.launchOnExit = !g.launchOnExit;
            InvalidateRect(hwnd, &g.rcChkLaunch, FALSE);
            return 0;
        }
        break;
    }

    case WM_COMMAND: {
        int id = LOWORD(wParam);
        int notify = HIWORD(wParam);
        if (id == IDC_PATH_EDIT) {
            if (notify == EN_SETFOCUS || notify == EN_KILLFOCUS) {
                g.pathFocused = (notify == EN_SETFOCUS);
                RECT rcIn{ S(38), S(130), 2000, S(168) };
                InvalidateRect(hwnd, &rcIn, FALSE);
            }
            return 0;
        }
        if (id == IDC_BROWSE_BTN && !g.installing) {
            BROWSEINFOW bi{};
            bi.hwndOwner = hwnd;
            std::wstring prompt = T(L"\u9009\u62E9 OmniFlow \u5B89\u88C5\u76EE\u5F55", L"Select OmniFlow Install Folder");
            bi.lpszTitle = prompt.c_str();
            bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
            LPITEMIDLIST pidl = SHBrowseForFolderW(&bi);
            if (pidl) {
                wchar_t chosen[MAX_PATH]{};
                if (SHGetPathFromIDListW(pidl, chosen)) {
                    std::wstring p = chosen;
                    if (p.size() > 3 && p.rfind(L"OmniFlow") == std::wstring::npos) {
                        p += L"\\OmniFlow";
                    }
                    SetWindowTextW(g.pathEdit, p.c_str());
                }
                CoTaskMemFree(pidl);
            }
        } else if (id == IDC_DOTNET_BTN) {
            ShellExecuteW(hwnd, L"open", DOTNET10_DL_URL, nullptr, nullptr, SW_SHOWNORMAL);
        } else if (id == IDC_INSTALL_BTN) {
            if (g.installedOk) {
                if (g.launchOnExit) {
                    std::wstring exe = g.installDir + L"\\OmniFlow.exe";
                    ShellExecuteW(nullptr, L"open", exe.c_str(), nullptr, g.installDir.c_str(), SW_SHOWNORMAL);
                }
                DestroyWindow(hwnd);
                return 0;
            }
            if (!g.installing) {
                wchar_t buf[MAX_PATH]{};
                GetWindowTextW(g.pathEdit, buf, MAX_PATH);
                std::wstring safeDir;
                if (!IsSafeInstallDirectory(buf, safeDir)) {
                    MessageBoxW(hwnd,
                        T(L"\u8BF7\u9009\u62E9\u4E13\u7528\u5B50\u76EE\u5F55\u4F5C\u4E3A\u5B89\u88C5\u8DEF\u5F84\uFF08\u4E0D\u80FD\u4E3A\u78C1\u76D8\u6839\u76EE\u5F55\u3001\u7CFB\u7EDF\u76EE\u5F55\u3001\u684C\u9762\u6216\u7B26\u53F7\u94FE\u63A5\uFF09\u3002",
                          L"Please select a dedicated subfolder as the install path (drive roots, system folders, Desktop, and reparse points are not allowed).").c_str(),
                        L"OmniFlow", MB_OK | MB_ICONWARNING);
                    return 0;
                }
                SetWindowTextW(g.pathEdit, safeDir.c_str());
                g.installDir = safeDir;
                g.installing = true;
                g.progressPct = 5;
                EnableWindow(g.pathEdit, FALSE);
                EnableWindow(g.browseBtn, FALSE);
                EnableWindow(g.installBtn, FALSE);
                g.statusText = T(L"\u6B63\u5728\u89E3\u538B\u5E76\u5199\u5165\u6587\u4EF6...", L"Extracting and installing files...");
                RefreshUiLanguageStrings();
                CreateThread(nullptr, 0, InstallWorkerThread, new std::wstring(g.installDir), 0, nullptr);
            }
        }
        return 0;
    }

    case WM_GITHUB_SYNCED: {
        auto* p = (std::wstring*)lParam;
        if (p && !p->empty()) g.authorName = *p;
        delete p;
        InvalidateRect(hwnd, &g.rcAuthorCard, FALSE);
        return 0;
    }

    case WM_GITHUB_AVATAR_SYNCED: {
        auto* newBmp = (Gdiplus::Bitmap*)lParam;
        if (newBmp) {
            delete g.avatarImg;
            g.avatarImg = newBmp;
            InvalidateRect(hwnd, &g.rcAuthorCard, FALSE);
        }
        return 0;
    }

    case WM_INSTALL_PROGRESS: {
        g.progressPct = (int)wParam;
        RECT rcProg{ S(24), S(302), 2000, S(346) };
        InvalidateRect(hwnd, &rcProg, FALSE);
        return 0;
    }

    case WM_INSTALL_DONE: {
        g.installing = false;
        if (wParam == 1) {
            g.installedOk = true;
            g.progressPct = 100;
            g.statusText = T(L"\u5B89\u88C5\u5B8C\u6210\u3002", L"Installation complete.");
            EnableWindow(g.installBtn, TRUE);
        } else {
            auto* err = (std::wstring*)lParam;
            g.statusText = err ? *err : L"Install failed";
            delete err;
            EnableWindow(g.pathEdit, TRUE);
            EnableWindow(g.browseBtn, TRUE);
            EnableWindow(g.installBtn, TRUE);
        }
        RefreshUiLanguageStrings();
        return 0;
    }

    case WM_PAINT:
        PaintWindow(hwnd);
        return 0;

    case WM_DESTROY:
        if (g.avatarImg) delete g.avatarImg;
        if (g.appIconImg) delete g.appIconImg;
        DeleteObject(g.fontEdit);
        DeleteObject(g.brBg);
        DeleteObject(g.brEdit);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

static int PerformUninstall(const std::wstring& rawTargetDir) {
    std::wstring targetDir;
    if (!IsSafeInstallDirectory(rawTargetDir, targetDir)) {
        MessageBoxW(nullptr, L"Refusing to uninstall from an unsafe directory.", L"OmniFlow Uninstall", MB_OK | MB_ICONERROR);
        return 1;
    }

    StopUsbProcessesGracefully();
    RemoveFirewallRules();

    wchar_t desk[MAX_PATH]{}, sm[MAX_PATH]{};
    if (SHGetFolderPathW(nullptr, CSIDL_DESKTOPDIRECTORY, nullptr, 0, desk) == S_OK)
        DeleteFileW((std::wstring(desk) + L"\\OmniFlow.lnk").c_str());
    if (SHGetFolderPathW(nullptr, CSIDL_PROGRAMS, nullptr, 0, sm) == S_OK) {
        std::wstring smDir = std::wstring(sm) + L"\\OmniFlow";
        DeleteFileW((smDir + L"\\OmniFlow.lnk").c_str());
        DeleteFileW((smDir + L"\\Uninstall OmniFlow.lnk").c_str());
        RemoveDirectoryW(smDir.c_str());
    }

    RegDeleteKeyW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\OmniFlow");

    const wchar_t* files[] = {
        L"OmniFlow.exe", L"OmniFlow.dll", L"OmniFlow.deps.json",
        L"OmniFlow.runtimeconfig.json", L"omniflow-usb.exe",
        L"omniflow-restore.exe", L"wintun.dll",
        L"LICENSE", L"THIRD_PARTY_NOTICES.md"
    };
    for (const auto* f : files)
        DeleteFileW((targetDir + L"\\" + f).c_str());

    DeleteDirectoryRecursiveSafe(targetDir + L"\\drv_cache");
    wchar_t progData[MAX_PATH]{};
    if (SHGetFolderPathW(nullptr, CSIDL_COMMON_APPDATA, nullptr, 0, progData) == S_OK) {
        DeleteDirectoryRecursiveSafe(std::wstring(progData) + L"\\OmniFlow\\drv_cache");
        RemoveDirectoryW((std::wstring(progData) + L"\\OmniFlow").c_str());
    }

    wchar_t sysDir[MAX_PATH]{};
    wchar_t selfPath[MAX_PATH]{};
    GetModuleFileNameW(nullptr, selfPath, MAX_PATH);
    if (GetSystemDirectoryW(sysDir, MAX_PATH) > 0) {
        std::wstring cmdExe = std::wstring(sysDir) + L"\\cmd.exe";
        std::wstring cmdLine = L"\"" + cmdExe + L"\" /c ping -n 2 127.0.0.1 >nul & del /f /q \"" + std::wstring(selfPath) + L"\" & rmdir /q \"" + targetDir + L"\"";
        std::vector<wchar_t> cmdBuf(cmdLine.begin(), cmdLine.end());
        cmdBuf.push_back(L'\0');
        STARTUPINFOW si{};
        PROCESS_INFORMATION pi{};
        si.cb = sizeof(si);
        si.dwFlags = STARTF_USESHOWWINDOW;
        si.wShowWindow = SW_HIDE;
        if (CreateProcessW(cmdExe.c_str(), cmdBuf.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, sysDir, &si, &pi)) {
            CloseHandle(pi.hProcess);
            CloseHandle(pi.hThread);
        }
    }

    MessageBoxW(nullptr, L"OmniFlow has been uninstalled.", L"OmniFlow Uninstall", MB_OK | MB_ICONINFORMATION);
    return 0;
}

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE, PWSTR lpCmdLine, int) {
    if (HMODULE hUser = GetModuleHandleW(L"user32.dll")) {
        typedef BOOL(WINAPI* PFN_DpiCtx)(HANDLE);
        if (auto fn = (PFN_DpiCtx)GetProcAddress(hUser, "SetProcessDpiAwarenessContext")) {
            fn((HANDLE)(INT_PTR)-4); // DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2
        }
    }

    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (argv) {
        if (argc >= 3 && wcscmp(argv[1], L"--uninstall") == 0) {
            std::wstring dir = argv[2];
            LocalFree(argv);
            return PerformUninstall(dir);
        }
        if (argc >= 3 && wcscmp(argv[1], L"--extract") == 0) {
            std::wstring dir = argv[2];
            LocalFree(argv);
            EnsureDirectoryRecursive(dir);
            return ExtractCabToDir(dir, false) ? 0 : 2;
        }
        LocalFree(argv);
    }

    HDC screenDc = GetDC(nullptr);
    if (screenDc) {
        g.dpi = GetDeviceCaps(screenDc, LOGPIXELSX);
        if (g.dpi < 96) g.dpi = 96;
        ReleaseDC(nullptr, screenDc);
    }

    INITCOMMONCONTROLSEX icc{ sizeof(icc), ICC_STANDARD_CLASSES };
    InitCommonControlsEx(&icc);
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    Gdiplus::GdiplusStartupInput gdiIn;
    ULONG_PTR gdiTok = 0;
    Gdiplus::GdiplusStartup(&gdiTok, &gdiIn, nullptr);

    WNDCLASSEXW wc{ sizeof(wc) };
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = L"OmniFlowSetupWndClass";
    wc.hIcon = LoadIconW(hInst, MAKEINTRESOURCEW(IDI_APP_ICON));
    RegisterClassExW(&wc);

    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    RECT wr{ 0, 0, S(564), S(444) };
    AdjustWindowRectEx(&wr, style, FALSE, 0);
    int w = wr.right - wr.left;
    int h = wr.bottom - wr.top;
    int sw = GetSystemMetrics(SM_CXSCREEN), sh = GetSystemMetrics(SM_CYSCREEN);
    HWND hwnd = CreateWindowExW(
        0, wc.lpszClassName, L"OmniFlow Installer",
        style,
        (sw - w) / 2, (sh - h) / 2, w, h,
        nullptr, nullptr, hInst, nullptr);

    ShowWindow(hwnd, SW_SHOW);
    UpdateWindow(hwnd);

    MSG m{};
    while (GetMessageW(&m, nullptr, 0, 0)) {
        if (m.message == WM_KEYDOWN) {
            if (m.wParam == VK_RETURN && !g.installing && IsWindowEnabled(g.installBtn)) {
                SendMessageW(hwnd, WM_COMMAND, MAKEWPARAM(IDC_INSTALL_BTN, BN_CLICKED), (LPARAM)g.installBtn);
                continue;
            }
            if (m.wParam == VK_ESCAPE && !g.installing) {
                DestroyWindow(hwnd);
                continue;
            }
        }
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }

    Gdiplus::GdiplusShutdown(gdiTok);
    CoUninitialize();
    return 0;
}
