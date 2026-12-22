// main.cpp - BnnyBoot: map the shield, deploy the winmm preload, start GTA V Enhanced.
// Console app. Self-elevates. Does not cloak the device: the in-game proxy must
// still be able to open \Device\BnnyShieldC5F2 after launch.
#include <windows.h>
#include <winsvc.h>
#include <tlhelp32.h>
#include <shellapi.h>

#include <string>
#include <vector>
#include <cstdio>
#include <cstdint>
#include <cwchar>
#include <cstring>

#include <kdmapper.hpp>
#include <intel_driver.hpp>
#include <utils.hpp>

#include "shared.h"

#ifndef NT_SUCCESS
#define NT_SUCCESS(Status) (((NTSTATUS)(Status)) >= 0)
#endif

namespace
{
    constexpr wchar_t kSteamUrl[] = L"steam://rungameid/3240220";
    constexpr wchar_t kGameFolder[] = L"Grand Theft Auto V Enhanced";

    struct Options
    {
        std::wstring driver;
        std::wstring proxy;
        std::wstring menu;
        std::wstring game;
        bool launch = true;
        bool uninstall = false;
        bool noElevate = false;
        bool noPause = false;
        bool keepDriver = false;
        bool doctor = false;
        bool noShield = false;
        bool help = false;
    };

    void Usage()
    {
        wprintf(L"BnnyBoot - shield map + winmm preload + GTA V Enhanced launch\n"
                L"\n"
                L"  BnnyBoot.exe [options]\n"
                L"\n"
                L"  --driver <path>   shield image (default: be_shield.sys next to this exe)\n"
                L"  --proxy <path>    winmm proxy (default: winmm.dll next to this exe)\n"
                L"  --dll <path>      menu module (default: YimMenuV2.dll next to this exe)\n"
                L"  --game <dir>      GTA V Enhanced folder (default: standard Steam library)\n"
                L"  --no-launch       deploy only, do not start Steam\n"
                L"  --no-elevate      do not relaunch elevated (mapping will fail)\n"
                L"  --no-pause        do not wait for Enter when double-clicked\n"
                L"  --keep-driver     fail instead of mapping when the device is offline\n"
                L"  --doctor          print the machine preflight and the shield's stage log, then exit\n"
                L"  --no-shield       skip the map and load the menu unprotected (blocklist/HVCI on)\n"
                L"  --uninstall       remove the deployed proxy/menu files\n"
                L"  --help            this text\n");
    }

    std::wstring ExeDirectory()
    {
        wchar_t path[MAX_PATH * 2] = {};
        const DWORD length = GetModuleFileNameW(nullptr, path, MAX_PATH * 2);
        if (length == 0)
            return L".";
        std::wstring full(path, length);
        const size_t slash = full.find_last_of(L"\\/");
        return slash == std::wstring::npos ? L"." : full.substr(0, slash);
    }

    std::wstring Join(const std::wstring& a, const std::wstring& b)
    {
        if (a.empty())
            return b;
        if (a.back() == L'\\' || a.back() == L'/')
            return a + b;
        return a + L"\\" + b;
    }

    bool FileExists(const std::wstring& path)
    {
        const DWORD attr = GetFileAttributesW(path.c_str());
        return attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY) == 0;
    }

    ULONGLONG FileSize(const std::wstring& path)
    {
        WIN32_FILE_ATTRIBUTE_DATA data{};
        if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &data))
            return 0;
        return (static_cast<ULONGLONG>(data.nFileSizeHigh) << 32) | data.nFileSizeLow;
    }

    std::wstring SystemDirectory()
    {
        wchar_t path[MAX_PATH] = {};
        const UINT length = GetSystemDirectoryW(path, MAX_PATH);
        return length > 0 && length < MAX_PATH ? std::wstring(path, length) : L"C:\\Windows\\System32";
    }

    bool IsElevated()
    {
        HANDLE token = nullptr;
        if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token))
            return false;

        TOKEN_ELEVATION elevation{};
        DWORD size = sizeof(elevation);
        const BOOL ok = GetTokenInformation(token, TokenElevation, &elevation, sizeof(elevation), &size);
        CloseHandle(token);
        return ok != FALSE && elevation.TokenIsElevated != 0;
    }

    bool RelaunchElevated(int argc, wchar_t** argv)
    {
        wchar_t exe[MAX_PATH * 2] = {};
        if (GetModuleFileNameW(nullptr, exe, MAX_PATH * 2) == 0)
            return false;

        std::wstring arguments;
        for (int i = 1; i < argc; i++)
        {
            arguments += L" \"";
            arguments += argv[i];
            arguments += L"\"";
        }

        SHELLEXECUTEINFOW info{};
        info.cbSize = sizeof(info);
        info.fMask = SEE_MASK_NOCLOSEPROCESS;
        info.lpVerb = L"runas";
        info.lpFile = exe;
        info.lpParameters = arguments.empty() ? nullptr : arguments.c_str();
        info.nShow = SW_SHOWNORMAL;

        if (!ShellExecuteExW(&info))
            return false;

        if (info.hProcess != nullptr)
            CloseHandle(info.hProcess);
        return true;
    }

    bool Parse(int argc, wchar_t** argv, Options& options)
    {
        for (int i = 1; i < argc; i++)
        {
            const std::wstring arg = argv[i];

            auto take = [&](std::wstring& target) {
                if (i + 1 >= argc)
                    return false;
                target = argv[++i];
                return true;
            };

            if (arg == L"--help" || arg == L"-h")
                options.help = true;
            else if (arg == L"--uninstall")
                options.uninstall = true;
            else if (arg == L"--no-launch")
                options.launch = false;
            else if (arg == L"--no-elevate")
                options.noElevate = true;
            else if (arg == L"--no-pause")
                options.noPause = true;
            else if (arg == L"--keep-driver")
                options.keepDriver = true;
            else if (arg == L"--doctor")
                options.doctor = true;
            else if (arg == L"--no-shield")
                options.noShield = true;
            else if (arg == L"--driver")
            {
                if (!take(options.driver))
                    return false;
            }
            else if (arg == L"--proxy")
            {
                if (!take(options.proxy))
                    return false;
            }
            else if (arg == L"--dll")
            {
                if (!take(options.menu))
                    return false;
            }
            else if (arg == L"--game")
            {
                if (!take(options.game))
                    return false;
            }
            else
            {
                wprintf(L"[-] unknown argument: %s\n", arg.c_str());
                return false;
            }
        }
        return true;
    }

    DWORD FindGameProcess(std::wstring& name)
    {
        HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
        if (snapshot == INVALID_HANDLE_VALUE)
            return 0;

        PROCESSENTRY32W entry{};
        entry.dwSize = sizeof(entry);

        DWORD enhanced = 0;
        DWORD legacy = 0;

        if (Process32FirstW(snapshot, &entry))
        {
            do
            {
                if (_wcsicmp(entry.szExeFile, L"GTA5_Enhanced.exe") == 0 && enhanced == 0)
                    enhanced = entry.th32ProcessID;
                else if (_wcsicmp(entry.szExeFile, L"GTA5.exe") == 0 && legacy == 0)
                    legacy = entry.th32ProcessID;
            } while (Process32NextW(snapshot, &entry));
        }

        CloseHandle(snapshot);

        if (enhanced != 0)
        {
            name = L"GTA5_Enhanced.exe";
            return enhanced;
        }
        if (legacy != 0)
        {
            name = L"GTA5.exe";
            return legacy;
        }

        name.clear();
        return 0;
    }

    bool ServiceRunning(const wchar_t* serviceName)
    {
        SC_HANDLE manager = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT);
        if (manager == nullptr)
            return false;

        SC_HANDLE service = OpenServiceW(manager, serviceName, SERVICE_QUERY_STATUS);
        bool running = false;

        if (service != nullptr)
        {
            SERVICE_STATUS status{};
            if (QueryServiceStatus(service, &status))
                running = status.dwCurrentState == SERVICE_RUNNING;
            CloseServiceHandle(service);
        }

        CloseServiceHandle(manager);
        return running;
    }

    // ------------------------------------------------------------- preflight --
    // Every value here is a machine property, not a loader property. A map that
    // works on the build machine and fails on a customer's box fails on one of
    // these reads; print them before the map so the failure names itself.

    bool ShieldOnline(MC_PING& ping);

    bool RegDword(HKEY root, const wchar_t* subkey, const wchar_t* name, DWORD& out)
    {
        HKEY key = nullptr;
        if (RegOpenKeyExW(root, subkey, 0, KEY_QUERY_VALUE, &key) != ERROR_SUCCESS)
            return false;

        DWORD type = 0;
        DWORD size = sizeof(DWORD);
        DWORD value = 0;
        const LSTATUS status = RegQueryValueExW(key, name, nullptr, &type,
                                                reinterpret_cast<LPBYTE>(&value), &size);
        RegCloseKey(key);

        if (status != ERROR_SUCCESS || type != REG_DWORD)
            return false;

        out = value;
        return true;
    }

    struct RtlOsVersionInfo
    {
        ULONG Size;
        ULONG Major;
        ULONG Minor;
        ULONG Build;
        ULONG Platform;
        wchar_t ServicePack[128];
    };

    DWORD WindowsBuild()
    {
        const HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
        if (ntdll == nullptr)
            return 0;

        using RtlGetVersionFn = LONG(WINAPI*)(RtlOsVersionInfo*);
        const auto fn = reinterpret_cast<RtlGetVersionFn>(GetProcAddress(ntdll, "RtlGetVersion"));
        if (fn == nullptr)
            return 0;

        RtlOsVersionInfo info{};
        info.Size = sizeof(info);
        return fn(&info) == 0 ? info.Build : 0;
    }

    std::wstring TrimmedGamePath(const std::wstring& path)
    {
        return path.empty() ? std::wstring(L"(not found)") : path;
    }

    void Doctor(const std::wstring& game, bool verbose)
    {
        wprintf(L"[*] machine preflight\n");

        const DWORD build = WindowsBuild();
        wprintf(L"    windows build      : %lu%s\n", static_cast<unsigned long>(build),
                build == 0 ? L" (read failed)" : L"");
        if (build != 0 && (build < 26100 || build > 26399))
            wprintf(L"    [!] shield offsets are pinned to 26100-26399. The map and PING "
                    L"still work; the selftest names the fields that miss and the hide "
                    L"path reads the PEB through PsGetProcessPeb, which is build-free.\n");

        DWORD value = 0;
        if (RegDword(HKEY_LOCAL_MACHINE, L"SYSTEM\\CurrentControlSet\\Control\\SecureBoot\\State",
                     L"UEFISecureBootEnabled", value))
            wprintf(L"    secure boot        : %s\n", value ? L"on" : L"off");
        else
            wprintf(L"    secure boot        : key absent (legacy boot or read denied)\n");

        if (RegDword(HKEY_LOCAL_MACHINE,
                     L"SYSTEM\\CurrentControlSet\\Control\\DeviceGuard\\Scenarios\\HypervisorEnforcedCodeIntegrity",
                     L"Enabled", value))
        {
            wprintf(L"    memory integrity   : %s\n", value ? L"on" : L"off");
            if (value)
                wprintf(L"    [!] HVCI refuses the kdmapper provider. Windows Security > "
                        L"Device security > Core isolation > Memory integrity = off, reboot.\n");
        }
        else
        {
            wprintf(L"    memory integrity   : key absent (off or policy-managed)\n");
        }

        if (RegDword(HKEY_LOCAL_MACHINE, L"SYSTEM\\CurrentControlSet\\Control\\CI\\Config",
                     L"VulnerableDriverBlocklistEnable", value))
        {
            wprintf(L"    driver blocklist   : %s\n", value ? L"on" : L"off");
            if (value)
                wprintf(L"    [!] the blocklist refuses iqvw64e.sys. Set "
                        L"HKLM\\SYSTEM\\CurrentControlSet\\Control\\CI\\Config\\"
                        L"VulnerableDriverBlocklistEnable = 0 and reboot.\n");
        }
        else
        {
            wprintf(L"    driver blocklist   : default (on for 22H2 and later)\n");
        }

        wprintf(L"    BEService          : %s\n", ServiceRunning(L"BEService") ? L"running" : L"stopped");
        wprintf(L"    game folder        : %s\n", TrimmedGamePath(game).c_str());

        MC_PING ping{};
        if (ShieldOnline(ping))
            wprintf(L"    shield device      : online (build %lu)\n",
                    static_cast<unsigned long>(ping.build));
        else
            wprintf(L"    shield device      : offline\n");

        if (verbose)
        {
            HKEY key = nullptr;
            if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\BnnyShield", 0, KEY_QUERY_VALUE, &key) ==
                ERROR_SUCCESS)
            {
                wprintf(L"[*] shield stage log (HKLM\\SOFTWARE\\BnnyShield)\n");
                static const wchar_t* names[] = {L"Load", L"Entry", L"Device", L"Secure",
                                                 L"Plain", L"Notify", L"Ready", L"Retrying",
                                                 L"Build", L"LoaderBase", L"LoaderSize"};
                for (const wchar_t* name : names)
                {
                    DWORD stage = 0;
                    if (RegQueryValueExW(key, name, nullptr, nullptr,
                                         reinterpret_cast<LPBYTE>(&stage), &value) == ERROR_SUCCESS)
                        wprintf(L"    %-12s : 0x%08lX\n", name,
                                static_cast<unsigned long>(stage));
                }
                RegCloseKey(key);
            }
            else
            {
                wprintf(L"[=] no shield stage log: the image has not run on this boot.\n");
            }
        }
    }

    const wchar_t* ProviderHint(DWORD error)
    {
        switch (error)
        {
        case ERROR_INVALID_IMAGE_HASH:
            return L"the vulnerable-driver blocklist or HVCI refused iqvw64e.sys";
        case ERROR_ACCESS_DENIED:
            return L"code integrity or Defender refused the provider";
        case ERROR_FILE_NOT_FOUND:
            return L"the provider image is missing";
        case ERROR_NOT_ENOUGH_MEMORY:
            return L"the provider could not allocate its executable range";
        default:
            return L"see --doctor for the machine state";
        }
    }

    bool Selftest(HANDLE device, MC_SELFTEST& out)
    {
        MC_SELFTEST test{};
        test.magic = MC_MAGIC;

        DWORD returned = 0;
        if (!DeviceIoControl(device, MC_IOCTL_SELFTEST, &test, sizeof(test), &test, sizeof(test),
                             &returned, nullptr))
            return false;

        if (returned != sizeof(test) || test.magic != MC_MAGIC)
            return false;

        out = test;
        return true;
    }

    std::wstring FindGameDirectory(const std::wstring& override)
    {
        if (!override.empty())
        {
            const std::wstring candidate = override;
            if (FileExists(Join(candidate, L"GTA5_Enhanced.exe")))
                return candidate;
            return {};
        }

        const wchar_t* libraries[] = {
            L"C:\\Program Files (x86)\\Steam\\steamapps\\common",
            L"C:\\Program Files\\Steam\\steamapps\\common",
            L"D:\\SteamLibrary\\steamapps\\common",
            L"E:\\SteamLibrary\\steamapps\\common",
        };

        for (const wchar_t* library : libraries)
        {
            const std::wstring candidate = Join(library, kGameFolder);
            if (FileExists(Join(candidate, L"GTA5_Enhanced.exe")))
                return candidate;
        }

        return {};
    }

    bool Ping(HANDLE device, MC_PING& out)
    {
        MC_PING ping{};
        ping.magic = MC_MAGIC;
        ping.version = MC_VERSION;

        DWORD returned = 0;
        if (!DeviceIoControl(device, MC_IOCTL_PING, &ping, sizeof(ping), &ping, sizeof(ping),
                             &returned, nullptr))
            return false;

        if (returned != sizeof(ping) || ping.magic != MC_MAGIC)
            return false;

        out = ping;
        return true;
    }

    bool ShieldOnline(MC_PING& ping)
    {
        HANDLE device = CreateFileW(MC_CLIENT_PATH, GENERIC_READ | GENERIC_WRITE,
                                    FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                                    OPEN_EXISTING, 0, nullptr);
        if (device == INVALID_HANDLE_VALUE)
            return false;

        const bool ok = Ping(device, ping);
        CloseHandle(device);
        return ok;
    }

    bool MapShield(const std::wstring& path)
    {
        std::vector<BYTE> image;
        if (!kdmUtils::ReadFileToMemory(path, &image) || image.size() < 0x1000)
        {
            wprintf(L"[-] cannot read shield image: %s\n", path.c_str());
            return false;
        }

        if (!NT_SUCCESS(intel_driver::Load()) || intel_driver::hDevice == INVALID_HANDLE_VALUE)
        {
            const DWORD error = GetLastError();
            wprintf(L"[-] kdmapper provider failed (error %lu): %s\n", error,
                    ProviderHint(error));
            return false;
        }

        NTSTATUS entryStatus = (NTSTATUS)0xC0000001;
        const ULONG64 base = kdmapper::MapDriver(image.data(), 0, 0, false, true,
                                                 kdmapper::AllocationMode::AllocatePool,
                                                 false, nullptr, &entryStatus);
        intel_driver::Unload();

        if (base == 0)
        {
            wprintf(L"[-] mapping failed.\n");
            return false;
        }

        wprintf(L"[+] mapped 0x%llx, DriverEntry 0x%08lX\n",
                static_cast<unsigned long long>(base),
                static_cast<unsigned long>(entryStatus));

        return NT_SUCCESS(entryStatus) != FALSE;
    }

    bool CopyTo(const std::wstring& source, const std::wstring& target)
    {
        if (!FileExists(source))
        {
            wprintf(L"[-] missing payload: %s\n", source.c_str());
            return false;
        }

        SetFileAttributesW(target.c_str(), FILE_ATTRIBUTE_NORMAL);
        if (!CopyFileW(source.c_str(), target.c_str(), FALSE))
        {
            wprintf(L"[-] copy failed %s -> %s (error %lu).\n",
                    source.c_str(), target.c_str(), GetLastError());
            return false;
        }
        return true;
    }

    bool Deploy(const std::wstring& game, const Options& options)
    {
        const std::wstring systemWinmm = Join(SystemDirectory(), L"winmm.dll");

        if (!CopyTo(systemWinmm, Join(game, L"winmm_orig.dll")))
            return false;
        if (!CopyTo(options.proxy, Join(game, L"winmm.dll")))
            return false;
        if (!CopyTo(options.menu, Join(game, L"YimMenuV2.dll")))
            return false;

        // The shieldless marker is the proxy's only input. A normal deploy
        // clears a stale one, --no-shield writes it, and the proxy decides
        // from the file whether a missing device is fatal.
        const std::wstring marker = Join(game, L"BnnyShieldless.flag");
        if (options.noShield)
        {
            HANDLE file = CreateFileW(marker.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                                      FILE_ATTRIBUTE_NORMAL, nullptr);
            if (file == INVALID_HANDLE_VALUE)
            {
                wprintf(L"[-] cannot write shieldless marker: %s (error %lu)\n", marker.c_str(),
                        GetLastError());
                return false;
            }
            CloseHandle(file);
        }
        else
        {
            DeleteFileW(marker.c_str());
        }

        return true;
    }

    void Uninstall(const std::wstring& game, const Options& options)
    {
        const std::wstring systemWinmm = Join(SystemDirectory(), L"winmm.dll");

        auto removeIfSame = [](const std::wstring& target, const std::wstring& reference) {
            if (!FileExists(target))
            {
                wprintf(L"[=] absent: %s\n", target.c_str());
                return;
            }

            const ULONGLONG referenceSize = FileSize(reference);
            if (referenceSize != 0 && FileSize(target) == referenceSize)
            {
                SetFileAttributesW(target.c_str(), FILE_ATTRIBUTE_NORMAL);
                if (DeleteFileW(target.c_str()))
                    wprintf(L"[+] removed: %s\n", target.c_str());
                else
                    wprintf(L"[-] delete failed: %s (error %lu)\n", target.c_str(), GetLastError());
            }
            else
            {
                wprintf(L"[!] left in place, size differs from payload: %s\n", target.c_str());
            }
        };

        removeIfSame(Join(game, L"winmm.dll"), options.proxy);
        removeIfSame(Join(game, L"winmm_orig.dll"), systemWinmm);
        removeIfSame(Join(game, L"YimMenuV2.dll"), options.menu);
        DeleteFileW(Join(game, L"BnnyShieldless.flag").c_str());

        wprintf(L"[+] proxy files removed. A mapped shield stays in the kernel until reboot.\n");
    }

    DWORD WaitForGame(std::wstring& name, DWORD timeoutMs)
    {
        for (DWORD elapsed = 0; elapsed < timeoutMs; elapsed += 500)
        {
            const DWORD pid = FindGameProcess(name);
            if (pid != 0)
                return pid;
            Sleep(500);
        }

        name.clear();
        return 0;
    }

    void PauseIfInteractive(bool disabled)
    {
        if (disabled)
            return;

        DWORD processes[2] = {};
        if (GetConsoleProcessList(processes, 2) <= 1)
        {
            wprintf(L"\nPress Enter to close.\n");
            (void)getchar();
        }
    }
}

int wmain(int argc, wchar_t** argv)
{
    SetConsoleOutputCP(CP_UTF8);

    Options options;
    if (!Parse(argc, argv, options))
    {
        Usage();
        return 1;
    }

    if (options.help)
    {
        Usage();
        return 0;
    }

    if (!IsElevated() && !options.noElevate)
    {
        if (RelaunchElevated(argc, argv))
        {
            wprintf(L"[+] elevated instance started.\n");
            return 0;
        }

        wprintf(L"[-] elevation failed or was cancelled.\n");
        return 2;
    }

    if (options.doctor)
    {
        const std::wstring doctorGame = FindGameDirectory(options.game);
        Doctor(doctorGame, true);
        return 0;
    }

    const std::wstring game = FindGameDirectory(options.game);
    if (game.empty())
    {
        wprintf(L"[-] GTA V Enhanced folder not found. Pass --game <dir>.\n");
        return 3;
    }

    std::wstring runningName;
    const DWORD runningPid = FindGameProcess(runningName);
    if (runningPid != 0)
    {
        wprintf(L"[-] %s is running (pid %lu). Close the game first.\n",
                runningName.c_str(), static_cast<unsigned long>(runningPid));
        return 4;
    }

    if (options.uninstall)
    {
        Uninstall(game, options);
        PauseIfInteractive(options.noPause);
        return 0;
    }

    if (!options.noShield && ServiceRunning(L"BEService"))
    {
        wprintf(L"[-] BEService is running. Stop it (`sc stop BEService`) or reboot before mapping.\n");
        wprintf(L"    --no-shield skips the map and this check.\n");
        return 4;
    }

    const std::wstring exeDir = ExeDirectory();
    if (options.driver.empty())
        options.driver = Join(exeDir, L"be_shield.sys");
    if (options.proxy.empty())
        options.proxy = Join(exeDir, L"winmm.dll");
    if (options.menu.empty())
        options.menu = Join(exeDir, L"YimMenuV2.dll");

    // --no-shield does not map, so the driver image is optional there.
    const bool driverMissing = !options.noShield && !FileExists(options.driver);
    const bool proxyMissing  = !FileExists(options.proxy);
    const bool menuMissing   = !FileExists(options.menu);

    if (driverMissing || proxyMissing || menuMissing)
    {
        wprintf(L"[-] payload set incomplete. Keep be_shield.sys, winmm.dll and YimMenuV2.dll next to this exe.\n");
        wprintf(L"    driver: %s\n    proxy:  %s\n    menu:   %s\n",
                options.driver.c_str(), options.proxy.c_str(), options.menu.c_str());
        return 3;
    }

    wprintf(L"[+] game:   %s\n", game.c_str());
    wprintf(L"[+] driver: %s\n", options.driver.c_str());

    MC_PING ping{};
    bool shieldMapped = false;
    if (options.noShield)
    {
        wprintf(L"[!] --no-shield: the menu loads unprotected. The blocklist and HVCI are\n"
                L"    read at boot; prepare.ps1 -Apply plus a reboot is what enables the map.\n");
    }
    else if (!ShieldOnline(ping))
    {
        if (options.keepDriver)
        {
            wprintf(L"[-] shield offline and --keep-driver set.\n");
            return 5;
        }

        // The provider is a BYOVD; every machine property that can refuse it
        // is printed before the map, so a failure names its own cause.
        Doctor(game, false);

        wprintf(L"[*] mapping shield...\n");
        if (!MapShield(options.driver))
        {
            wprintf(L"[-] shield mapping failed. prepare.ps1 -Apply writes the two boot-time\n"
                    L"    values; the map is refused until the machine restarts.\n");
            Doctor(game, true);
            return 5;
        }

        bool online = false;
        for (int attempt = 0; attempt < 60; attempt++)
        {
            if (ShieldOnline(ping))
            {
                online = true;
                break;
            }
            Sleep(250);
        }

        if (!online)
        {
            wprintf(L"[-] device did not answer PING after map. If a prior shield was cloaked, reboot.\n");
            Doctor(game, true);
            return 5;
        }

        shieldMapped = true;
    }
    else
    {
        shieldMapped = true;
    }

    if (shieldMapped)
        wprintf(L"[+] shield online (build %lu)\n", static_cast<unsigned long>(ping.build));

    // The offset table is checked against the kernel's own accessors, so a
    // machine outside the pinned build reports which field misses instead of
    // silently doing nothing.
    if (shieldMapped)
    {
        HANDLE device = CreateFileW(MC_CLIENT_PATH, GENERIC_READ | GENERIC_WRITE,
                                    FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                                    OPEN_EXISTING, 0, nullptr);
        if (device != INVALID_HANDLE_VALUE)
        {
            MC_SELFTEST test{};
            if (Selftest(device, test))
            {
                if (test.failed == 0)
                {
                    wprintf(L"[+] offset selftest: %lu checks, no failures on this kernel\n",
                            static_cast<unsigned long>(test.checks));
                }
                else
                {
                    wprintf(L"[!] offset selftest: mask 0x%lX (1 pid field, 2 peb field, 4 image name)\n",
                            static_cast<unsigned long>(test.failed));
                    wprintf(L"    the hide path reads the PEB through PsGetProcessPeb, so the mask is\n"
                            L"    diagnostic; a pid or image-name miss only affects the check itself.\n");
                }
            }
            else
            {
                wprintf(L"[=] selftest IOCTL unavailable (resident driver older than this client)\n");
            }
            CloseHandle(device);
        }
    }

    if (!Deploy(game, options))
    {
        wprintf(L"[-] preload deploy failed.\n");
        return 6;
    }

    wprintf(L"[+] deployed: winmm.dll, winmm_orig.dll, YimMenuV2.dll\n");
    if (options.noShield)
        wprintf(L"[!] BnnyShieldless.flag written: the proxy loads the menu without waiting for a device.\n");
    else
        wprintf(L"[+] proxy expects the shield device; a missing one leaves the game clean.\n");

    if (options.launch)
    {
        const HINSTANCE result = ShellExecuteW(nullptr, L"open", kSteamUrl, nullptr, nullptr,
                                               SW_SHOWNORMAL);
        if (reinterpret_cast<INT_PTR>(result) <= 32)
        {
            wprintf(L"[-] Steam launch failed (%lld). Start GTA from Steam manually.\n",
                    static_cast<long long>(reinterpret_cast<INT_PTR>(result)));
            return 7;
        }

        std::wstring name;
        const DWORD pid = WaitForGame(name, 120000);
        if (pid != 0)
            wprintf(L"[+] %s started (pid %lu).\n", name.c_str(), static_cast<unsigned long>(pid));
        else
            wprintf(L"[!] game process not seen yet; check Steam.\n");

        wprintf(L"[+] menu loads through winmm.dll at process start. Press INSERT in game.\n");
    }
    else
    {
        wprintf(L"[+] launch skipped. Start GTA from Steam; the menu loads at process start.\n");
    }

    PauseIfInteractive(options.noPause);
    return 0;
}
