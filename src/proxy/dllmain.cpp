// Bnny version.dll proxy for GTA V Enhanced.
// Loaded by GTA5_Enhanced.exe before BattlEye arms the process.
// Opens the be_shield driver, hides itself and YimMenuV2.dll from module scans,
// then spawns the menu entry.

#include <windows.h>
#include <psapi.h>
#include <strsafe.h>
#include "../menu_core/be_shield/include/shared.h"

#pragma comment(lib, "psapi.lib")

// Full forwarder set for winmm.dll — generated from dumpbin /exports of
// C:\Windows\System32\winmm.dll (Windows 11 26200). Companion file
// winmm_orig.dll is a renamed copy of the system winmm.dll placed next
// to this proxy in the game folder.
#pragma comment(linker, "/EXPORT:CloseDriver=winmm_orig.CloseDriver")
#pragma comment(linker, "/EXPORT:DefDriverProc=winmm_orig.DefDriverProc")
#pragma comment(linker, "/EXPORT:DriverCallback=winmm_orig.DriverCallback")
#pragma comment(linker, "/EXPORT:DrvGetModuleHandle=winmm_orig.DrvGetModuleHandle")
#pragma comment(linker, "/EXPORT:GetDriverModuleHandle=winmm_orig.GetDriverModuleHandle")
#pragma comment(linker, "/EXPORT:OpenDriver=winmm_orig.OpenDriver")
#pragma comment(linker, "/EXPORT:PlaySound=winmm_orig.PlaySound")
#pragma comment(linker, "/EXPORT:PlaySoundA=winmm_orig.PlaySoundA")
#pragma comment(linker, "/EXPORT:PlaySoundW=winmm_orig.PlaySoundW")
#pragma comment(linker, "/EXPORT:SendDriverMessage=winmm_orig.SendDriverMessage")
#pragma comment(linker, "/EXPORT:WOW32DriverCallback=winmm_orig.WOW32DriverCallback")
#pragma comment(linker, "/EXPORT:WOW32ResolveMultiMediaHandle=winmm_orig.WOW32ResolveMultiMediaHandle")
#pragma comment(linker, "/EXPORT:WOWAppExit=winmm_orig.WOWAppExit")
#pragma comment(linker, "/EXPORT:auxGetDevCapsA=winmm_orig.auxGetDevCapsA")
#pragma comment(linker, "/EXPORT:auxGetDevCapsW=winmm_orig.auxGetDevCapsW")
#pragma comment(linker, "/EXPORT:auxGetNumDevs=winmm_orig.auxGetNumDevs")
#pragma comment(linker, "/EXPORT:auxGetVolume=winmm_orig.auxGetVolume")
#pragma comment(linker, "/EXPORT:auxOutMessage=winmm_orig.auxOutMessage")
#pragma comment(linker, "/EXPORT:auxSetVolume=winmm_orig.auxSetVolume")
#pragma comment(linker, "/EXPORT:joyConfigChanged=winmm_orig.joyConfigChanged")
#pragma comment(linker, "/EXPORT:joyGetDevCapsA=winmm_orig.joyGetDevCapsA")
#pragma comment(linker, "/EXPORT:joyGetDevCapsW=winmm_orig.joyGetDevCapsW")
#pragma comment(linker, "/EXPORT:joyGetNumDevs=winmm_orig.joyGetNumDevs")
#pragma comment(linker, "/EXPORT:joyGetPos=winmm_orig.joyGetPos")
#pragma comment(linker, "/EXPORT:joyGetPosEx=winmm_orig.joyGetPosEx")
#pragma comment(linker, "/EXPORT:joyGetThreshold=winmm_orig.joyGetThreshold")
#pragma comment(linker, "/EXPORT:joyReleaseCapture=winmm_orig.joyReleaseCapture")
#pragma comment(linker, "/EXPORT:joySetCapture=winmm_orig.joySetCapture")
#pragma comment(linker, "/EXPORT:joySetThreshold=winmm_orig.joySetThreshold")
#pragma comment(linker, "/EXPORT:mciDriverNotify=winmm_orig.mciDriverNotify")
#pragma comment(linker, "/EXPORT:mciDriverYield=winmm_orig.mciDriverYield")
#pragma comment(linker, "/EXPORT:mciExecute=winmm_orig.mciExecute")
#pragma comment(linker, "/EXPORT:mciFreeCommandResource=winmm_orig.mciFreeCommandResource")
#pragma comment(linker, "/EXPORT:mciGetCreatorTask=winmm_orig.mciGetCreatorTask")
#pragma comment(linker, "/EXPORT:mciGetDeviceIDA=winmm_orig.mciGetDeviceIDA")
#pragma comment(linker, "/EXPORT:mciGetDeviceIDFromElementIDA=winmm_orig.mciGetDeviceIDFromElementIDA")
#pragma comment(linker, "/EXPORT:mciGetDeviceIDFromElementIDW=winmm_orig.mciGetDeviceIDFromElementIDW")
#pragma comment(linker, "/EXPORT:mciGetDeviceIDW=winmm_orig.mciGetDeviceIDW")
#pragma comment(linker, "/EXPORT:mciGetDriverData=winmm_orig.mciGetDriverData")
#pragma comment(linker, "/EXPORT:mciGetErrorStringA=winmm_orig.mciGetErrorStringA")
#pragma comment(linker, "/EXPORT:mciGetErrorStringW=winmm_orig.mciGetErrorStringW")
#pragma comment(linker, "/EXPORT:mciGetYieldProc=winmm_orig.mciGetYieldProc")
#pragma comment(linker, "/EXPORT:mciLoadCommandResource=winmm_orig.mciLoadCommandResource")
#pragma comment(linker, "/EXPORT:mciSendCommandA=winmm_orig.mciSendCommandA")
#pragma comment(linker, "/EXPORT:mciSendCommandW=winmm_orig.mciSendCommandW")
#pragma comment(linker, "/EXPORT:mciSendStringA=winmm_orig.mciSendStringA")
#pragma comment(linker, "/EXPORT:mciSendStringW=winmm_orig.mciSendStringW")
#pragma comment(linker, "/EXPORT:mciSetDriverData=winmm_orig.mciSetDriverData")
#pragma comment(linker, "/EXPORT:mciSetYieldProc=winmm_orig.mciSetYieldProc")
#pragma comment(linker, "/EXPORT:midiConnect=winmm_orig.midiConnect")
#pragma comment(linker, "/EXPORT:midiDisconnect=winmm_orig.midiDisconnect")
#pragma comment(linker, "/EXPORT:midiInAddBuffer=winmm_orig.midiInAddBuffer")
#pragma comment(linker, "/EXPORT:midiInClose=winmm_orig.midiInClose")
#pragma comment(linker, "/EXPORT:midiInGetDevCapsA=winmm_orig.midiInGetDevCapsA")
#pragma comment(linker, "/EXPORT:midiInGetDevCapsW=winmm_orig.midiInGetDevCapsW")
#pragma comment(linker, "/EXPORT:midiInGetErrorTextA=winmm_orig.midiInGetErrorTextA")
#pragma comment(linker, "/EXPORT:midiInGetErrorTextW=winmm_orig.midiInGetErrorTextW")
#pragma comment(linker, "/EXPORT:midiInGetID=winmm_orig.midiInGetID")
#pragma comment(linker, "/EXPORT:midiInGetNumDevs=winmm_orig.midiInGetNumDevs")
#pragma comment(linker, "/EXPORT:midiInMessage=winmm_orig.midiInMessage")
#pragma comment(linker, "/EXPORT:midiInOpen=winmm_orig.midiInOpen")
#pragma comment(linker, "/EXPORT:midiInPrepareHeader=winmm_orig.midiInPrepareHeader")
#pragma comment(linker, "/EXPORT:midiInReset=winmm_orig.midiInReset")
#pragma comment(linker, "/EXPORT:midiInStart=winmm_orig.midiInStart")
#pragma comment(linker, "/EXPORT:midiInStop=winmm_orig.midiInStop")
#pragma comment(linker, "/EXPORT:midiInUnprepareHeader=winmm_orig.midiInUnprepareHeader")
#pragma comment(linker, "/EXPORT:midiOutCacheDrumPatches=winmm_orig.midiOutCacheDrumPatches")
#pragma comment(linker, "/EXPORT:midiOutCachePatches=winmm_orig.midiOutCachePatches")
#pragma comment(linker, "/EXPORT:midiOutClose=winmm_orig.midiOutClose")
#pragma comment(linker, "/EXPORT:midiOutGetDevCapsA=winmm_orig.midiOutGetDevCapsA")
#pragma comment(linker, "/EXPORT:midiOutGetDevCapsW=winmm_orig.midiOutGetDevCapsW")
#pragma comment(linker, "/EXPORT:midiOutGetErrorTextA=winmm_orig.midiOutGetErrorTextA")
#pragma comment(linker, "/EXPORT:midiOutGetErrorTextW=winmm_orig.midiOutGetErrorTextW")
#pragma comment(linker, "/EXPORT:midiOutGetID=winmm_orig.midiOutGetID")
#pragma comment(linker, "/EXPORT:midiOutGetNumDevs=winmm_orig.midiOutGetNumDevs")
#pragma comment(linker, "/EXPORT:midiOutGetVolume=winmm_orig.midiOutGetVolume")
#pragma comment(linker, "/EXPORT:midiOutLongMsg=winmm_orig.midiOutLongMsg")
#pragma comment(linker, "/EXPORT:midiOutMessage=winmm_orig.midiOutMessage")
#pragma comment(linker, "/EXPORT:midiOutOpen=winmm_orig.midiOutOpen")
#pragma comment(linker, "/EXPORT:midiOutPrepareHeader=winmm_orig.midiOutPrepareHeader")
#pragma comment(linker, "/EXPORT:midiOutReset=winmm_orig.midiOutReset")
#pragma comment(linker, "/EXPORT:midiOutSetVolume=winmm_orig.midiOutSetVolume")
#pragma comment(linker, "/EXPORT:midiOutShortMsg=winmm_orig.midiOutShortMsg")
#pragma comment(linker, "/EXPORT:midiOutUnprepareHeader=winmm_orig.midiOutUnprepareHeader")
#pragma comment(linker, "/EXPORT:midiStreamClose=winmm_orig.midiStreamClose")
#pragma comment(linker, "/EXPORT:midiStreamOpen=winmm_orig.midiStreamOpen")
#pragma comment(linker, "/EXPORT:midiStreamOut=winmm_orig.midiStreamOut")
#pragma comment(linker, "/EXPORT:midiStreamPause=winmm_orig.midiStreamPause")
#pragma comment(linker, "/EXPORT:midiStreamPosition=winmm_orig.midiStreamPosition")
#pragma comment(linker, "/EXPORT:midiStreamProperty=winmm_orig.midiStreamProperty")
#pragma comment(linker, "/EXPORT:midiStreamRestart=winmm_orig.midiStreamRestart")
#pragma comment(linker, "/EXPORT:midiStreamStop=winmm_orig.midiStreamStop")
#pragma comment(linker, "/EXPORT:mixerClose=winmm_orig.mixerClose")
#pragma comment(linker, "/EXPORT:mixerGetControlDetailsA=winmm_orig.mixerGetControlDetailsA")
#pragma comment(linker, "/EXPORT:mixerGetControlDetailsW=winmm_orig.mixerGetControlDetailsW")
#pragma comment(linker, "/EXPORT:mixerGetDevCapsA=winmm_orig.mixerGetDevCapsA")
#pragma comment(linker, "/EXPORT:mixerGetDevCapsW=winmm_orig.mixerGetDevCapsW")
#pragma comment(linker, "/EXPORT:mixerGetID=winmm_orig.mixerGetID")
#pragma comment(linker, "/EXPORT:mixerGetLineControlsA=winmm_orig.mixerGetLineControlsA")
#pragma comment(linker, "/EXPORT:mixerGetLineControlsW=winmm_orig.mixerGetLineControlsW")
#pragma comment(linker, "/EXPORT:mixerGetLineInfoA=winmm_orig.mixerGetLineInfoA")
#pragma comment(linker, "/EXPORT:mixerGetLineInfoW=winmm_orig.mixerGetLineInfoW")
#pragma comment(linker, "/EXPORT:mixerGetNumDevs=winmm_orig.mixerGetNumDevs")
#pragma comment(linker, "/EXPORT:mixerMessage=winmm_orig.mixerMessage")
#pragma comment(linker, "/EXPORT:mixerOpen=winmm_orig.mixerOpen")
#pragma comment(linker, "/EXPORT:mixerSetControlDetails=winmm_orig.mixerSetControlDetails")
#pragma comment(linker, "/EXPORT:mmDrvInstall=winmm_orig.mmDrvInstall")
#pragma comment(linker, "/EXPORT:mmGetCurrentTask=winmm_orig.mmGetCurrentTask")
#pragma comment(linker, "/EXPORT:mmTaskBlock=winmm_orig.mmTaskBlock")
#pragma comment(linker, "/EXPORT:mmTaskCreate=winmm_orig.mmTaskCreate")
#pragma comment(linker, "/EXPORT:mmTaskSignal=winmm_orig.mmTaskSignal")
#pragma comment(linker, "/EXPORT:mmTaskYield=winmm_orig.mmTaskYield")
#pragma comment(linker, "/EXPORT:mmioAdvance=winmm_orig.mmioAdvance")
#pragma comment(linker, "/EXPORT:mmioAscend=winmm_orig.mmioAscend")
#pragma comment(linker, "/EXPORT:mmioClose=winmm_orig.mmioClose")
#pragma comment(linker, "/EXPORT:mmioCreateChunk=winmm_orig.mmioCreateChunk")
#pragma comment(linker, "/EXPORT:mmioDescend=winmm_orig.mmioDescend")
#pragma comment(linker, "/EXPORT:mmioFlush=winmm_orig.mmioFlush")
#pragma comment(linker, "/EXPORT:mmioGetInfo=winmm_orig.mmioGetInfo")
#pragma comment(linker, "/EXPORT:mmioInstallIOProcA=winmm_orig.mmioInstallIOProcA")
#pragma comment(linker, "/EXPORT:mmioInstallIOProcW=winmm_orig.mmioInstallIOProcW")
#pragma comment(linker, "/EXPORT:mmioOpenA=winmm_orig.mmioOpenA")
#pragma comment(linker, "/EXPORT:mmioOpenW=winmm_orig.mmioOpenW")
#pragma comment(linker, "/EXPORT:mmioRead=winmm_orig.mmioRead")
#pragma comment(linker, "/EXPORT:mmioRenameA=winmm_orig.mmioRenameA")
#pragma comment(linker, "/EXPORT:mmioRenameW=winmm_orig.mmioRenameW")
#pragma comment(linker, "/EXPORT:mmioSeek=winmm_orig.mmioSeek")
#pragma comment(linker, "/EXPORT:mmioSendMessage=winmm_orig.mmioSendMessage")
#pragma comment(linker, "/EXPORT:mmioSetBuffer=winmm_orig.mmioSetBuffer")
#pragma comment(linker, "/EXPORT:mmioSetInfo=winmm_orig.mmioSetInfo")
#pragma comment(linker, "/EXPORT:mmioStringToFOURCCA=winmm_orig.mmioStringToFOURCCA")
#pragma comment(linker, "/EXPORT:mmioStringToFOURCCW=winmm_orig.mmioStringToFOURCCW")
#pragma comment(linker, "/EXPORT:mmioWrite=winmm_orig.mmioWrite")
#pragma comment(linker, "/EXPORT:mmsystemGetVersion=winmm_orig.mmsystemGetVersion")
#pragma comment(linker, "/EXPORT:sndPlaySoundA=winmm_orig.sndPlaySoundA")
#pragma comment(linker, "/EXPORT:sndPlaySoundW=winmm_orig.sndPlaySoundW")
#pragma comment(linker, "/EXPORT:timeBeginPeriod=winmm_orig.timeBeginPeriod")
#pragma comment(linker, "/EXPORT:timeEndPeriod=winmm_orig.timeEndPeriod")
#pragma comment(linker, "/EXPORT:timeGetDevCaps=winmm_orig.timeGetDevCaps")
#pragma comment(linker, "/EXPORT:timeGetSystemTime=winmm_orig.timeGetSystemTime")
#pragma comment(linker, "/EXPORT:timeGetTime=winmm_orig.timeGetTime")
#pragma comment(linker, "/EXPORT:timeKillEvent=winmm_orig.timeKillEvent")
#pragma comment(linker, "/EXPORT:timeSetEvent=winmm_orig.timeSetEvent")
#pragma comment(linker, "/EXPORT:waveInAddBuffer=winmm_orig.waveInAddBuffer")
#pragma comment(linker, "/EXPORT:waveInClose=winmm_orig.waveInClose")
#pragma comment(linker, "/EXPORT:waveInGetDevCapsA=winmm_orig.waveInGetDevCapsA")
#pragma comment(linker, "/EXPORT:waveInGetDevCapsW=winmm_orig.waveInGetDevCapsW")
#pragma comment(linker, "/EXPORT:waveInGetErrorTextA=winmm_orig.waveInGetErrorTextA")
#pragma comment(linker, "/EXPORT:waveInGetErrorTextW=winmm_orig.waveInGetErrorTextW")
#pragma comment(linker, "/EXPORT:waveInGetID=winmm_orig.waveInGetID")
#pragma comment(linker, "/EXPORT:waveInGetNumDevs=winmm_orig.waveInGetNumDevs")
#pragma comment(linker, "/EXPORT:waveInGetPosition=winmm_orig.waveInGetPosition")
#pragma comment(linker, "/EXPORT:waveInMessage=winmm_orig.waveInMessage")
#pragma comment(linker, "/EXPORT:waveInOpen=winmm_orig.waveInOpen")
#pragma comment(linker, "/EXPORT:waveInPrepareHeader=winmm_orig.waveInPrepareHeader")
#pragma comment(linker, "/EXPORT:waveInReset=winmm_orig.waveInReset")
#pragma comment(linker, "/EXPORT:waveInStart=winmm_orig.waveInStart")
#pragma comment(linker, "/EXPORT:waveInStop=winmm_orig.waveInStop")
#pragma comment(linker, "/EXPORT:waveInUnprepareHeader=winmm_orig.waveInUnprepareHeader")
#pragma comment(linker, "/EXPORT:waveOutBreakLoop=winmm_orig.waveOutBreakLoop")
#pragma comment(linker, "/EXPORT:waveOutClose=winmm_orig.waveOutClose")
#pragma comment(linker, "/EXPORT:waveOutGetDevCapsA=winmm_orig.waveOutGetDevCapsA")
#pragma comment(linker, "/EXPORT:waveOutGetDevCapsW=winmm_orig.waveOutGetDevCapsW")
#pragma comment(linker, "/EXPORT:waveOutGetErrorTextA=winmm_orig.waveOutGetErrorTextA")
#pragma comment(linker, "/EXPORT:waveOutGetErrorTextW=winmm_orig.waveOutGetErrorTextW")
#pragma comment(linker, "/EXPORT:waveOutGetID=winmm_orig.waveOutGetID")
#pragma comment(linker, "/EXPORT:waveOutGetNumDevs=winmm_orig.waveOutGetNumDevs")
#pragma comment(linker, "/EXPORT:waveOutGetPitch=winmm_orig.waveOutGetPitch")
#pragma comment(linker, "/EXPORT:waveOutGetPlaybackRate=winmm_orig.waveOutGetPlaybackRate")
#pragma comment(linker, "/EXPORT:waveOutGetPosition=winmm_orig.waveOutGetPosition")
#pragma comment(linker, "/EXPORT:waveOutGetVolume=winmm_orig.waveOutGetVolume")
#pragma comment(linker, "/EXPORT:waveOutMessage=winmm_orig.waveOutMessage")
#pragma comment(linker, "/EXPORT:waveOutOpen=winmm_orig.waveOutOpen")
#pragma comment(linker, "/EXPORT:waveOutPause=winmm_orig.waveOutPause")
#pragma comment(linker, "/EXPORT:waveOutPrepareHeader=winmm_orig.waveOutPrepareHeader")
#pragma comment(linker, "/EXPORT:waveOutReset=winmm_orig.waveOutReset")
#pragma comment(linker, "/EXPORT:waveOutRestart=winmm_orig.waveOutRestart")
#pragma comment(linker, "/EXPORT:waveOutSetPitch=winmm_orig.waveOutSetPitch")
#pragma comment(linker, "/EXPORT:waveOutSetPlaybackRate=winmm_orig.waveOutSetPlaybackRate")
#pragma comment(linker, "/EXPORT:waveOutSetVolume=winmm_orig.waveOutSetVolume")
#pragma comment(linker, "/EXPORT:waveOutUnprepareHeader=winmm_orig.waveOutUnprepareHeader")
#pragma comment(linker, "/EXPORT:waveOutWrite=winmm_orig.waveOutWrite")

static HMODULE g_self = nullptr;

// The game process has no console and the menu may never initialise, so the
// proxy writes its own account of the device open to %TEMP%\bnny_proxy.log.
static void LogProxy(const wchar_t* text)
{
    wchar_t path[MAX_PATH] = {};
    if (!GetTempPathW(MAX_PATH, path))
        return;

    StringCchCatW(path, MAX_PATH, L"bnny_proxy.log");

    HANDLE file = CreateFileW(path, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                              OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE)
        return;

    SYSTEMTIME now{};
    GetLocalTime(&now);

    wchar_t line[512] = {};
    StringCchPrintfW(line, 512, L"%02u:%02u:%02u.%03u pid=%lu %s\r\n", now.wHour, now.wMinute,
                     now.wSecond, now.wMilliseconds, GetCurrentProcessId(), text);

    DWORD written = 0;
    WriteFile(file, line, static_cast<DWORD>(lstrlenW(line) * sizeof(wchar_t)), &written, nullptr);
    CloseHandle(file);
}

static bool ModuleSize(HMODULE module, uint64_t& size)
{
    MODULEINFO info{};
    if (!GetModuleInformation(GetCurrentProcess(), module, &info, sizeof(info)))
        return false;
    size = info.SizeOfImage;
    return true;
}

static bool HideModuleViaShield(HANDLE device, HMODULE module)
{
    if (device == INVALID_HANDLE_VALUE || !module)
        return false;
    uint64_t size = 0;
    if (!ModuleSize(module, size))
        return false;
    MC_RANGE range{};
    range.pid = GetCurrentProcessId();
    range.base = reinterpret_cast<uint64_t>(module);
    range.size = size;
    DWORD returned = 0;
    return DeviceIoControl(device, MC_IOCTL_HIDE_MODULE, &range, sizeof(range),
               nullptr, 0, &returned, nullptr) != FALSE;
}

// The device name exists only from a publish until the menu cloaks. Steam
// starts the game from its own process, so the launcher's held handle is never
// inherited here: the only route is the name. Wait for the launcher to publish
// it rather than loading the menu into an unprotected process.
// attempts = 0 means one look, no wait. The launcher normally maps the driver
// before the game starts, so the wait is only for the race where it is still
// mapping; on a shieldless box there is nothing to wait for and ten seconds of
// dead time becomes a frozen splash.
static HANDLE OpenShield(int attempts)
{
    DWORD error = ERROR_FILE_NOT_FOUND;

    for (int attempt = 0; ; ++attempt)
    {
        HANDLE device = CreateFileW(MC_CLIENT_PATH, GENERIC_READ | GENERIC_WRITE,
            FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
        if (device != INVALID_HANDLE_VALUE)
            return device;

        error = GetLastError();
        if (error != ERROR_FILE_NOT_FOUND || attempt >= attempts)
            break;
        Sleep(250);
    }

    SetLastError(error);
    return INVALID_HANDLE_VALUE;
}

static bool ShieldlessRequested()
{
    wchar_t path[MAX_PATH] = {};
    GetModuleFileNameW(g_self, path, MAX_PATH);

    for (int i = lstrlenW(path) - 1; i >= 0; --i)
    {
        if (path[i] == L'\\')
        {
            path[i + 1] = 0;
            break;
        }
    }

    lstrcatW(path, L"BnnyShieldless.flag");
    return GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES;
}

static DWORD WINAPI LoadMenu(LPVOID)
{
    // The marker is the launcher's decision, read before the device open so a
    // shieldless box does not pay the wait for a driver it will never see.
    const bool shieldlessRequested = ShieldlessRequested();
    HANDLE device = OpenShield(shieldlessRequested ? 0 : 40);
    bool shieldless = false;

    wchar_t host[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, host, MAX_PATH);

    wchar_t line[512] = {};
    if (device == INVALID_HANDLE_VALUE)
    {
        // No shield normally means an unprotected module, and a clean session
        // beats a kicked one. BnnyBoot --no-shield writes the marker for a
        // machine where the provider cannot load; the menu is worth more than
        // the hide there.
        if (!shieldlessRequested)
        {
            const DWORD error = GetLastError();
            StringCchPrintfW(line, 512, L"host=%ls shield unavailable (%lu); menu not loaded",
                             host, error);
            LogProxy(line);
            return 0;
        }

        shieldless = true;
        StringCchPrintfW(line, 512,
                         L"host=%ls shield unavailable (%lu); shieldless flag set, loading unprotected",
                         host, GetLastError());
        LogProxy(line);
    }

    if (device != INVALID_HANDLE_VALUE)
    {
        StringCchPrintfW(line, 512, L"host=%ls device open ok: handle=%p", host, device);
        LogProxy(line);
    }

    // Hide the proxy itself before anything else runs.
    if (!shieldless)
        LogProxy(HideModuleViaShield(device, g_self) ? L"proxy hidden" : L"proxy hide failed");

    wchar_t path[MAX_PATH] = {};
    GetModuleFileNameW(g_self, path, MAX_PATH);
    for (int i = lstrlenW(path) - 1; i >= 0; --i)
    {
        if (path[i] == L'\\')
        {
            path[i + 1] = 0;
            break;
        }
    }
    lstrcatW(path, L"YimMenuV2.dll");

    HMODULE menu = LoadLibraryW(path);
    StringCchPrintfW(line, 512, L"menu load: module=%p error=%lu", menu,
                     menu ? 0u : GetLastError());
    LogProxy(line);

    if (!shieldless)
        LogProxy(HideModuleViaShield(device, menu) ? L"menu hidden" : L"menu hide failed");

    if (device != INVALID_HANDLE_VALUE)
        CloseHandle(device);
    return 0;
}

BOOL WINAPI DllMain(HINSTANCE h, DWORD r, LPVOID)
{
    if (r == DLL_PROCESS_ATTACH)
    {
        g_self = h;
        DisableThreadLibraryCalls(h);
        HANDLE t = CreateThread(nullptr, 0, LoadMenu, nullptr, 0, nullptr);
        if (t)
            CloseHandle(t);
    }
    return TRUE;
}
