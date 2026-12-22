// main.cpp - BnnyUI: dark Win32 front end for the shield map, the GTA V Enhanced
// launch and the ring-0 injector. Self-elevates. Three payloads sit next to the
// exe: be_shield.sys, YimMenuV2.dll, BnnyInject.exe.
#define WIN32_LEAN_AND_MEAN

#include <windows.h>
#include <windowsx.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <tlhelp32.h>
#include <winsvc.h>
#include <sddl.h>

#include <kdmapper.hpp>
#include <intel_driver.hpp>
#include <utils.hpp>

#include "shared.h"
#include "rainfx.h"
#include "theme.h"
#include "widgets.h"

#include <algorithm>
#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#ifndef NT_SUCCESS
#define NT_SUCCESS(Status) (((NTSTATUS)(Status)) >= 0)
#endif

namespace
{
    using namespace bnny;

    constexpr wchar_t kSteamUrl[] = L"steam://rungameid/3240220";
    constexpr wchar_t kGameFolder[] = L"Grand Theft Auto V Enhanced";
    constexpr wchar_t kWindowClass[] = L"BnnyUIWindow";

    constexpr UINT kMsgLog  = WM_APP + 1;
    constexpr UINT kMsgDone = WM_APP + 2;

    enum class Job
    {
        None,
        MapVerify,
        Launch,
        Inject
    };

    struct Status
    {
        bool shield = false;
        bool shieldCloaked = false;
        unsigned long shieldBuild = 0;
        bool shieldOffsetsMatch = false;
        bool selftest = false;
        bool gameFound = false;
        std::wstring gameDir;
        bool gameRunning = false;
        unsigned long gamePid = 0;
        bool beRunning = false;
    };

    struct Layout
    {
        RECT header{};
        RECT cards[4]{};
        RECT primary{};
        RECT launch{};
        RECT inject{};
        RECT refresh{};
        RECT hint{};
        RECT log{};
    };

    HINSTANCE g_instance = nullptr;
    HWND g_window = nullptr;

    Status g_status;
    Layout g_layout;
    int g_hover = -1;
    bool g_tracking = false;

    std::atomic<bool> g_busy{false};
    std::atomic<bool> g_shuttingDown{false};
    Job g_job = Job::None;
    std::thread g_worker;

    std::vector<std::wstring> g_lines;
    std::vector<std::wstring> g_inbox;
    std::mutex g_inboxLock;
    int g_scroll = 0;

    // Keyboard focus across the four buttons, in visual order. -1 means none.
    int g_focus = -1;
    // Button held down under the cursor. The action fires on release over the
    // same rect, so a press is cancelled by dragging off. -1 means none.
    int g_pressed = -1;

    std::wstring g_exeDir;
    std::wstring g_driverPath;
    std::wstring g_menuPath;
    HANDLE g_trace = INVALID_HANDLE_VALUE;
    HANDLE g_shieldHandle = INVALID_HANDLE_VALUE;

    std::wstring Format(const wchar_t* fmt, ...)
    {
        wchar_t buffer[1024];
        va_list args;
        va_start(args, fmt);
        _vsnwprintf_s(buffer, _countof(buffer), _TRUNCATE, fmt, args);
        va_end(args);
        return buffer;
    }

    // Every worker line goes to the trace with a flush per line. The file is
    // chronology, not causation: a missing tail means the write failed or the
    // process died before the line reached disk.
    void Trace(const std::wstring& line)
    {
        if (g_trace == INVALID_HANDLE_VALUE)
            return;

        SYSTEMTIME now{};
        GetLocalTime(&now);
        const std::wstring text = Format(L"%02u:%02u:%02u.%03u  %s\r\n", now.wHour, now.wMinute,
                                         now.wSecond, now.wMilliseconds, line.c_str());

        const int bytes = WideCharToMultiByte(CP_UTF8, 0, text.c_str(), -1, nullptr, 0, nullptr,
                                              nullptr);
        if (bytes <= 1)
            return;

        std::string utf8(static_cast<size_t>(bytes - 1), '\0');
        WideCharToMultiByte(CP_UTF8, 0, text.c_str(), -1, utf8.data(), bytes, nullptr, nullptr);

        DWORD written = 0;
        if (!WriteFile(g_trace, utf8.data(), static_cast<DWORD>(utf8.size()), &written,
                       nullptr) ||
            written != utf8.size())
        {
            OutputDebugStringW(L"BnnyUI: trace write failed\n");
            return;
        }
        FlushFileBuffers(g_trace);
    }

    void WorkerLog(const std::wstring& line)
    {
        Trace(line);
        if (g_shuttingDown)
            return;

        {
            std::lock_guard<std::mutex> guard(g_inboxLock);
            g_inbox.push_back(line);
        }
        if (g_window != nullptr && !g_shuttingDown)
            PostMessageW(g_window, kMsgLog, 0, 0);
    }

    void UiLog(const std::wstring& line)
    {
        SYSTEMTIME now{};
        GetLocalTime(&now);
        g_lines.push_back(Format(L"%02u:%02u:%02u  ", now.wHour, now.wMinute, now.wSecond) + line);
        if (g_lines.size() > 800)
            g_lines.erase(g_lines.begin(), g_lines.begin() + 200);
    }

    void DrainInbox()
    {
        std::vector<std::wstring> batch;
        {
            std::lock_guard<std::mutex> guard(g_inboxLock);
            batch.swap(g_inbox);
        }
        for (const std::wstring& line : batch)
            UiLog(line);
    }

    // ------------------------------------------------------------- file system --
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

    // ------------------------------------------------------------------ process --
    bool IsElevated()
    {
        HANDLE token = nullptr;
        if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token))
            return false;

        TOKEN_ELEVATION elevation{};
        DWORD size = sizeof(elevation);
        const BOOL ok = GetTokenInformation(token, TokenElevation, &elevation,
                                            sizeof(elevation), &size);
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

    std::wstring FindGameDirectory()
    {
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

    // ------------------------------------------------------------------- driver --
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

    bool ShieldOnline(MC_PING& out)
    {
        // A cloaked device has no name any more; the held handle is the only
        // way back to it.
        if (g_shieldHandle != INVALID_HANDLE_VALUE && Ping(g_shieldHandle, out))
            return true;

        HANDLE device = CreateFileW(MC_CLIENT_PATH, GENERIC_READ | GENERIC_WRITE,
                                    FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                                    OPEN_EXISTING, 0, nullptr);
        if (device == INVALID_HANDLE_VALUE)
            return false;

        const bool ok = Ping(device, out);
        CloseHandle(device);
        return ok;
    }

    // Opened once and kept for the session. Inheritable so the mapper child can
    // use the same handle after the device name is deleted.
    bool ShieldOpenHeld(std::wstring& detail)
    {
        if (g_shieldHandle != INVALID_HANDLE_VALUE)
            return true;

        SECURITY_ATTRIBUTES security{};
        security.nLength = sizeof(security);
        security.bInheritHandle = TRUE;

        g_shieldHandle = CreateFileW(MC_CLIENT_PATH, GENERIC_READ | GENERIC_WRITE,
                                     FILE_SHARE_READ | FILE_SHARE_WRITE, &security,
                                     OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (g_shieldHandle == INVALID_HANDLE_VALUE)
        {
            detail = Format(L"open failed (%lu)", GetLastError());
            return false;
        }
        return true;
    }

    bool ShieldCloakNow()
    {
        if (g_shieldHandle == INVALID_HANDLE_VALUE)
            return false;
        DWORD bytes = 0;
        return DeviceIoControl(g_shieldHandle, MC_IOCTL_CLOAK, nullptr, 0, nullptr, 0, &bytes,
                               nullptr) != FALSE;
    }

    // A cloaked driver has no names, and Steam starts the game from its own
    // process, so the launcher's handle is never inherited by the game. The
    // publish IOCTL rebuilds the device and symlink through the held handle so
    // the proxy, the injector and the menu can open them again. The menu's own
    // cloak removes them once the image is hidden.
    bool ShieldPublish(std::wstring& detail)
    {
        if (g_shieldHandle == INVALID_HANDLE_VALUE)
        {
            detail = L"no held shield handle. MAP & VERIFY first";
            return false;
        }

        DWORD bytes = 0;
        if (!DeviceIoControl(g_shieldHandle, MC_IOCTL_PUBLISH, nullptr, 0, nullptr, 0, &bytes,
                             nullptr))
        {
            const DWORD error = GetLastError();
            detail = error == ERROR_INVALID_FUNCTION
                         ? L"resident shield predates the publish IOCTL. Reboot, then MAP & VERIFY"
                         : Format(L"publish failed (%lu)", error);
            return false;
        }

        // Prove the name works from a fresh handle, not just the held one.
        HANDLE probe = CreateFileW(MC_CLIENT_PATH, GENERIC_READ | GENERIC_WRITE,
                                   FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                                   OPEN_EXISTING, 0, nullptr);
        if (probe == INVALID_HANDLE_VALUE)
        {
            detail = Format(L"published, but a fresh open still failed (%lu)", GetLastError());
            return false;
        }
        CloseHandle(probe);

        detail = L"device name republished for the next process";
        return true;
    }

    ULONG RandomPoolTag()
    {
        static const char* tags[] = {"Ntfs", "Filt", "MmSt", "File", "Ntfx", "Irp "};
        LARGE_INTEGER counter{};
        QueryPerformanceCounter(&counter);
        const char* tag = tags[counter.QuadPart % (sizeof(tags) / sizeof(tags[0]))];
        return static_cast<ULONG>(static_cast<BYTE>(tag[0])) |
               (static_cast<ULONG>(static_cast<BYTE>(tag[1])) << 8) |
               (static_cast<ULONG>(static_cast<BYTE>(tag[2])) << 16) |
               (static_cast<ULONG>(static_cast<BYTE>(tag[3])) << 24);
    }

    // The driver compares its offset table against PsGetProcessPeb and friends
    // on the running kernel. A failure means the table belongs to another build
    // and no hide call should run.
    // When the driver had to fall back to a plain device object, the DACL only
    // grants the system and administrators. The game process is neither, so the
    // proxy would be refused at CreateFile. Widen the DACL from the elevated
    // side, on the handle we already have the right to change.
    bool WidenDeviceDacl(std::wstring& detail)
    {
        HANDLE device = CreateFileW(MC_CLIENT_PATH, READ_CONTROL | WRITE_DAC,
                                    FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                                    OPEN_EXISTING, 0, nullptr);
        if (device == INVALID_HANDLE_VALUE)
        {
            detail = Format(L"open for DACL failed (%lu)", GetLastError());
            return false;
        }

        PSECURITY_DESCRIPTOR descriptor = nullptr;
        if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(L"D:(A;;GA;;;BU)",
                                                                  SDDL_REVISION_1, &descriptor,
                                                                  nullptr))
        {
            detail = Format(L"SDDL convert failed (%lu)", GetLastError());
            CloseHandle(device);
            return false;
        }

        const BOOL ok = SetKernelObjectSecurity(device, DACL_SECURITY_INFORMATION, descriptor);
        const DWORD error = GetLastError();
        LocalFree(descriptor);
        CloseHandle(device);

        if (!ok)
        {
            detail = Format(L"set DACL failed (%lu)", error);
            return false;
        }

        detail = L"DACL widened to builtin users";
        return true;
    }

    // A mapped driver is never replaced by copying a file next to it. The map
    // decision therefore compares the .sys on disk against the one that was
    // last mapped, recorded as its write time. A mismatch means the resident
    // image is stale and a fresh map is required.
    std::wstring SysStamp()
    {
        WIN32_FILE_ATTRIBUTE_DATA data{};
        if (!GetFileAttributesExW(g_driverPath.c_str(), GetFileExInfoStandard, &data))
            return L"0";
        ULARGE_INTEGER stamp{};
        stamp.LowPart = data.ftLastWriteTime.dwLowDateTime;
        stamp.HighPart = data.ftLastWriteTime.dwHighDateTime;
        return Format(L"%llu", stamp.QuadPart);
    }

    void RecordSysStamp()
    {
        const std::wstring value = SysStamp();
        HKEY key = nullptr;
        if (RegCreateKeyExW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\BnnyShield", 0, nullptr, 0,
                            KEY_SET_VALUE, nullptr, &key, nullptr) != ERROR_SUCCESS)
            return;
        RegSetValueExW(key, L"SysStamp", 0, REG_SZ,
                       reinterpret_cast<const BYTE*>(value.c_str()),
                       static_cast<DWORD>((value.size() + 1) * sizeof(wchar_t)));
        RegCloseKey(key);
    }

    bool SysStampStale()
    {
        wchar_t buffer[64]{};
        DWORD size = sizeof(buffer);
        const LSTATUS status = RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\BnnyShield",
                                            L"SysStamp", RRF_RT_REG_SZ, nullptr, buffer, &size);
        if (status != ERROR_SUCCESS)
            return true;  // never recorded by this build: map now
        return SysStamp() != buffer;
    }

    bool RunSelfTest(std::wstring& detail)
    {
        // After the cloak there is no name to open; the held handle is the only
        // route and it answers the same IOCTLs.
        HANDLE device = g_shieldHandle;
        bool owned = false;
        if (device == INVALID_HANDLE_VALUE)
        {
            device = CreateFileW(MC_CLIENT_PATH, GENERIC_READ | GENERIC_WRITE,
                                 FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                                 OPEN_EXISTING, 0, nullptr);
            owned = true;
        }
        if (device == INVALID_HANDLE_VALUE)
        {
            detail = L"device unavailable";
            return false;
        }

        MC_SELFTEST test{};
        test.magic = MC_MAGIC;

        DWORD returned = 0;
        const BOOL ok = DeviceIoControl(device, MC_IOCTL_SELFTEST, &test, sizeof(test), &test,
                                        sizeof(test), &returned, nullptr);
        if (owned)
            CloseHandle(device);

        if (!ok || returned != sizeof(test))
        {
            detail = L"self-test ioctl failed";
            return false;
        }
        if (test.failed != 0)
        {
            detail = Format(L"offset mask 0x%lx", test.failed);
            return false;
        }

        detail = L"offsets verified";
        return true;
    }

    // The driver writes each entry stage to HKLM\SOFTWARE\BnnyShield, so a map
    // that dies before the device exists still reports why.
    std::wstring ReadDriverStatus()
    {
        const wchar_t* names[] = {L"Load", L"Entry", L"Retry", L"Anon", L"Attempts", L"Retrying",
                                  L"Device", L"Secure", L"Plain", L"Link", L"Notify", L"Ready",
                                  L"Pings", L"Hidden", L"Cloaked", L"Unload"};

        std::wstring text;
        for (const wchar_t* name : names)
        {
            DWORD value = 0;
            DWORD size = sizeof(value);
            if (RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\BnnyShield", name,
                             RRF_RT_REG_DWORD, nullptr, &value, &size) == ERROR_SUCCESS)
            {
                if (!text.empty())
                    text += L"  ";
                text += name;
                text += L"=0x";
                text += Format(L"%08lx", value);
            }
        }
        return text;
    }

    // kdmapper invokes this after the image is written and before DriverEntry.
    // The driver publishes the range as a loader entry so ObRegisterCallbacks
    // accepts routines that live in the manual map.
    bool CaptureMapRange(ULONG64* param1, ULONG64* param2,
                         ULONG64 allocationPtr, ULONG64 allocationSize)
    {
        *param1 = allocationPtr;
        *param2 = allocationSize;
        return true;
    }

    bool MapShield(const std::wstring& path, std::wstring& detail)
    {
        std::vector<BYTE> image;
        if (!kdmUtils::ReadFileToMemory(path, &image) || image.size() < 0x1000)
        {
            detail = L"shield image unreadable";
            return false;
        }

        // Independent pages put the image on non-pool PTEs, and the fallback
        // pool tag is randomized per map so 'BwtE' never appears on this box.
        intel_driver::poolTag = RandomPoolTag();

        NTSTATUS entryStatus = static_cast<NTSTATUS>(0xC0000001);
        ULONG64 base = 0;
        const kdmapper::AllocationMode modes[2] = {
            kdmapper::AllocationMode::AllocateIndependentPages,
            kdmapper::AllocationMode::AllocatePool};

        for (int pass = 0; pass < 2 && base == 0; ++pass)
        {
            WorkerLog(L"[*] loading the vulnerable-driver provider");
            if (!NT_SUCCESS(intel_driver::Load()) ||
                intel_driver::hDevice == INVALID_HANDLE_VALUE)
            {
                detail = Format(L"provider failed (error %lu)", GetLastError());
                return false;
            }

            WorkerLog(pass == 0 ? L"[*] mapping " + path + L" (independent pages)"
                                : L"[*] mapping " + path + L" (pool fallback)");

            base = kdmapper::MapDriver(image.data(), 0, 0, false, true, modes[pass],
                                       false, &CaptureMapRange, &entryStatus);
            intel_driver::Unload();

            if (base == 0 && pass == 0)
                WorkerLog(L"[!] independent-page allocation refused, trying pool");
        }

        if (base == 0)
        {
            detail = L"map call returned 0 on both allocation modes";
            return false;
        }

        WorkerLog(Format(L"[+] mapped at 0x%llx, entry status 0x%08lX",
                         static_cast<unsigned long long>(base),
                         static_cast<unsigned long>(entryStatus)));

        if (!NT_SUCCESS(entryStatus))
        {
            detail = Format(L"DriverEntry failed 0x%08lX", static_cast<unsigned long>(entryStatus));
            return false;
        }

        return true;
    }

    // ------------------------------------------------------------------- launch --
    // Nothing is written into the game folder: the menu is mapped by INJECT
    // from ring 0 and no proxy DLL is staged.

    bool LaunchSteam()
    {
        const HINSTANCE result = ShellExecuteW(nullptr, L"open", kSteamUrl, nullptr, nullptr,
                                               SW_SHOWNORMAL);
        return reinterpret_cast<INT_PTR>(result) > 32;
    }

    // Fire-and-forget: BnnyUpdater checks latest.ini, verifies SHA-256 and
    // swaps files beside this exe. The running launcher keeps its mapped pages,
    // so the new build takes effect on the next start. No UI wait, no window.
    void StartUpdater()
    {
        const std::wstring exe = Join(g_exeDir, L"BnnyUpdater.exe");
        if (!FileExists(exe))
            return;

        std::wstring command = L"\"" + exe + L"\" --silent";
        std::vector<wchar_t> buffer(command.begin(), command.end());
        buffer.push_back(0);

        STARTUPINFOW startup{};
        startup.cb = sizeof(startup);
        PROCESS_INFORMATION process{};
        if (CreateProcessW(exe.c_str(), buffer.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW,
                           nullptr, g_exeDir.c_str(), &startup, &process))
        {
            CloseHandle(process.hThread);
            CloseHandle(process.hProcess);
        }
    }

    // Runs the ring-0 mapper and streams its console output into the log pane.
    // The shield handle is inheritable, so the child keeps the numeric value the
    // UI opened before the device name was deleted.
    std::vector<std::wstring> SplitLines(const std::wstring& text)
    {
        std::vector<std::wstring> lines;
        size_t start = 0;
        while (start <= text.size())
        {
            const size_t end = text.find(L'\n', start);
            std::wstring line = text.substr(start, end == std::wstring::npos ? std::wstring::npos
                                                                            : end - start);
            if (!line.empty() && line.back() == L'\r')
                line.pop_back();
            if (!line.empty())
                lines.push_back(line);
            if (end == std::wstring::npos)
                break;
            start = end + 1;
        }
        return lines;
    }

    bool RunInjector(const std::wstring& arguments, std::wstring& output)
    {
        const std::wstring exe = Join(g_exeDir, L"BnnyInject.exe");
        if (!FileExists(exe))
        {
            output = L"BnnyInject.exe missing next to BnnyUI.exe";
            return false;
        }

        const std::wstring logPath = Join(g_exeDir, L"BnnyInject.log");
        SECURITY_ATTRIBUTES security{};
        security.nLength = sizeof(security);
        security.bInheritHandle = TRUE;

        HANDLE log = CreateFileW(logPath.c_str(), GENERIC_WRITE | GENERIC_READ,
                                 FILE_SHARE_READ, &security, CREATE_ALWAYS,
                                 FILE_ATTRIBUTE_NORMAL, nullptr);
        if (log == INVALID_HANDLE_VALUE)
        {
            output = Format(L"cannot create BnnyInject.log (%lu)", GetLastError());
            return false;
        }

        STARTUPINFOW startup{};
        startup.cb = sizeof(startup);
        startup.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
        startup.wShowWindow = SW_HIDE;
        startup.hStdInput = log;
        startup.hStdOutput = log;
        startup.hStdError = log;

        std::wstring command = L"\"" + exe + L"\" " + arguments;
        std::vector<wchar_t> buffer(command.begin(), command.end());
        buffer.push_back(0);

        PROCESS_INFORMATION process{};
        const BOOL started = CreateProcessW(exe.c_str(), buffer.data(), nullptr, nullptr, TRUE,
                                            CREATE_NO_WINDOW, nullptr, g_exeDir.c_str(), &startup,
                                            &process);
        if (!started)
        {
            CloseHandle(log);
            output = Format(L"injector launch failed (%lu)", GetLastError());
            return false;
        }

        // A fixed 120 s wait turns window close into a forced process exit
        // with the child still writing. Poll instead, and let shutdown return
        // without killing a mapper that is already inside the game.
        const DWORD waitStart = GetTickCount();
        while (GetTickCount() - waitStart < 120000)
        {
            if (WaitForSingleObject(process.hProcess, 250) == WAIT_OBJECT_0)
                break;
            if (g_shuttingDown)
                break;
        }

        DWORD code = 1;
        GetExitCodeProcess(process.hProcess, &code);
        CloseHandle(process.hThread);
        CloseHandle(process.hProcess);

        LARGE_INTEGER size{};
        GetFileSizeEx(log, &size);
        LARGE_INTEGER start{};
        SetFilePointerEx(log, start, nullptr, FILE_BEGIN);

        std::string raw(static_cast<size_t>(size.QuadPart), '\0');
        DWORD read = 0;
        ReadFile(log, raw.data(), static_cast<DWORD>(raw.size()), &read, nullptr);
        raw.resize(read);
        CloseHandle(log);

        const int wide = MultiByteToWideChar(CP_ACP, 0, raw.c_str(), static_cast<int>(raw.size()),
                                             nullptr, 0);
        std::wstring text(static_cast<size_t>(wide), L'\0');
        MultiByteToWideChar(CP_ACP, 0, raw.c_str(), static_cast<int>(raw.size()), text.data(), wide);
        output = text;
        output += Format(L"\n[child exit %lu]\n", code);
        return code == 0;
    }

    void StreamInjector(const std::wstring& output)
    {
        size_t lineStart = 0;
        while (lineStart < output.size())
        {
            size_t lineEnd = output.find(L'\n', lineStart);
            if (lineEnd == std::wstring::npos)
                lineEnd = output.size();
            std::wstring line = output.substr(lineStart, lineEnd - lineStart);
            while (!line.empty() && (line.back() == L'\r' || line.back() == L' '))
                line.pop_back();
            if (!line.empty())
                WorkerLog(line);
            lineStart = lineEnd + 1;
        }
    }

    // --------------------------------------------------------------------- jobs --
    void RunJob(Job job)
    {
        if (job == Job::Inject)
        {
            MC_PING ping{};
            if (!ShieldOnline(ping))
            {
                WorkerLog(L"[-] shield offline. MAP & VERIFY before injecting.");
            }
            else if (!g_status.gameRunning || g_status.gamePid == 0)
            {
                WorkerLog(L"[-] game not running. Launch it, reach the main menu, then INJECT.");
            }
            else
            {
                WorkerLog(L"[*] mapping YimMenuV2.dll into pid " +
                          std::to_wstring(g_status.gamePid));

                MC_PING live{};
                if (!ShieldOnline(live) || g_shieldHandle == INVALID_HANDLE_VALUE)
                {
                    WorkerLog(L"[-] no held shield handle. MAP & VERIFY first.");
                }
                else
                {
                    // The injector inherits the held handle, but the menu it
                    // maps opens the device by name. Publish before the stub
                    // runs; the menu cloaks the names again after hiding itself.
                    std::wstring published;
                    if (!ShieldPublish(published))
                    {
                        WorkerLog(L"[-] " + published);
                        WorkerLog(L"[!] injection skipped: the mapped menu could not apply the shield.");
                    }
                    else
                    {
                        WorkerLog(L"[+] " + published);

                        const std::wstring arguments =
                            L"--pid " + std::to_wstring(g_status.gamePid) + L" --handle " +
                            std::to_wstring(static_cast<unsigned long long>(
                                reinterpret_cast<ULONG_PTR>(g_shieldHandle))) +
                            L" --dll \"" + g_menuPath + L"\"";

                        std::wstring output;
                        const bool ok = RunInjector(arguments, output);
                        StreamInjector(output);
                        WorkerLog(ok ? L"[+] injector completed" : L"[-] injector failed");
                    }
                }
            }
        }
        else if (job == Job::Launch)
        {
            // The card can be minutes stale. The device has to answer now.
            MC_PING live{};
            if (!ShieldOnline(live))
            {
                WorkerLog(L"[-] shield offline at launch. MAP & VERIFY first, or reboot if it was online earlier.");
                const std::wstring driverStatus = ReadDriverStatus();
                if (!driverStatus.empty())
                    WorkerLog(L"[i] driver status: " + driverStatus);
            }
            else if (g_status.gameRunning)
            {
                WorkerLog(L"[=] game already running");
            }
            else if (g_status.beRunning)
            {
                WorkerLog(L"[-] BEService is running. Run `sc stop BEService` first.");
            }
            else if (g_shieldHandle == INVALID_HANDLE_VALUE)
            {
                WorkerLog(L"[-] no held handle. MAP & VERIFY once, then launch.");
            }
            else
            {
                // LAUNCH only starts the game. The menu goes in through
                // INJECT, which maps it from ring 0 and touches no game file.
                std::wstring detail;

                // Steam starts the game from its own process, so the held
                // handle is not inherited. The menu needs the device name;
                // publish it now, and the menu's cloak removes it again once
                // the image is hidden.
                if (!ShieldPublish(detail))
                {
                    WorkerLog(L"[-] " + detail);
                    WorkerLog(L"[!] launch blocked: the game would start without the shield.");
                    goto done;
                }
                WorkerLog(L"[+] " + detail);

                if (LaunchSteam())
                {
                    WorkerLog(L"[+] Steam launch issued");
                    WorkerLog(L"[*] once the main menu is up, press INJECT (menu comes from ring 0, no game files)");
                }
                else
                {
                    WorkerLog(L"[-] Steam launch failed, start GTA from the library");
                }
            }
        }
        else if (job == Job::MapVerify)
        {
            if (!FileExists(g_driverPath))
            {
                WorkerLog(L"[-] be_shield.sys missing next to BnnyUI.exe");
            }
            else if (g_status.gameRunning)
            {
                WorkerLog(L"[-] GTA is running. Close it before mapping.");
            }
            else if (g_status.beRunning)
            {
                WorkerLog(L"[-] BEService is running. Run `sc stop BEService` first.");
            }
            else
            {
                MC_PING ping{};
                if (ShieldOnline(ping) && !SysStampStale())
                {
                    WorkerLog(L"[=] shield already online, skipping the map");
                }
                else
                {
                    if (g_shieldHandle != INVALID_HANDLE_VALUE)
                    {
                        // The resident image is older than the .sys beside this
                        // exe, or the caller asked for a fresh one. The old
                        // device has no name left, so its only route was this
                        // handle; dropping it makes the device unreachable and
                        // the new map owns the path again.
                        CloseHandle(g_shieldHandle);
                        g_shieldHandle = INVALID_HANDLE_VALUE;
                        WorkerLog(L"[=] resident shield is older than be_shield.sys; dropped the handle to map the new image");
                    }

                    // A new map owns a new driver object: old keys would read
                    // as events from this run.
                    RegDeleteTreeW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\BnnyShield");

                    WorkerLog(L"[*] step 1/3: loading the provider");
                    std::wstring detail;
                    if (!MapShield(g_driverPath, detail))
                    {
                        WorkerLog(L"[-] map failed: " + detail);
                        const std::wstring driverStatus = ReadDriverStatus();
                        if (!driverStatus.empty())
                            WorkerLog(L"[i] driver status: " + driverStatus);
                        WorkerLog(L"[!] if a shield was cloaked earlier this boot, reboot first.");
                        goto done;
                    }

                    WorkerLog(L"[*] step 2/3: waiting for the device");
                    bool online = false;
                    for (int attempt = 0; attempt < 80; attempt++)
                    {
                        if (ShieldOnline(ping))
                        {
                            online = true;
                            break;
                        }
                        if (g_shuttingDown)
                            break;
                        Sleep(250);
                    }

                    if (g_shuttingDown)
                        goto done;

                    if (!online)
                    {
                        WorkerLog(L"[-] device silent after map. Reboot if a prior shield was cloaked.");
                        const std::wstring driverStatus = ReadDriverStatus();
                        if (!driverStatus.empty())
                            WorkerLog(L"[i] driver status: " + driverStatus);
                        goto done;
                    }
                }

                WorkerLog(Format(L"[+] shield online, build %lu", ping.build));
                if ((ping.flags & 1u) == 0)
                    WorkerLog(L"[!] offset table does not match this build");

                std::wstring verify;
                if (!RunSelfTest(verify))
                {
                    WorkerLog(L"[-] self-test failed: " + verify);
                    WorkerLog(L"[!] offsets do not match this kernel; nothing else is loaded.");
                    goto done;
                }
                WorkerLog(L"[+] " + verify);

                std::wstring dacl;
                if (WidenDeviceDacl(dacl))
                    WorkerLog(L"[+] " + dacl);
                else if (g_shieldHandle != INVALID_HANDLE_VALUE)
                    // The name is gone on a re-map of a live session; the path
                    // open cannot succeed and nothing needs it, because the
                    // handle already carries every right the client uses.
                    WorkerLog(L"[=] device path already removed, DACL step skipped");
                else
                    WorkerLog(L"[!] " + dacl);

                if ((ping.flags & 2u) == 0)
                    WorkerLog(L"[!] device created without the secure variant");

                WorkerLog(L"[*] step 3/3: arming the inherited handle");
                std::wstring arm;
                if (!ShieldOpenHeld(arm))
                {
                    WorkerLog(L"[-] " + arm);
                    WorkerLog(L"[!] if a previous shield was already cloaked, reboot first.");
                    goto done;
                }

                WorkerLog(L"[*] cloaking the driver and device names");
                if (!ShieldCloakNow())
                {
                    WorkerLog(Format(L"[-] cloak failed (%lu)", GetLastError()));
                    goto done;
                }

                WorkerLog(L"[+] handle held, names down. No \\Driver or \\Device entry remains.");
                RecordSysStamp();

                // The resolver runs here, with the game closed and no thread
                // touched. A resolver that cannot find its exports is a
                // message now instead of a bugcheck during an injection.
                {
                    std::wstring resolver;
                    const std::wstring args =
                        L"--handle " + std::to_wstring(reinterpret_cast<ULONG_PTR>(
                                           g_shieldHandle)) +
                        L" --resolve";
                    if (RunInjector(args, resolver))
                    {
                        for (const std::wstring& line : SplitLines(resolver))
                            WorkerLog(line);
                    }
                    else
                    {
                        WorkerLog(L"[-] resolver check failed");
                        for (const std::wstring& line : SplitLines(resolver))
                            WorkerLog(line);
                        WorkerLog(L"[!] do not inject through this image; it cannot resolve its exports.");
                        goto done;
                    }
                }
                WorkerLog(L"[+] Press LAUNCH GAME, then INJECT at the main menu.");
            }
        }

    done:
        if (!g_shuttingDown)
            PostMessageW(g_window, kMsgDone, 0, 0);
    }

    void StartJob(Job job)
    {
        if (g_busy.exchange(true))
            return;

        // The previous worker has posted kMsgDone but may not have returned
        // yet. Join it before replacing the slot; the call is unbounded only
        // for a map already inside kdmapper, which cannot be cancelled.
        if (g_worker.joinable())
            g_worker.join();

        g_job = job;
        InvalidateRect(g_window, nullptr, FALSE);
        g_worker = std::thread(RunJob, job);
    }

    // ------------------------------------------------------------------ refresh --
    void RefreshStatus()
    {
        const std::wstring game = FindGameDirectory();
        g_status.gameFound = !game.empty();
        g_status.gameDir = game;

        std::wstring name;
        g_status.gamePid = FindGameProcess(name);
        g_status.gameRunning = g_status.gamePid != 0;

        g_status.beRunning = ServiceRunning(L"BEService");

        // While BE holds the game, the shield is not touched from user mode:
        // no IOCTL, no new handle, nothing for the client to see. The state
        // recorded at MAP time stands.
        if (g_status.gameRunning)
            return;

        MC_PING ping{};
        g_status.shield = ShieldOnline(ping);
        if (g_status.shield)
        {
            g_status.shieldBuild = ping.build;
            g_status.shieldOffsetsMatch = (ping.flags & 1u) != 0;
            std::wstring verify;
            g_status.selftest = RunSelfTest(verify);
        }
        else
        {
            g_status.shieldBuild = 0;
            g_status.shieldOffsetsMatch = false;
            g_status.selftest = false;
        }
    }

    // ------------------------------------------------------------------- layout --
    void ComputeLayout(const RECT& client, Layout& layout)
    {
        const int margin = S(22);
        const int width = client.right - client.left;
        const int gap = S(12);

        layout.header = {margin, S(14), width - margin, S(72)};

        // Left rail: the action stack. The primary action is taller than the
        // rest and opens the column, so reading order is top-down.
        const int railWidth = S(196);
        const int railTop = S(88);
        int y = railTop;

        layout.primary = {margin, y, margin + railWidth, y + S(52)};
        y = layout.primary.bottom + S(10);

        const int otherHeight = S(40);
        const int otherGap = S(8);
        RECT* others[3] = {&layout.launch, &layout.inject, &layout.refresh};
        for (int i = 0; i < 3; i++)
        {
            *others[i] = {margin, y, margin + railWidth, y + otherHeight};
            y += otherHeight + otherGap;
        }

        // Hint sits in the rail's free bottom space and wraps inside it.
        layout.hint = {margin, y + S(10), margin + railWidth, client.bottom - margin};

        // Right column: status cards 2x2, log fills the rest.
        const int columnLeft = margin + railWidth + S(16);
        const int columnRight = width - margin;
        const int cardWidth = (columnRight - columnLeft - gap) / 2;
        const int cardHeight = S(70);
        for (int i = 0; i < 4; i++)
        {
            const int column = i % 2;
            const int row = i / 2;
            const int left = columnLeft + column * (cardWidth + gap);
            const int top = railTop + row * (cardHeight + gap);
            layout.cards[i] = {left, top, left + cardWidth, top + cardHeight};
        }

        const int logTop = railTop + 2 * (cardHeight + gap) + S(10);
        layout.log = {columnLeft, logTop, columnRight, client.bottom - margin};
    }

    void PaintCards(HDC dc)
    {
        struct Card
        {
            const wchar_t* label;
            std::wstring value;
            std::wstring sub;
            COLORREF color;
        };

        Card cards[4];
        cards[0].label = L"SHIELD";
        cards[0].value = g_status.shield ? L"ONLINE" : L"OFFLINE";
        cards[0].color = g_status.shield ? (g_status.selftest ? kGreen : kAmber) : kMuted;
        if (g_status.shield)
        {
            cards[0].sub = g_status.selftest
                               ? Format(L"build %lu / offsets verified", g_status.shieldBuild)
                               : Format(L"build %lu / SELF-TEST FAILED", g_status.shieldBuild);
        }
        else
            cards[0].sub = L"driver not mapped";

        cards[1].label = L"GAME FOLDER";
        cards[1].value = g_status.gameFound ? L"FOUND" : L"MISSING";
        cards[1].color = g_status.gameFound ? kGreen : kRed;
        cards[1].sub = g_status.gameFound ? L"Steam library" : L"GTA5_Enhanced.exe absent";

        cards[2].label = L"BATTLEYE";
        cards[2].value = g_status.beRunning ? L"RUNNING" : L"STOPPED";
        cards[2].color = g_status.beRunning ? kAmber : kGreen;
        cards[2].sub = g_status.beRunning ? L"stop it before mapping" : L"clear to map";

        cards[3].label = L"GAME PROCESS";
        cards[3].value = g_status.gameRunning ? L"RUNNING" : L"CLOSED";
        cards[3].color = g_status.gameRunning ? kAmber : kMuted;
        cards[3].sub = g_status.gameRunning ? Format(L"pid %lu", g_status.gamePid)
                                            : L"start through the button";

        for (int i = 0; i < 4; i++)
        {
            const RECT& rect = g_layout.cards[i];
            Panel(dc, rect, kPanel, kBorder);
            PaintCornerTicks(dc, rect, 6, Mix(cards[i].color, kBorder, 55));

            // Segmented state bar on the leading edge: four cells, lit count is
            // the state (4 good/error, 2 warning, 1 idle), so the card reads
            // before the label does.
            const int lit = cards[i].color == kGreen || cards[i].color == kRed
                                ? 4
                                : (cards[i].color == kAmber ? 2 : 1);
            RECT bar = {rect.left, rect.top, rect.left + S(4), rect.bottom};
            PaintStateBar(dc, bar, 4, lit, cards[i].color, kBorder, true);

            RECT label = {rect.left + S(16), rect.top + S(12), rect.right - S(16),
                          rect.top + S(28)};
            TextTracked(dc, cards[i].label, label, g_labelFont, kMuted,
                        DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX, S(2));

            RECT value = {rect.left + S(16), rect.top + S(32), rect.right - S(14),
                          rect.top + S(54)};
            Text(dc, cards[i].value, value, g_valueFont, cards[i].color,
                 DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

            RECT sub = {rect.left + S(16), rect.top + S(55), rect.right - S(14),
                        rect.top + S(72)};
            Text(dc, cards[i].sub, sub, g_subFont, kDim,
                 DT_LEFT | DT_TOP | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
        }
    }

    void PaintLog(HDC dc)
    {
        const RECT& rect = g_layout.log;
        Panel(dc, rect, kLogBg, kBorder);
        PaintCornerTicks(dc, rect, 8, kBorderHi);

        const int padding = S(14);
        const int headerHeight = S(20);

        // Panel label and a live line counter, so the log reads as a console
        // rather than a text box.
        RECT header = {rect.left + padding, rect.top + S(9), rect.right - padding,
                       rect.top + S(9) + headerHeight};
        TextTracked(dc, L"LOG", header, g_labelFont, kMuted,
                    DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX, S(3));
        Text(dc, Format(L"%d", static_cast<int>(g_lines.size())), header, g_subFont, kDim,
             DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

        Hair(dc, rect.left + padding, rect.right - padding, rect.top + S(9) + headerHeight + S(4),
             kBorder);

        RECT inner = {rect.left + padding, rect.top + headerHeight + S(20), rect.right - padding,
                      rect.bottom - padding};

        const int lineHeight = S(18);
        const int innerHeight = static_cast<int>(inner.bottom) - static_cast<int>(inner.top);
        const int visible = std::max(1, innerHeight / lineHeight);

        const int total = static_cast<int>(g_lines.size());
        const int bottom = std::max(0, total - g_scroll);
        const int start = std::max(0, bottom - visible);

        int y = inner.top;
        for (int i = start; i < bottom; i++)
        {
            const std::wstring& line = g_lines[static_cast<size_t>(i)];
            RECT lineRect = {inner.left, y, inner.right, y + lineHeight};

            // Lines are "HH:MM:SS  message". The stamp drops to kDim so the
            // message is the thing the eye lands on. The prefix carries the
            // state: red for failure, accent for a result, muted for a note.
            const size_t split = line.find(L"  ");
            if (split != std::wstring::npos && split <= 9)
            {
                RECT stamp = lineRect;
                stamp.right = inner.left + S(74);
                Text(dc, line.substr(0, split), stamp, g_logFont, kDim,
                     DT_LEFT | DT_TOP | DT_SINGLELINE | DT_NOPREFIX);

                const std::wstring bodyText = line.substr(split + 2);
                COLORREF bodyColor = kLogText;
                if (bodyText.rfind(L"[-]", 0) == 0)
                    bodyColor = kRed;
                else if (bodyText.rfind(L"[!]", 0) == 0)
                    bodyColor = kAmber;
                else if (bodyText.rfind(L"[+]", 0) == 0)
                    bodyColor = kAccent;
                else if (bodyText.rfind(L"[*]", 0) == 0 || bodyText.rfind(L"[=]", 0) == 0 ||
                         bodyText.rfind(L"[i]", 0) == 0)
                    bodyColor = kMuted;

                RECT body = lineRect;
                body.left = inner.left + S(78);
                Text(dc, bodyText, body, g_logFont, bodyColor,
                     DT_LEFT | DT_TOP | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
            }
            else
            {
                Text(dc, line, lineRect, g_logFont, kLogText,
                     DT_LEFT | DT_TOP | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
            }

            y += lineHeight;
        }

        if (total == 0)
        {
            Text(dc, L"Idle. Map the shield, start the game, then INJECT.", inner,
                 g_logFont, kDim, DT_LEFT | DT_TOP | DT_SINGLELINE | DT_NOPREFIX);
        }
        else
        {
            // Block caret on the newest line while a job runs.
            const int caretY = y - lineHeight;
            if (g_busy.load() && caretY >= inner.top)
            {
                RECT caret = {inner.left - S(6), caretY + S(4), inner.left - S(2),
                              caretY + lineHeight - S(4)};
                Fill(dc, caret, kAccent);
            }
        }
    }

    bool Enabled(int button)
    {
        if (g_busy.load())
            return false;
        switch (button)
        {
        case 0:
            return g_status.gameFound && !g_status.gameRunning && !g_status.beRunning;
        case 1:
            return g_status.shield && g_status.selftest &&
                   g_shieldHandle != INVALID_HANDLE_VALUE && !g_status.gameRunning &&
                   !g_status.beRunning;
        case 2:
            return g_status.shield && g_shieldHandle != INVALID_HANDLE_VALUE &&
                   g_status.gameRunning && g_status.gamePid != 0;
        default:
            return true;
        }
    }

    // One line under the buttons: what the hovered or focused action does, and
    // when it cannot run, that it cannot. Keyboard legend when nothing is hot.
    std::wstring HintFor(int button)
    {
        static const wchar_t* kHints[4] = {
            L"Map be_shield.sys into the kernel, then run the self-test.",
            L"Start GTA5_Enhanced.exe through Steam.",
            L"Map YimMenuV2.dll into the running game through the shield.",
            L"Re-scan the device, the game folder and the process list."};
        if (button < 0 || button > 3)
            return L"Tab / Left / Right select\nEnter runs | F5 refresh\nR rain | Esc close";
        if (!Enabled(button))
            return std::wstring(kHints[button]) + L"  -  not available right now";
        return kHints[button];
    }

    void Paint(HWND window)
    {
        PAINTSTRUCT ps{};
        HDC dc = BeginPaint(window, &ps);

        RECT client{};
        GetClientRect(window, &client);

        HDC buffer = CreateCompatibleDC(dc);
        HBITMAP bitmap = CreateCompatibleBitmap(dc, client.right, client.bottom);
        const HGDIOBJ oldBitmap = SelectObject(buffer, bitmap);

        Fill(buffer, client, kBg);
        ComputeLayout(client, g_layout);

        // Header band first, then the rain over both it and the empty client:
        // the cards and log painted later cover the rain again.
        RECT band = {client.left, client.top, client.right, client.top + S(76)};
        Fill(buffer, band, kPanel);
        PaintScanlines(buffer, band);

        rain::Paint(buffer, client);

        // The action rail is a solid plate: rain stays in the margins and the
        // header, and the hint text never sits on a moving column.
        const int margin = S(22);
        const int railWidth = S(196);
        RECT rail = {margin - S(8), g_layout.primary.top - S(10),
                     margin + railWidth + S(8), client.bottom - margin + S(8)};
        Fill(buffer, rail, kBg);
        RECT railEdge = {rail.right - 1, rail.top, rail.right, rail.bottom};
        Fill(buffer, railEdge, kBorder);

        Hair(buffer, client.left, client.right, band.bottom - 1, kBorder);

        RECT mark = {client.left + S(22), client.top + S(18), client.left + S(260),
                     client.top + S(50)};
        TextTracked(buffer, L"BNNY", mark, g_titleFont, kAccent,
                    DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX, S(4));

        RECT markSub = {client.left + S(114), client.top + S(24), client.left + S(460),
                        client.top + S(46)};
        TextTracked(buffer, L"GTA V ENHANCED  /  BATTLE-EYE", markSub, g_labelFont, kMuted,
                    DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX, S(2));

        RECT state = {client.right - S(160), client.top + S(24), client.right - S(24),
                      client.top + S(46)};
        TextTracked(buffer, g_busy.load() ? L"WORKING" : L"STANDBY", state, g_labelFont,
                    g_busy.load() ? kAmber : kDim,
                    DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX, S(2));

        // Activity bar: a segment sweeping a short track under the state word.
        // A job can sit inside kdmapper for a minute; this is the only thing on
        // screen that proves the window is still turning over.
        if (g_busy.load())
        {
            RECT track = {client.right - S(160), client.top + S(52), client.right - S(24),
                          client.top + S(56)};
            Fill(buffer, track, kBorder);

            const int trackWidth = static_cast<int>(track.right - track.left);
            if (trackWidth > 0)
            {
                const int segment = std::min(trackWidth, std::max(S(24), trackWidth / 4));
                const int span = trackWidth - segment;
                const int cycle = span * 2;
                const int offset = cycle > 0 ? static_cast<int>((GetTickCount() / 12u) %
                                                                static_cast<DWORD>(cycle))
                                             : 0;
                const int x = offset <= span ? offset : cycle - offset;

                RECT bar = {track.left + x, track.top, track.left + x + segment, track.bottom};
                Fill(buffer, bar, kAmber);
            }
        }

        PaintCards(buffer);

        static const wchar_t* kLabels[4] = {L"MAP & VERIFY", L"LAUNCH GAME", L"INJECT",
                                            L"REFRESH"};
        const RECT* rects[4] = {&g_layout.primary, &g_layout.launch, &g_layout.inject,
                                &g_layout.refresh};
        for (int i = 0; i < 4; i++)
        {
            const bool enabled = Enabled(i);
            const bool pressed = enabled && g_pressed == i;

            // Pressed: the face drops two pixels into the plate and takes the
            // shadow on the top and left edge, so it reads held down rather
            // than merely hovered.
            RECT face = *rects[i];
            if (pressed)
            {
                face.left += S(1);
                face.top += S(2);
                face.right -= S(1);
                face.bottom -= S(1);
            }

            PaintButton(buffer, face, kLabels[i], i == 0, g_hover == i, g_focus == i, enabled);

            if (pressed)
            {
                RECT top = {face.left, face.top, face.right, face.top + S(2)};
                RECT left = {face.left, face.top, face.left + S(2), face.bottom};
                Fill(buffer, top, kBg);
                Fill(buffer, left, kBg);
            }
        }

        // Hint line: the hovered or focused action, or the keyboard legend.
        const int hintIndex = g_hover >= 0 ? g_hover : g_focus;
        Text(buffer, HintFor(hintIndex), g_layout.hint, g_subFont,
             hintIndex >= 0 && Enabled(hintIndex) ? kMuted : kDim,
             DT_LEFT | DT_TOP | DT_NOPREFIX | DT_WORDBREAK);

        PaintLog(buffer);

        BitBlt(dc, 0, 0, client.right, client.bottom, buffer, 0, 0, SRCCOPY);

        SelectObject(buffer, oldBitmap);
        DeleteObject(bitmap);
        DeleteDC(buffer);
        EndPaint(window, &ps);
    }

    // ------------------------------------------------------------------ events --
    int HitTest(POINT point)
    {
        const RECT* rects[4] = {&g_layout.primary, &g_layout.launch, &g_layout.inject,
                                &g_layout.refresh};
        for (int i = 0; i < 4; i++)
        {
            if (PtInRect(rects[i], point))
                return i;
        }
        return -1;
    }

    // Pointer affordance: hand on a live action, no-entry on a disabled one,
    // arrow everywhere else. Keeps "why did nothing happen" visible before the
    // click.
    const wchar_t* CursorFor(int hit)
    {
        if (hit < 0)
            return IDC_ARROW;
        return Enabled(hit) ? IDC_HAND : IDC_NO;
    }

    void Activate(int button)
    {
        if (!Enabled(button))
            return;

        if (button == 0)
        {
            UiLog(L"[*] map and verify requested");
            Trace(L"map and verify requested");
            StartJob(Job::MapVerify);
        }
        else if (button == 1)
        {
            UiLog(L"[*] launch requested");
            Trace(L"launch requested");
            StartJob(Job::Launch);
        }
        else if (button == 2)
        {
            UiLog(L"[*] inject requested");
            Trace(L"inject requested");
            StartJob(Job::Inject);
        }
        else
        {
            RefreshStatus();
            UiLog(L"[*] status refreshed");
            InvalidateRect(g_window, nullptr, FALSE);
        }
    }

    LRESULT CALLBACK WindowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
    {
        switch (message)
        {
        case WM_CREATE:
        {
            g_window = window;
            SetTimer(window, 1, 1500, nullptr);
            SetTimer(window, 2, 33, nullptr);
            return 0;
        }
        case WM_SIZE:
        {
            if (wParam != SIZE_MINIMIZED)
            {
                RECT client{};
                GetClientRect(window, &client);
                rain::Reset(client.right, client.bottom);
            }
            return 0;
        }
        case WM_TIMER:
        {
            if (wParam == 2)
            {
                if (rain::Enabled())
                    rain::Step();
                // The activity bar is driven by the clock, so the frame only
                // has to keep coming while a job is up.
                if (rain::Enabled() || g_busy.load())
                    InvalidateRect(window, nullptr, FALSE);
                return 0;
            }
            RefreshStatus();
            InvalidateRect(window, nullptr, FALSE);
            return 0;
        }
        case kMsgLog:
        {
            DrainInbox();
            g_scroll = 0;
            InvalidateRect(window, &g_layout.log, FALSE);
            return 0;
        }
        case kMsgDone:
        {
            g_busy = false;
            g_job = Job::None;
            DrainInbox();
            RefreshStatus();
            InvalidateRect(window, nullptr, FALSE);
            return 0;
        }
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT:
            Paint(window);
            return 0;
        case WM_MOUSEMOVE:
        {
            const POINT point = {GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            const int hover = HitTest(point);
            if (hover != g_hover)
            {
                g_hover = hover;
                InvalidateRect(window, nullptr, FALSE);
            }

            if (!g_tracking)
            {
                TRACKMOUSEEVENT track{};
                track.cbSize = sizeof(track);
                track.dwFlags = TME_LEAVE;
                track.hwndTrack = window;
                TrackMouseEvent(&track);
                g_tracking = true;
            }

            SetCursor(LoadCursorW(nullptr, CursorFor(hover)));
            return 0;
        }
        case WM_SETCURSOR:
        {
            if (LOWORD(lParam) == HTCLIENT)
            {
                POINT point{};
                GetCursorPos(&point);
                ScreenToClient(window, &point);
                SetCursor(LoadCursorW(nullptr, CursorFor(HitTest(point))));
                return TRUE;
            }
            break;
        }
        case WM_MOUSELEAVE:
        {
            g_tracking = false;
            if (g_hover != -1 || g_pressed != -1)
            {
                g_hover = -1;
                g_pressed = -1;
                InvalidateRect(window, nullptr, FALSE);
            }
            return 0;
        }
        case WM_LBUTTONDOWN:
        {
            const POINT point = {GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            const int hit = HitTest(point);
            if (hit >= 0 && Enabled(hit))
            {
                // The press is held, not fired: the action runs on release over
                // the same rect. Capture keeps the release coming back to this
                // window even when the cursor leaves it.
                g_pressed = hit;
                SetCapture(window);
                InvalidateRect(window, nullptr, FALSE);
            }
            return 0;
        }
        case WM_LBUTTONUP:
        {
            const POINT point = {GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            const int pressed = g_pressed;

            // Read the cursor first: ReleaseCapture posts WM_CAPTURECHANGED,
            // which clears g_pressed.
            if (GetCapture() == window)
                ReleaseCapture();
            g_pressed = -1;

            const int hover = HitTest(point);
            g_hover = hover;

            if (pressed >= 0 && hover == pressed)
                Activate(hover);

            SetCursor(LoadCursorW(nullptr, CursorFor(hover)));
            InvalidateRect(window, nullptr, FALSE);
            return 0;
        }
        case WM_CAPTURECHANGED:
        {
            if (g_pressed != -1)
            {
                g_pressed = -1;
                InvalidateRect(window, nullptr, FALSE);
            }
            return 0;
        }
        case WM_MOUSEWHEEL:
        {
            POINT point = {GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            ScreenToClient(window, &point);

            if (PtInRect(&g_layout.log, point))
            {
                const int delta = GET_WHEEL_DELTA_WPARAM(wParam) / WHEEL_DELTA;
                const int logHeight = static_cast<int>(g_layout.log.bottom) -
                                      static_cast<int>(g_layout.log.top) - S(28);
                const int visible = std::max(1, logHeight / S(18));
                const int maximum = std::max(0, static_cast<int>(g_lines.size()) - visible);
                g_scroll = std::max(0, std::min(maximum, g_scroll + delta * 3));
                InvalidateRect(window, &g_layout.log, FALSE);
            }
            return 0;
        }
        case WM_KEYDOWN:
        {
            const bool backward = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
            if (wParam == VK_LEFT || wParam == VK_RIGHT || wParam == VK_TAB)
            {
                // Walk the four buttons in visual order, skipping disabled ones
                // in the direction pressed. Shift+Tab goes back; Tab goes on.
                const int step = (wParam == VK_LEFT || (wParam == VK_TAB && backward)) ? -1 : 1;
                int index = g_focus;
                for (int i = 0; i < 4; i++)
                {
                    index = (index + step + 4) % 4;
                    if (Enabled(index))
                    {
                        g_focus = index;
                        break;
                    }
                }
                InvalidateRect(window, nullptr, FALSE);
            }
            else if (wParam == VK_RETURN || wParam == VK_SPACE)
            {
                Activate(g_focus >= 0 ? g_focus : 0);
            }
            else if (wParam == VK_F5)
            {
                Activate(3);
            }
            else if (wParam == 'R')
            {
                rain::SetEnabled(!rain::Enabled());
                InvalidateRect(window, nullptr, FALSE);
            }
            else if (wParam == VK_ESCAPE)
            {
                PostMessageW(window, WM_CLOSE, 0, 0);
            }
            return 0;
        }
        case WM_DPICHANGED:
        {
            SetDpi(HIWORD(wParam));
            RebuildFonts();
            const RECT* suggested = reinterpret_cast<const RECT*>(lParam);
            SetWindowPos(window, nullptr, suggested->left, suggested->top,
                         suggested->right - suggested->left, suggested->bottom - suggested->top,
                         SWP_NOZORDER | SWP_NOACTIVATE);
            InvalidateRect(window, nullptr, FALSE);
            return 0;
        }
        case WM_GETMINMAXINFO:
        {
            auto* info = reinterpret_cast<MINMAXINFO*>(lParam);
            info->ptMinTrackSize.x = S(800);
            info->ptMinTrackSize.y = S(560);
            return 0;
        }
        case WM_DESTROY:
        {
            g_shuttingDown = true;
            KillTimer(window, 1);
            KillTimer(window, 2);

            // The worker posts kMsgDone and exits on its own; every bounded
            // wait now checks the flag. Join before the process goes away so
            // the trace and the held device handle are closed in order.
            if (g_worker.joinable())
                g_worker.join();

            if (g_shieldHandle != INVALID_HANDLE_VALUE)
            {
                CloseHandle(g_shieldHandle);
                g_shieldHandle = INVALID_HANDLE_VALUE;
            }
            if (g_trace != INVALID_HANDLE_VALUE)
            {
                CloseHandle(g_trace);
                g_trace = INVALID_HANDLE_VALUE;
            }

            PostQuitMessage(0);
            return 0;
        }
        default:
            break;
        }

        return DefWindowProcW(window, message, wParam, lParam);
    }
}

    // ------------------------------------------------------------- check mode --
    bool WriteCheckReport(const std::wstring& path)
    {
        RefreshStatus();

        std::wstring report;
        report += L"BnnyUI preflight\n";
        report += L"elevated: " + std::wstring(IsElevated() ? L"yes" : L"no") + L"\n";
        report += L"driver:   " + g_driverPath + L" (" +
                  (FileExists(g_driverPath) ? std::to_wstring(FileSize(g_driverPath)) : L"missing") +
                  L")\n";
        report += L"menu:     " + g_menuPath + L" (" +
                  (FileExists(g_menuPath) ? std::to_wstring(FileSize(g_menuPath)) : L"missing") +
                  L")\n";
        report += L"shield:   " + std::wstring(g_status.shield ? L"online" : L"offline");
        if (g_status.shield)
            report += L" build " + std::to_wstring(g_status.shieldBuild) +
                      (g_status.shieldOffsetsMatch ? L" (offsets match)" : L" (offsets differ)");
        report += L"\n";
        report += L"game:     " +
                  (g_status.gameFound ? g_status.gameDir : std::wstring(L"not found")) + L"\n";
        report += L"process:  " +
                  (g_status.gameRunning ? L"running pid " + std::to_wstring(g_status.gamePid)
                                        : std::wstring(L"closed")) + L"\n";
        report += L"BEService:" + std::wstring(g_status.beRunning ? L" running" : L" stopped") +
                  L"\n";

        // The driver's own account of the map: Pings counts successful opens,
        // Hidden says the device left the namespace, Cloaked says the driver
        // object was unlinked, Unload says the driver ran its unload path.
        const std::wstring driverState = ReadDriverStatus();
        if (!driverState.empty())
            report += L"driver state: " + driverState + L"\n";

        HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                                  FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE)
            return false;

        const int bytes = WideCharToMultiByte(CP_UTF8, 0, report.c_str(), -1, nullptr, 0, nullptr,
                                              nullptr);
        if (bytes <= 1)
        {
            CloseHandle(file);
            return false;
        }

        std::string utf8(static_cast<size_t>(bytes - 1), '\0');
        WideCharToMultiByte(CP_UTF8, 0, report.c_str(), -1, utf8.data(), bytes, nullptr,
                            nullptr);

        DWORD written = 0;
        const bool ok = WriteFile(file, utf8.data(), static_cast<DWORD>(utf8.size()), &written,
                                  nullptr) != FALSE &&
                        written == utf8.size();
        if (ok)
            FlushFileBuffers(file);
        CloseHandle(file);
        return ok;
    }

    int WINAPI wWinMain(HINSTANCE instance, HINSTANCE previous, PWSTR commandLine, int show)
{
    UNREFERENCED_PARAMETER(previous);

    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

    int argc = 0;
    wchar_t** argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    const bool elevated = IsElevated();

    g_instance = instance;
    g_exeDir = ExeDirectory();
    g_driverPath = Join(g_exeDir, L"be_shield.sys");
    g_menuPath = Join(g_exeDir, L"YimMenuV2.dll");

    if (commandLine != nullptr && std::wstring(commandLine).find(L"--check") != std::wstring::npos)
    {
        if (argv != nullptr)
            LocalFree(argv);
        return WriteCheckReport(Join(g_exeDir, L"BnnyUI.check.txt")) ? 0 : 1;
    }

    if (!elevated)
    {
        if (argv != nullptr && RelaunchElevated(argc, argv))
        {
            LocalFree(argv);
            return 0;
        }
    }

    // Opened after the check branch. OPEN_ALWAYS plus FILE_APPEND_DATA keeps
    // every prior session in the file: a fresh launch must not destroy the
    // evidence from the run that failed.
    g_trace = CreateFileW(Join(g_exeDir, L"BnnyUI.trace.log").c_str(), FILE_APPEND_DATA,
                          FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_ALWAYS,
                          FILE_ATTRIBUTE_NORMAL, nullptr);
    Trace(L"session start");

    if (argv != nullptr)
        LocalFree(argv);

    StartUpdater();
    SetDpi(static_cast<int>(GetDpiForSystem()));

    WNDCLASSEXW windowClass{};
    windowClass.cbSize = sizeof(windowClass);
    windowClass.style = CS_HREDRAW | CS_VREDRAW;
    windowClass.lpfnWndProc = WindowProc;
    windowClass.hInstance = instance;
    windowClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    windowClass.lpszClassName = kWindowClass;
    windowClass.hIcon = LoadIconW(nullptr, IDI_APPLICATION);

    if (!RegisterClassExW(&windowClass))
        return 1;

    RECT frame = {0, 0, S(900), S(620)};
    AdjustWindowRectEx(&frame, WS_OVERLAPPEDWINDOW, FALSE, 0);

    HWND window = CreateWindowExW(0, kWindowClass, L"BnnyMenu",
                                  WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
                                  CW_USEDEFAULT, CW_USEDEFAULT,
                                  frame.right - frame.left, frame.bottom - frame.top,
                                  nullptr, nullptr, instance, nullptr);
    if (window == nullptr)
        return 1;

    const BOOL dark = TRUE;
    DwmSetWindowAttribute(window, 20, &dark, sizeof(dark));
    DwmSetWindowAttribute(window, 19, &dark, sizeof(dark));

    RebuildFonts();

    // Rain is decoration: if the system asks for no animations, it starts off.
    BOOL animations = TRUE;
    SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &animations, 0);
    rain::SetEnabled(animations != FALSE);

    RefreshStatus();

    UiLog(elevated ? L"[+] elevated session" : L"[!] not elevated, mapping will fail");
    UiLog(L"[+] game folder: " + (g_status.gameDir.empty() ? std::wstring(L"not found")
                                                           : g_status.gameDir));
    UiLog(L"[+] shield: " + std::wstring(g_status.shield ? L"online" : L"offline"));

    if (!elevated)
        UiLog(L"[!] UAC was declined; close and run again as administrator");

    ShowWindow(window, show);
    // Some builds only pick the dark caption up once the frame exists. The
    // caption colour pair (35/36) then pins the frame to the palette instead
    // of trusting the system theme.
    DwmSetWindowAttribute(window, 20, &dark, sizeof(dark));
    DwmSetWindowAttribute(window, 19, &dark, sizeof(dark));
    const COLORREF captionColor = kPanel;
    const COLORREF captionText = kText;
    DwmSetWindowAttribute(window, 35, &captionColor, sizeof(captionColor));
    DwmSetWindowAttribute(window, 36, &captionText, sizeof(captionText));
    UpdateWindow(window);

    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0)
    {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    return static_cast<int>(msg.wParam);
}
