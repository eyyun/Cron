// Cron - Canlı Enjektör / Aktif Edici (MIT Lisansı)
// Oyun zaten açıkken (larp, VIctory, darner, foxhound) yeniden başlatmadan ViceHook.dll + Cron.asi yükler.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <tlhelp32.h>

#include <cstdio>
#include <cwchar>
#include <cwctype>
#include <string>
#include <vector>

namespace {

std::wstring lowerW(std::wstring s) {
    for (wchar_t& c : s) c = towlower(c);
    return s;
}

bool startsWith(const std::wstring& s, const wchar_t* prefix) {
    size_t n = wcslen(prefix);
    return s.size() >= n && _wcsnicmp(s.c_str(), prefix, n) == 0;
}

bool isSupportedHost(const std::wstring& exeName) {
    std::wstring n = lowerW(exeName);
    if (n.size() < 4 || n.substr(n.size() - 4) != L".exe") return false;
    return startsWith(n, L"larp") || startsWith(n, L"victory") || startsWith(n, L"darner") ||
           startsWith(n, L"foxhound") || startsWith(n, L"oceandrive");
}

bool findGameProcess(DWORD* outPid, std::wstring* outName) {
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return false;
    PROCESSENTRY32W pe{};
    pe.dwSize = sizeof(pe);
    bool found = false;
    if (Process32FirstW(snap, &pe)) {
        do {
            if (pe.th32ProcessID == GetCurrentProcessId()) continue;
            if (isSupportedHost(pe.szExeFile)) {
                *outPid = pe.th32ProcessID;
                *outName = pe.szExeFile;
                found = true;
                break;
            }
        } while (Process32NextW(snap, &pe));
    }
    CloseHandle(snap);
    return found;
}

bool moduleLoaded(DWORD pid, const wchar_t* modName) {
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, pid);
    if (snap == INVALID_HANDLE_VALUE) return false;
    MODULEENTRY32W me{};
    me.dwSize = sizeof(me);
    bool found = false;
    if (Module32FirstW(snap, &me)) {
        do {
            if (_wcsicmp(me.szModule, modName) == 0) {
                found = true;
                break;
            }
        } while (Module32NextW(snap, &me));
    }
    CloseHandle(snap);
    return found;
}

bool fileExists(const std::wstring& path) {
    DWORD a = GetFileAttributesW(path.c_str());
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

std::wstring exeDir() {
    wchar_t buf[MAX_PATH] = {};
    DWORD n = GetModuleFileNameW(nullptr, buf, MAX_PATH);
    std::wstring s(buf, n);
    size_t p = s.find_last_of(L"\\/");
    return p == std::wstring::npos ? L".\\" : s.substr(0, p + 1);
}

std::wstring fullPath(const std::wstring& rel) {
    wchar_t buf[MAX_PATH] = {};
    DWORD n = GetFullPathNameW(rel.c_str(), MAX_PATH, buf, nullptr);
    return n ? std::wstring(buf, n) : rel;
}

bool injectDll(DWORD pid, const std::wstring& dllPath, DWORD* errOut) {
    HANDLE proc = OpenProcess(PROCESS_CREATE_THREAD | PROCESS_QUERY_INFORMATION |
                              PROCESS_VM_OPERATION | PROCESS_VM_WRITE | PROCESS_VM_READ,
                              FALSE, pid);
    if (!proc) {
        *errOut = GetLastError();
        return false;
    }

    const SIZE_T bytes = (dllPath.size() + 1) * sizeof(wchar_t);
    void* remote = VirtualAllocEx(proc, nullptr, bytes, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!remote) {
        *errOut = GetLastError();
        CloseHandle(proc);
        return false;
    }

    if (!WriteProcessMemory(proc, remote, dllPath.c_str(), bytes, nullptr)) {
        *errOut = GetLastError();
        VirtualFreeEx(proc, remote, 0, MEM_RELEASE);
        CloseHandle(proc);
        return false;
    }

    HMODULE k32 = GetModuleHandleW(L"kernel32.dll");
    auto loadLib = reinterpret_cast<LPTHREAD_START_ROUTINE>(GetProcAddress(k32, "LoadLibraryW"));
    HANDLE thread = CreateRemoteThread(proc, nullptr, 0, loadLib, remote, 0, nullptr);
    if (!thread) {
        *errOut = GetLastError();
        VirtualFreeEx(proc, remote, 0, MEM_RELEASE);
        CloseHandle(proc);
        return false;
    }

    WaitForSingleObject(thread, 15000);
    DWORD exitCode = 0;
    GetExitCodeThread(thread, &exitCode);
    CloseHandle(thread);
    VirtualFreeEx(proc, remote, 0, MEM_RELEASE);
    CloseHandle(proc);

    if (exitCode == 0 && !moduleLoaded(pid, L"ViceHook.dll")) {
        *errOut = ERROR_MOD_NOT_FOUND;
        return false;
    }
    *errOut = 0;
    return true;
}

const char* menuKeyFor(const std::wstring& exeName) {
    if (startsWith(exeName, L"larp")) return "F5";
    if (startsWith(exeName, L"darner")) return "F6";
    return "F7";
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleCP(CP_UTF8);

    bool waitMode = true;
    std::wstring dllPath;
    for (int i = 1; i < argc; ++i) {
        if (_wcsicmp(argv[i], L"--once") == 0) waitMode = false;
        else if (dllPath.empty()) dllPath = fullPath(argv[i]);
    }

    const std::wstring base = exeDir();
    if (dllPath.empty()) {
        std::wstring candidates[] = {
            base + L"mods\\ViceHook.dll",
            base + L"ViceHook.dll",
            base + L"..\\mods\\ViceHook.dll",
        };
        for (const auto& c : candidates) {
            if (fileExists(c)) {
                dllPath = fullPath(c);
                break;
            }
        }
    }

    printf("\n");
    printf("  ================================================\n");
    printf("   CRON v1.0.0 - Canli Mod Menu Aktif Edici (TR)\n");
    printf("  ================================================\n\n");

    if (dllPath.empty() || !fileExists(dllPath)) {
        printf("  [HATA] mods\\ViceHook.dll bulunamadi!\n");
        printf("  Bu araci zip'in ciktigi ana klasorden calistir (yaninda mods\\ klasoru olmali).\n\n");
        return 1;
    }

    // Cron.asi dosyasinin ViceHook.dll yaninda oldugunu dogrula
    size_t slash = dllPath.find_last_of(L"\\/");
    std::wstring modsDir = slash == std::wstring::npos ? L"" : dllPath.substr(0, slash + 1);
    if (!fileExists(modsDir + L"Cron.asi")) {
        printf("  [HATA] %lsCron.asi bulunamadi!\n", modsDir.c_str());
        printf("  mods\\ klasorunde hem ViceHook.dll hem Cron.asi ve Cron\\ klasoru olmali.\n\n");
        return 1;
    }

    DWORD pid = 0;
    std::wstring procName;
    if (!findGameProcess(&pid, &procName)) {
        if (!waitMode) {
            printf("  [UYARI] Acik oyun bulunamadi (larp / VIctory / darner / foxhound).\n");
            printf("  Once oyunu ac, sonra Cron-AktifEt.cmd dosyasini tekrar calistir.\n\n");
            return 2;
        }
        printf("  [BEKLENIYOR] Acik oyun araniyor (larp / VIctory / darner / foxhound)...\n");
        printf("  Simdi oyunu acabilirsin - otomatik algilanip aktif edilecek (iptal: Ctrl+C).\n");
        while (!findGameProcess(&pid, &procName)) {
            Sleep(1000);
        }
        // Oyun penceresi ve modulleri ayaga kalksin diye kisa bekleme
        printf("  [BULUNDU] %ls (PID %lu) algilandi, 3 saniye bekleniyor...\n", procName.c_str(), pid);
        Sleep(3000);
    } else {
        printf("  [BULUNDU] Calisan oyun: %ls (PID %lu)\n", procName.c_str(), pid);
    }

    if (moduleLoaded(pid, L"ViceHook.dll")) {
        printf("\n  [BILGI] Cron / ViceHook bu oyunda ZATEN aktif!\n");
        printf("  Oyun penceresine donup %s tusuna bas (Gamepad: RB + Sol Ok).\n", menuKeyFor(procName));
        printf("  Eklentiyi canli yenilemek icin oyun icinde Insert tusuna basabilirsin.\n\n");
        return 0;
    }

    printf("  [YUKLENIYOR] %ls -> %ls...\n", dllPath.c_str(), procName.c_str());
    DWORD err = 0;
    if (!injectDll(pid, dllPath, &err)) {
        printf("\n  [HATA] Oyuna baglanilamadi (Windows hata kodu: %lu).\n", err);
        if (err == ERROR_ACCESS_DENIED) {
            printf("  Oyun Yonetici olarak calisiyorsa Cron-AktifEt.cmd'ye sag tiklayip\n");
            printf("  'Yonetici olarak calistir' secenegini kullan.\n");
        }
        printf("\n");
        return 3;
    }

    printf("\n  ================================================\n");
    printf("   [BASARILI] CRON OYUNDA CANLI AKTIF EDILDI!\n");
    printf("  ================================================\n");
    printf("   Menuyu Ac / Kapat : %s  (Gamepad: RB + Sol Ok)\n", menuKeyFor(procName));
    printf("   Noclip (Ucma)     : F11\n");
    printf("   Temiz Kayit Modu  : F8\n");
    printf("   Canli Yenileme    : Insert\n");
    printf("  ------------------------------------------------\n");
    printf("   Not: Oyun yeni aciliyorsa menunun gelmesi 5-15 sn\n");
    printf("   surebilir; sag ustte 'Cron v1.0.0 hazir' yazar.\n\n");
    return 0;
}
