// main.cpp — Bnny loader: manual-map injector front end for YimMenuV2.
// Pure Win32/GDI. No runtime or framework dependencies beyond the VC runtime.

#include <windows.h>
#include <windowsx.h>
#include <commdlg.h>
#include <dwmapi.h>
#include <psapi.h>
#include <tlhelp32.h>
#include <shellapi.h>
#include <uxtheme.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cwchar>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "injector.hpp"
#include "shared.h"

#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "msimg32.lib")
#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "comdlg32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "uxtheme.lib")
#pragma comment(lib, "psapi.lib")

namespace
{
	// ---------------------------------------------------------------- theme --
	constexpr COLORREF kBg = RGB(8, 10, 14);
	constexpr COLORREF kSidebar = RGB(12, 15, 20);
	constexpr COLORREF kCard = RGB(19, 24, 32);
	constexpr COLORREF kCardHover = RGB(24, 30, 40);
	constexpr COLORREF kBorder = RGB(34, 42, 55);
	constexpr COLORREF kText = RGB(232, 236, 243);
	constexpr COLORREF kMuted = RGB(132, 142, 158);
	constexpr COLORREF kFaint = RGB(84, 94, 110);
	constexpr COLORREF kGood = RGB(52, 211, 153);
	constexpr COLORREF kBad = RGB(248, 113, 113);
	constexpr COLORREF kWarn = RGB(251, 191, 36);
	constexpr COLORREF kAccent = RGB(124, 58, 237);
	constexpr COLORREF kAccent2 = RGB(219, 39, 119);
	constexpr COLORREF kEditBg = RGB(13, 17, 23);

	constexpr wchar_t kClassName[] = L"BnnyLoaderWnd";
	constexpr wchar_t kTitle[] = L"Bnny — GTA V Enhanced";

	constexpr int kDesignW = 900;
	constexpr int kDesignH = 580;

	constexpr UINT kMsgResult = WM_APP + 1;
	constexpr UINT kMsgDriver = WM_APP + 2;

	enum ControlId
	{
		kIdNone = 0,
		kIdRefresh,
		kIdBrowse,
		kIdInject,
		kIdDriver
	};

	// ---------------------------------------------------------------- state --
	HINSTANCE g_instance = nullptr;
	HWND g_window = nullptr;
	HWND g_dllEdit = nullptr;
	HWND g_logEdit = nullptr;
	HFONT g_fontLogo = nullptr;
	HFONT g_fontH1 = nullptr;
	HFONT g_fontH2 = nullptr;
	HFONT g_fontBody = nullptr;
	HFONT g_fontSmall = nullptr;
	HFONT g_fontMono = nullptr;
	HBRUSH g_editBrush = nullptr;
	int g_dpi = 96;
	int g_scalePct = 100;

	bool g_driverActive = false;
	bool g_driverHidden = false;
	HANDLE g_device = INVALID_HANDLE_VALUE;
	std::wstring g_driverDetail;
	DWORD g_gamePid = 0;
	std::wstring g_gameName;
	std::wstring g_lastLog;
	bool g_injecting = false;
	int g_hover = kIdNone;

	struct Layout
	{
		RECT sidebar{};
		RECT gameRow{};
		RECT driverRow{};
		RECT refresh{};
		RECT dllCard{};
		RECT dllEdit{};
		RECT browse{};
		RECT inject{};
		RECT log{};
		RECT targetCard{};
	};

	int S(int value)
	{
		return MulDiv(value, g_dpi, 96);
	}

	Layout ComputeLayout(int width, int height)
	{
		const int sidebarW = S(232);
		const int pad = S(26);
		const int mainX = sidebarW + pad;
		const int mainW = width - mainX - pad;

		Layout l{};
		l.sidebar = {0, 0, sidebarW, height};
		l.gameRow = {S(16), S(146), sidebarW - S(32), S(64)};
		l.driverRow = {S(16), S(214), sidebarW - S(32), S(64)};

		l.targetCard = {mainX, S(96), mainX + mainW, S(188)};
		l.refresh = {l.targetCard.right - S(118), S(122), l.targetCard.right - S(20), S(158)};

		l.dllCard = {mainX, S(200), mainX + mainW, S(292)};
		l.browse = {l.dllCard.right - S(124), S(242), l.dllCard.right - S(20), S(278)};
		l.dllEdit = {mainX + S(20), S(242), l.browse.left - S(10), S(278)};

		l.inject = {mainX, S(308), mainX + mainW, S(362)};
		l.log = {mainX, S(404), mainX + mainW, height - S(28)};
		return l;
	}

	// ------------------------------------------------------------- utilities --
	std::wstring ExeDirectory()
	{
		wchar_t path[MAX_PATH]{};
		GetModuleFileNameW(nullptr, path, MAX_PATH);
		std::wstring full(path);
		const size_t slash = full.find_last_of(L"\\/");
		return slash == std::wstring::npos ? L"." : full.substr(0, slash);
	}

	std::wstring JoinPath(const std::wstring& a, const std::wstring& b)
	{
		if (a.empty())
			return b;
		if (a.back() == L'\\' || a.back() == L'/')
			return a + b;
		return a + L"\\" + b;
	}

	std::wstring FullPath(const std::wstring& path)
	{
		wchar_t buffer[MAX_PATH * 2]{};
		const DWORD length = GetFullPathNameW(path.c_str(), MAX_PATH * 2, buffer, nullptr);
		return length > 0 ? std::wstring(buffer, length) : path;
	}

	std::wstring BaseName(const std::wstring& path)
	{
		const size_t slash = path.find_last_of(L"\\/");
		return slash == std::wstring::npos ? path : path.substr(slash + 1);
	}

	bool FileExists(const std::wstring& path)
	{
		const DWORD attr = GetFileAttributesW(path.c_str());
		return attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY) == 0;
	}

	std::wstring FindDefaultDll()
	{
		const std::wstring dir = ExeDirectory();
		const wchar_t* candidates[] = {
		    L"YimMenuV2.dll",
		    L"..\\YimMenuV2.dll",
		    L"..\\..\\YimMenuV2\\bin\\YimMenuV2.dll",
		    L"..\\..\\..\\YimMenuV2\\bin\\YimMenuV2.dll",
		};

		for (const wchar_t* candidate : candidates)
		{
			const std::wstring path = FullPath(JoinPath(dir, candidate));
			if (FileExists(path))
				return path;
		}
		return FullPath(JoinPath(dir, L"YimMenuV2.dll"));
	}

	std::wstring FindProxyDll()
	{
		const std::wstring dir = ExeDirectory();
		const wchar_t* candidates[] = {
		    L"winmm.dll",
		    L"proxy\\winmm.dll",
		    L"..\\proxy\\build\\Release\\winmm.dll",
		    L"..\\..\\proxy\\build\\Release\\winmm.dll",
		    L"..\\..\\..\\proxy\\build\\Release\\winmm.dll",
		};

		for (const wchar_t* candidate : candidates)
		{
			const std::wstring path = FullPath(JoinPath(dir, candidate));
			if (FileExists(path))
				return path;
		}
		return {};
	}

	std::wstring ProcessImagePath(DWORD pid)
	{
		HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
		if (!process)
			return {};

		wchar_t path[MAX_PATH * 2]{};
		DWORD size = MAX_PATH * 2;
		const BOOL ok = QueryFullProcessImageNameW(process, 0, path, &size);
		CloseHandle(process);
		return ok ? std::wstring(path, size) : std::wstring{};
	}

	std::wstring DirectoryOf(const std::wstring& path)
	{
		const size_t slash = path.find_last_of(L"\\/");
		return slash == std::wstring::npos ? std::wstring{} : path.substr(0, slash);
	}

	std::wstring FindDriverSys()
	{
		const std::wstring dir = ExeDirectory();
		const wchar_t* candidates[] = {
		    L"be_shield.sys",
		    L"..\\be_shield.sys",
		    L"..\\..\\menu_core\\be_shield\\bin\\be_shield.sys",
		    L"..\\..\\..\\menu_core\\be_shield\\bin\\be_shield.sys",
		};

		for (const wchar_t* candidate : candidates)
		{
			const std::wstring path = FullPath(JoinPath(dir, candidate));
			if (FileExists(path))
				return path;
		}
		return {};
	}

	std::wstring EditText(HWND edit)
	{
		const int length = GetWindowTextLengthW(edit);
		std::wstring text(static_cast<size_t>(length) + 1, L'\0');
		GetWindowTextW(edit, text.data(), length + 1);
		text.resize(static_cast<size_t>(length));
		return text;
	}

	void AppendLogFile(const std::wstring& entry)
	{
		wchar_t temp[MAX_PATH]{};
		if (!GetTempPathW(MAX_PATH, temp))
			return;

		const std::wstring path = std::wstring(temp) + L"opencode\\bnny_loader.log";
		HANDLE file = CreateFileW(path.c_str(), FILE_APPEND_DATA,
		    FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL,
		    nullptr);
		if (file == INVALID_HANDLE_VALUE)
			return;

		const int bytes = WideCharToMultiByte(CP_UTF8, 0, entry.c_str(), -1, nullptr, 0, nullptr,
		    nullptr);
		if (bytes > 1)
		{
			std::string utf8(static_cast<size_t>(bytes), '\0');
			WideCharToMultiByte(CP_UTF8, 0, entry.c_str(), -1, utf8.data(), bytes, nullptr,
			    nullptr);
			utf8.resize(static_cast<size_t>(bytes - 1));
			DWORD written = 0;
			WriteFile(file, utf8.data(), static_cast<DWORD>(utf8.size()), &written, nullptr);
		}
		CloseHandle(file);
	}

	void AppendLog(const std::wstring& line)
	{
		SYSTEMTIME time{};
		GetLocalTime(&time);
		wchar_t stamp[32]{};
		swprintf_s(stamp, L"[%02u:%02u:%02u] ", time.wHour, time.wMinute, time.wSecond);

		std::wstring entry = stamp + line + L"\r\n";
		AppendLogFile(entry);

		if (!g_logEdit)
			return;

		const int end = GetWindowTextLengthW(g_logEdit);
		SendMessageW(g_logEdit, EM_SETSEL, static_cast<WPARAM>(end), static_cast<LPARAM>(end));
		SendMessageW(g_logEdit, EM_REPLACESEL, FALSE, reinterpret_cast<LPARAM>(entry.c_str()));
		SendMessageW(g_logEdit, EM_SCROLLCARET, 0, 0);
		g_lastLog = line;
	}

	bool IsElevated()
	{
		HANDLE token = nullptr;
		if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token))
			return false;
		TOKEN_ELEVATION elevation{};
		DWORD size = sizeof(elevation);
		const bool elevated = GetTokenInformation(token, TokenElevation, &elevation,
		                          sizeof(elevation), &size) != FALSE &&
		    elevation.TokenIsElevated != 0;
		CloseHandle(token);
		return elevated;
	}

	void EnableDebugPrivilege()
	{
		HANDLE token = nullptr;
		if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &token))
			return;

		LUID luid{};
		if (LookupPrivilegeValueW(nullptr, SE_DEBUG_NAME, &luid))
		{
			TOKEN_PRIVILEGES privileges{};
			privileges.PrivilegeCount = 1;
			privileges.Privileges[0].Luid = luid;
			privileges.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
			AdjustTokenPrivileges(token, FALSE, &privileges, sizeof(privileges), nullptr, nullptr);
		}
		CloseHandle(token);
	}

	// ------------------------------------------------------------- detection --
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

		if (enhanced)
		{
			name = L"GTA5_Enhanced.exe";
			return enhanced;
		}
		if (legacy)
		{
			name = L"GTA5.exe";
			return legacy;
		}
		name.clear();
		return 0;
	}

	bool PingDevice(std::wstring& detail)
	{
		MC_PING ping{};
		ping.magic = MC_MAGIC;
		ping.version = MC_VERSION;

		DWORD returned = 0;
		if (!DeviceIoControl(g_device, MC_IOCTL_PING, &ping, sizeof(ping), &ping, sizeof(ping),
		        &returned, nullptr))
		{
			detail = L"ping failed: " + bnny::FormatWin32Error(GetLastError());
			return false;
		}
		if (returned != sizeof(ping) || ping.magic != MC_MAGIC)
		{
			detail = L"protocol mismatch";
			return false;
		}
		if ((ping.flags & 1u) == 0)
		{
			detail = L"unsupported Windows build " + std::to_wstring(ping.build);
			return false;
		}

		detail = L"build " + std::to_wstring(ping.build);
		return true;
	}

	bool PingDriver(std::wstring& detail)
	{
		if (g_device == INVALID_HANDLE_VALUE)
		{
			g_device = CreateFileW(MC_CLIENT_PATH, GENERIC_READ | GENERIC_WRITE,
			    FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
			if (g_device == INVALID_HANDLE_VALUE)
			{
				const DWORD error = GetLastError();
				detail = error == ERROR_FILE_NOT_FOUND ? L"device not loaded"
				                                       : bnny::FormatWin32Error(error);
				return false;
			}

			if (!PingDevice(detail))
			{
				CloseHandle(g_device);
				g_device = INVALID_HANDLE_VALUE;
				return false;
			}

			// Unlink the driver from the kernel list, but keep the device name.
			// The in-game proxy and the menu still have to open the device; only
			// the menu's own cloak deletes the name. Cloaking here makes their
			// open fail with ERROR_FILE_NOT_FOUND (2).
			DWORD returned = 0;
			if (DeviceIoControl(g_device, MC_IOCTL_HIDE_DRIVER, nullptr, 0, nullptr, 0, &returned,
			        nullptr))
			{
				g_driverHidden = true;
				detail += L", driver unlinked, device open";
			}
			else
			{
				detail += L", driver hide failed: " + bnny::FormatWin32Error(GetLastError());
			}
			return true;
		}

		return PingDevice(detail);
	}

	void RefreshStatus(bool announce)
	{
		const DWORD previousPid = g_gamePid;
		const bool previousDriver = g_driverActive;

		std::wstring name;
		g_gamePid = FindGameProcess(name);
		g_gameName = name;

		std::wstring detail;
		g_driverActive = PingDriver(detail);
		g_driverDetail = detail;

		if (!g_driverActive)
			g_driverHidden = false;
		else if (!previousDriver && announce && g_driverHidden)
			AppendLog(L"Shield driver unlinked; device name kept for the menu.");

		if (announce && g_gamePid != 0 && previousPid == 0)
			AppendLog(L"Detected " + g_gameName + L" (PID " + std::to_wstring(g_gamePid) + L").");
		if (announce && g_gamePid == 0 && previousPid != 0)
			AppendLog(L"Game process exited.");

		if (g_driverActive != previousDriver && announce)
			AppendLog(g_driverActive ? L"Shield device is active. (" + detail + L")"
			                         : L"Shield device went offline: " + detail);

		if (g_gamePid != previousPid || g_driverActive != previousDriver)
			InvalidateRect(g_window, nullptr, FALSE);
	}

	// ---------------------------------------------------------------- drawing --
	void FillRound(HDC dc, const RECT& rect, int radius, COLORREF fill, COLORREF border, bool drawBorder)
	{
		HBRUSH brush = CreateSolidBrush(fill);
		HPEN pen = CreatePen(PS_SOLID, 1, border);
		HGDIOBJ oldBrush = SelectObject(dc, brush);
		HGDIOBJ oldPen = SelectObject(dc, drawBorder ? pen : GetStockObject(NULL_PEN));
		RoundRect(dc, rect.left, rect.top, rect.right, rect.bottom, radius, radius);
		SelectObject(dc, oldBrush);
		SelectObject(dc, oldPen);
		DeleteObject(brush);
		DeleteObject(pen);
	}

	void FillRectColor(HDC dc, const RECT& rect, COLORREF color)
	{
		HBRUSH brush = CreateSolidBrush(color);
		FillRect(dc, &rect, brush);
		DeleteObject(brush);
	}

	void DrawTextIn(HDC dc, const RECT& rect, const std::wstring& text, HFONT font,
	    COLORREF color, UINT flags)
	{
		HGDIOBJ old = SelectObject(dc, font);
		SetBkMode(dc, TRANSPARENT);
		SetTextColor(dc, color);
		RECT copy = rect;
		DrawTextW(dc, text.c_str(), static_cast<int>(text.size()), &copy, flags);
		SelectObject(dc, old);
	}

	void DrawDot(HDC dc, int x, int y, int radius, COLORREF color)
	{
		HBRUSH brush = CreateSolidBrush(color);
		HPEN pen = CreatePen(PS_SOLID, 1, color);
		HGDIOBJ oldBrush = SelectObject(dc, brush);
		HGDIOBJ oldPen = SelectObject(dc, pen);
		Ellipse(dc, x - radius, y - radius, x + radius, y + radius);
		SelectObject(dc, oldBrush);
		SelectObject(dc, oldPen);
		DeleteObject(brush);
		DeleteObject(pen);
	}

	void DrawGradientBar(HDC dc, const RECT& rect)
	{
		TRIVERTEX vertices[2]{};
		vertices[0].x = rect.left;
		vertices[0].y = rect.top;
		vertices[0].Red = static_cast<USHORT>(GetRValue(kAccent) << 8);
		vertices[0].Green = static_cast<USHORT>(GetGValue(kAccent) << 8);
		vertices[0].Blue = static_cast<USHORT>(GetBValue(kAccent) << 8);
		vertices[0].Alpha = 0xff00;
		vertices[1].x = rect.right;
		vertices[1].y = rect.bottom;
		vertices[1].Red = static_cast<USHORT>(GetRValue(kAccent2) << 8);
		vertices[1].Green = static_cast<USHORT>(GetGValue(kAccent2) << 8);
		vertices[1].Blue = static_cast<USHORT>(GetBValue(kAccent2) << 8);
		vertices[1].Alpha = 0xff00;

		GRADIENT_RECT gradient{0, 1};
		GradientFill(dc, vertices, 2, &gradient, 1, GRADIENT_FILL_RECT_H);
	}

	void PaintSidebar(HDC dc, const Layout& l)
	{
		FillRectColor(dc, l.sidebar, kSidebar);

		RECT logo{l.sidebar.left + S(26), S(28), l.sidebar.right - S(16), S(74)};
		DrawTextIn(dc, logo, L"BNNY", g_fontLogo, kText, DT_LEFT | DT_SINGLELINE | DT_VCENTER);

		RECT tag{l.sidebar.left + S(27), S(74), l.sidebar.right - S(16), S(96)};
		DrawTextIn(dc, tag, L"GTA V ENHANCED", g_fontSmall, kMuted, DT_LEFT | DT_SINGLELINE);

		RECT bar{l.sidebar.left + S(27), S(104), l.sidebar.left + S(119), S(107)};
		DrawGradientBar(dc, bar);

		// Game status
		RECT gameLabel{l.sidebar.left + S(28), S(128), l.sidebar.right - S(20), S(144)};
		DrawTextIn(dc, gameLabel, L"GAME", g_fontSmall, kFaint, DT_LEFT | DT_SINGLELINE);

		RECT gameValue{l.sidebar.left + S(28), S(148), l.sidebar.right - S(20), S(170)};
		DrawTextIn(dc, gameValue, g_gamePid ? L"Detected" : L"Not running", g_fontBody,
		    g_gamePid ? kGood : kBad, DT_LEFT | DT_SINGLELINE);
		DrawDot(dc, l.sidebar.left + S(180), S(160), S(4), g_gamePid ? kGood : kBad);

		RECT gameSub{l.sidebar.left + S(28), S(172), l.sidebar.right - S(20), S(192)};
		DrawTextIn(dc, gameSub,
		    g_gamePid ? g_gameName + L" · " + std::to_wstring(g_gamePid) : L"start GTA V Enhanced",
		    g_fontSmall, kMuted, DT_LEFT | DT_SINGLELINE | DT_END_ELLIPSIS);

		// Driver status, clickable
		if (g_hover == kIdDriver && !g_driverActive)
			FillRound(dc, l.driverRow, S(10), kCardHover, kBorder, false);

		RECT driverLabel{l.sidebar.left + S(28), S(196), l.sidebar.right - S(20), S(212)};
		DrawTextIn(dc, driverLabel, L"SHIELD DRIVER", g_fontSmall, kFaint,
		    DT_LEFT | DT_SINGLELINE);

		RECT driverValue{l.sidebar.left + S(28), S(216), l.sidebar.right - S(20), S(238)};
		DrawTextIn(dc, driverValue, g_driverActive ? L"Active" : L"Offline", g_fontBody,
		    g_driverActive ? kGood : kWarn, DT_LEFT | DT_SINGLELINE);
		DrawDot(dc, l.sidebar.left + S(180), S(228), S(4), g_driverActive ? kGood : kWarn);

		RECT driverSub{l.sidebar.left + S(28), S(240), l.sidebar.right - S(20), S(260)};
		DrawTextIn(dc, driverSub,
		    g_driverActive ? g_driverDetail
		                   : (g_hover == kIdDriver ? L"click to install / start" : L"click to load"),
		    g_fontSmall, kMuted, DT_LEFT | DT_SINGLELINE | DT_END_ELLIPSIS);

		// BattlEye note
		RECT beLabel{l.sidebar.left + S(28), S(284), l.sidebar.right - S(20), S(300)};
		DrawTextIn(dc, beLabel, L"BATTLEYE", g_fontSmall, kFaint, DT_LEFT | DT_SINGLELINE);
		RECT beValue{l.sidebar.left + S(28), S(304), l.sidebar.right - S(20), S(326)};
		DrawTextIn(dc, beValue, L"Enabled", g_fontBody, kGood, DT_LEFT | DT_SINGLELINE);
		DrawDot(dc, l.sidebar.left + S(180), S(316), S(4), kGood);
		RECT beSub{l.sidebar.left + S(28), S(328), l.sidebar.right - S(20), S(348)};
		DrawTextIn(dc, beSub, L"left untouched", g_fontSmall, kMuted, DT_LEFT | DT_SINGLELINE);

		// Footer
		RECT foot{l.sidebar.left + S(28), l.sidebar.bottom - S(66), l.sidebar.right - S(20),
		    l.sidebar.bottom - S(44)};
		DrawTextIn(dc, foot, L"MANUAL MAP · THREAD HIJACK", g_fontSmall, kFaint,
		    DT_LEFT | DT_SINGLELINE);

		RECT admin{l.sidebar.left + S(28), l.sidebar.bottom - S(42), l.sidebar.right - S(20),
		    l.sidebar.bottom - S(20)};
		DrawTextIn(dc, admin, IsElevated() ? L"elevated" : L"standard user", g_fontSmall,
		    IsElevated() ? kMuted : kWarn, DT_LEFT | DT_SINGLELINE);
	}

	void PaintMain(HDC dc, const Layout& l, int width, int height)
	{
		const int mainX = l.targetCard.left;

		RECT title{mainX, S(26), width - S(26), S(66)};
		DrawTextIn(dc, title, L"Inject", g_fontH1, kText, DT_LEFT | DT_SINGLELINE);

		RECT subtitle{mainX, S(66), width - S(26), S(86)};
		DrawTextIn(dc, subtitle, L"Manual-map YimMenuV2 into GTA V Enhanced",
		    g_fontBody, kMuted, DT_LEFT | DT_SINGLELINE);

		// Target card
		FillRound(dc, l.targetCard, S(12), kCard, kBorder, true);
		RECT targetLabel{l.targetCard.left + S(20), S(110), l.targetCard.right - S(20), S(126)};
		DrawTextIn(dc, targetLabel, L"TARGET PROCESS", g_fontSmall, kFaint,
		    DT_LEFT | DT_SINGLELINE);

		RECT targetName{l.targetCard.left + S(20), S(130), l.refresh.left - S(10), S(160)};
		DrawTextIn(dc, targetName, g_gamePid ? g_gameName : L"GTA5_Enhanced.exe", g_fontH2,
		    g_gamePid ? kText : kMuted, DT_LEFT | DT_SINGLELINE | DT_END_ELLIPSIS);

		RECT targetSub{l.targetCard.left + S(20), S(160), l.refresh.left - S(10), S(178)};
		DrawTextIn(dc, targetSub,
		    g_gamePid ? L"PID " + std::to_wstring(g_gamePid) + L" · x64 · ready"
		              : L"not running · launch the game first",
		    g_fontSmall, g_gamePid ? kGood : kMuted, DT_LEFT | DT_SINGLELINE);

		// Refresh button
		const bool refreshHover = g_hover == kIdRefresh;
		FillRound(dc, l.refresh, S(8), refreshHover ? kCardHover : kEditBg, kBorder, true);
		DrawTextIn(dc, l.refresh, L"REFRESH", g_fontSmall,
		    refreshHover ? kText : kMuted, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

		// DLL card
		FillRound(dc, l.dllCard, S(12), kCard, kBorder, true);
		RECT dllLabel{l.dllCard.left + S(20), S(214), l.dllCard.right - S(20), S(230)};
		DrawTextIn(dc, dllLabel, L"MODULE", g_fontSmall, kFaint, DT_LEFT | DT_SINGLELINE);

		RECT dllBorder{l.dllEdit.left - 1, l.dllEdit.top - 1, l.dllEdit.right + 1,
		    l.dllEdit.bottom + 1};
		FillRound(dc, dllBorder, S(8), kBorder, kBorder, false);

		const bool browseHover = g_hover == kIdBrowse;
		FillRound(dc, l.browse, S(8), browseHover ? kCardHover : kEditBg, kBorder, true);
		DrawTextIn(dc, l.browse, L"BROWSE", g_fontSmall,
		    browseHover ? kText : kMuted, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

		// Inject button
		RECT inject = l.inject;
		if (g_injecting)
		{
			FillRound(dc, inject, S(10), kCard, kBorder, true);
			RECT bar{inject.left, inject.bottom - S(3), inject.right, inject.bottom};
			DrawGradientBar(dc, bar);
			DrawTextIn(dc, inject, L"INJECTING…", g_fontH2, kMuted,
			    DT_CENTER | DT_VCENTER | DT_SINGLELINE);
		}
		else
		{
			COLORREF start = kAccent;
			COLORREF end = kAccent2;
			if (g_hover != kIdInject)
			{
				start = RGB(GetRValue(start) * 3 / 4, GetGValue(start) * 3 / 4,
				    GetBValue(start) * 3 / 4);
				end = RGB(GetRValue(end) * 3 / 4, GetGValue(end) * 3 / 4,
				    GetBValue(end) * 3 / 4);
			}

			TRIVERTEX vertices[2]{};
			vertices[0].x = inject.left;
			vertices[0].y = inject.top;
			vertices[0].Red = GetRValue(start) << 8;
			vertices[0].Green = GetGValue(start) << 8;
			vertices[0].Blue = GetBValue(start) << 8;
			vertices[0].Alpha = 0xff00;
			vertices[1].x = inject.right;
			vertices[1].y = inject.bottom;
			vertices[1].Red = GetRValue(end) << 8;
			vertices[1].Green = GetGValue(end) << 8;
			vertices[1].Blue = GetBValue(end) << 8;
			vertices[1].Alpha = 0xff00;
			GRADIENT_RECT gradient{0, 1};

			HRGN region = CreateRoundRectRgn(inject.left, inject.top, inject.right + 1,
			    inject.bottom + 1, S(10), S(10));
			SelectClipRgn(dc, region);
			GradientFill(dc, vertices, 2, &gradient, 1, GRADIENT_FILL_RECT_H);
			SelectClipRgn(dc, nullptr);
			DeleteObject(region);

			DrawTextIn(dc, inject, L"INJECT  →", g_fontH2, RGB(255, 255, 255),
			    DT_CENTER | DT_VCENTER | DT_SINGLELINE);
		}

		// Log
		RECT logLabel{mainX, S(380), width - S(26), S(398)};
		DrawTextIn(dc, logLabel, L"SESSION LOG", g_fontSmall, kFaint,
		    DT_LEFT | DT_SINGLELINE);

		RECT logBorder{l.log.left - 1, l.log.top - 1, l.log.right + 1, l.log.bottom + 1};
		FillRound(dc, logBorder, S(10), kBorder, kBorder, false);

		RECT foot{mainX, height - S(24), width - S(26), height - S(6)};
		DrawTextIn(dc, foot,
		    IsElevated() ? L"ready · shield hides the module before init"
		                 : L"standard user · run as administrator for injection",
		    g_fontSmall, IsElevated() ? kFaint : kWarn, DT_LEFT | DT_SINGLELINE);
	}

	void Paint(HWND hwnd)
	{
		PAINTSTRUCT ps{};
		HDC dc = BeginPaint(hwnd, &ps);

		RECT client{};
		GetClientRect(hwnd, &client);
		const int width = client.right;
		const int height = client.bottom;
		const Layout layout = ComputeLayout(width, height);

		HDC memory = CreateCompatibleDC(dc);
		HBITMAP bitmap = CreateCompatibleBitmap(dc, width, height);
		HGDIOBJ oldBitmap = SelectObject(memory, bitmap);

		FillRectColor(memory, client, kBg);
		PaintSidebar(memory, layout);
		PaintMain(memory, layout, width, height);

		// 1px divider between sidebar and main
		RECT divider{layout.sidebar.right, 0, layout.sidebar.right + 1, height};
		FillRectColor(memory, divider, kBorder);

		BitBlt(dc, 0, 0, width, height, memory, 0, 0, SRCCOPY);

		SelectObject(memory, oldBitmap);
		DeleteObject(bitmap);
		DeleteDC(memory);
		EndPaint(hwnd, &ps);
	}

	// ------------------------------------------------------------- actions --
	void SaveDllPath()
	{
		HKEY key = nullptr;
		if (RegCreateKeyExW(HKEY_CURRENT_USER, L"Software\\Bnny\\Loader", 0, nullptr, 0,
		        KEY_WRITE, nullptr, &key, nullptr) != ERROR_SUCCESS)
			return;

		const std::wstring path = EditText(g_dllEdit);
		RegSetValueExW(key, L"DllPath", 0, REG_SZ,
		    reinterpret_cast<const BYTE*>(path.c_str()),
		    static_cast<DWORD>((path.size() + 1) * sizeof(wchar_t)));
		RegCloseKey(key);
	}

	void LoadDllPath()
	{
		wchar_t buffer[MAX_PATH * 2]{};
		DWORD size = sizeof(buffer);
		DWORD type = 0;
		HKEY key = nullptr;

		if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Bnny\\Loader", 0, KEY_READ, &key) ==
		    ERROR_SUCCESS)
		{
			if (RegQueryValueExW(key, L"DllPath", nullptr, &type,
			        reinterpret_cast<BYTE*>(buffer), &size) == ERROR_SUCCESS &&
			    type == REG_SZ)
			{
				RegCloseKey(key);
				SetWindowTextW(g_dllEdit, buffer);
				return;
			}
			RegCloseKey(key);
		}

		SetWindowTextW(g_dllEdit, FindDefaultDll().c_str());
	}

	void BrowseDll()
	{
		wchar_t file[MAX_PATH * 2]{};
		wcsncpy_s(file, EditText(g_dllEdit).c_str(), _TRUNCATE);

		OPENFILENAMEW dialog{};
		dialog.lStructSize = sizeof(dialog);
		dialog.hwndOwner = g_window;
		dialog.lpstrFilter = L"Dynamic libraries (*.dll)\0*.dll\0All files (*.*)\0*.*\0";
		dialog.lpstrFile = file;
		dialog.nMaxFile = MAX_PATH * 2;
		dialog.lpstrTitle = L"Select the module to inject";
		dialog.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;

		if (GetOpenFileNameW(&dialog))
		{
			SetWindowTextW(g_dllEdit, file);
			SaveDllPath();
			AppendLog(L"Module set: " + FullPath(file));
		}
	}

	// Deploys the version.dll proxy, a renamed Windows version.dll, and the
	// menu module into the GTA V Enhanced folder. The game's own loader pulls
	// version.dll on startup before BattlEye arms, so no runtime injection
	// is attempted here. Requires GTA V Enhanced to be running once so we
	// can read its install path, or an existing side-by-side deployment.
	void StartInject()
	{
		if (g_injecting)
			return;

		std::wstring name;
		const DWORD pid = FindGameProcess(name);
		g_gamePid = pid;
		g_gameName = name;

		if (!pid)
		{
			AppendLog(L"Cannot deploy: start GTA V Enhanced once so the loader can read its install path.");
			InvalidateRect(g_window, nullptr, FALSE);
			return;
		}

		const std::wstring menu = FullPath(EditText(g_dllEdit));
		if (!FileExists(menu))
		{
			AppendLog(L"Cannot deploy: menu module not found at " + menu);
			return;
		}

		if (BaseName(menu) != L"YimMenuV2.dll")
			AppendLog(L"Warning: expected YimMenuV2.dll, deploying " + BaseName(menu) + L".");

		const std::wstring proxy = FindProxyDll();
		if (proxy.empty())
		{
			AppendLog(L"Cannot deploy: winmm.dll (proxy) not found next to the loader or in proxy\\build\\Release.");
			return;
		}

		const std::wstring imagePath = ProcessImagePath(pid);
		if (imagePath.empty())
		{
			AppendLog(L"Cannot deploy: QueryFullProcessImageNameW failed on game PID " + std::to_wstring(pid) + L".");
			return;
		}

		const std::wstring gameDir = DirectoryOf(imagePath);
		if (gameDir.empty())
		{
			AppendLog(L"Cannot deploy: could not resolve install folder from " + imagePath);
			return;
		}

		SaveDllPath();
		g_injecting = true;
		InvalidateRect(g_window, nullptr, FALSE);
		AppendLog(L"Deploying proxy flow into " + gameDir + L"…");

		std::thread([gameDir, menu, proxy]() {
			std::wstring error;
			bool ok = true;

			const std::wstring dstProxy = JoinPath(gameDir, L"winmm.dll");
			const std::wstring dstOrig = JoinPath(gameDir, L"winmm_orig.dll");
			const std::wstring dstMenu = JoinPath(gameDir, L"YimMenuV2.dll");
			const std::wstring srcOrig = L"C:\\Windows\\System32\\winmm.dll";

			if (ok && !CopyFileW(srcOrig.c_str(), dstOrig.c_str(), FALSE))
			{
				error = L"copy winmm_orig.dll failed: " + bnny::FormatWin32Error(GetLastError());
				ok = false;
			}
			if (ok && !CopyFileW(proxy.c_str(), dstProxy.c_str(), FALSE))
			{
				error = L"copy proxy winmm.dll failed: " + bnny::FormatWin32Error(GetLastError());
				ok = false;
			}
			if (ok && !CopyFileW(menu.c_str(), dstMenu.c_str(), FALSE))
			{
				error = L"copy YimMenuV2.dll failed: " + bnny::FormatWin32Error(GetLastError());
				ok = false;
			}

			auto* payload = new std::wstring(ok ? gameDir : error);
			PostMessageW(g_window, kMsgResult, ok ? 1 : 0,
			    reinterpret_cast<LPARAM>(payload));
		}).detach();
	}

	void LoadDriver()
	{
		if (g_driverActive)
		{
			AppendLog(L"Shield device already active (" + g_driverDetail + L").");
			return;
		}

		const std::wstring sys = FindDriverSys();
		if (sys.empty())
		{
			AppendLog(L"be_shield.sys not found next to the loader or in menu_core\\be_shield\\bin.");
			return;
		}

		AppendLog(L"Installing shield driver: " + sys);

		std::thread([sys]() {
			std::wstring message;
			bool ok = false;

			SC_HANDLE manager = OpenSCManagerW(nullptr, nullptr,
			    SC_MANAGER_CREATE_SERVICE | SC_MANAGER_CONNECT);
			if (!manager)
			{
				message = L"OpenSCManager failed: " + bnny::FormatWin32Error(GetLastError()) +
				    L" (run as administrator)";
			}
			else
			{
				SC_HANDLE service = CreateServiceW(manager, L"BnnyShield7C31",
				    L"Bnny Shield", SERVICE_START | SERVICE_QUERY_STATUS | DELETE,
				    SERVICE_KERNEL_DRIVER, SERVICE_DEMAND_START, SERVICE_ERROR_NORMAL,
				    sys.c_str(), nullptr, nullptr, nullptr, nullptr, nullptr);

				if (!service && GetLastError() == ERROR_SERVICE_EXISTS)
					service = OpenServiceW(manager, L"BnnyShield7C31",
					    SERVICE_START | SERVICE_QUERY_STATUS);

				if (!service)
				{
					message = L"service open/create failed: " +
					    bnny::FormatWin32Error(GetLastError());
				}
				else
				{
					if (!StartServiceW(service, 0, nullptr))
					{
						const DWORD error = GetLastError();
						message = error == ERROR_SERVICE_ALREADY_RUNNING
						    ? L"driver service is already running"
						    : L"StartService failed: " + bnny::FormatWin32Error(error);
					}
					else
					{
						ok = true;
						message = L"driver service started";
					}
					CloseServiceHandle(service);
				}
				CloseServiceHandle(manager);
			}

			std::wstring detail;
			const bool ping = PingDriver(detail);
			if (ok && ping)
				message = L"shield device online (" + detail + L")";
			else if (ok)
				message += L" but device ping failed: " + detail;
			else if (ping)
			{
				ok = true;
				message = L"shield device online (" + detail + L")";
			}

			PostMessageW(g_window, kMsgDriver, ok ? 1 : 0,
			    reinterpret_cast<LPARAM>(new std::wstring(message)));
		}).detach();
	}

	// ---------------------------------------------------------------- window --
	void CreateFonts()
	{
		auto make = [](int size, int weight, const wchar_t* face) {
			return CreateFontW(-MulDiv(size, g_dpi, 96), 0, 0, 0, weight, FALSE, FALSE, FALSE,
			    DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
			    DEFAULT_PITCH | FF_DONTCARE, face);
		};

		g_fontLogo = make(38, 800, L"Segoe UI");
		g_fontH1 = make(28, 700, L"Segoe UI");
		g_fontH2 = make(16, 600, L"Segoe UI");
		g_fontBody = make(13, 500, L"Segoe UI");
		g_fontSmall = make(11, 600, L"Segoe UI");
		g_fontMono = make(12, 400, L"Consolas");
	}

	void DestroyFonts()
	{
		DeleteObject(g_fontLogo);
		DeleteObject(g_fontH1);
		DeleteObject(g_fontH2);
		DeleteObject(g_fontBody);
		DeleteObject(g_fontSmall);
		DeleteObject(g_fontMono);
		g_fontLogo = g_fontH1 = g_fontH2 = g_fontBody = g_fontSmall = g_fontMono = nullptr;
	}

	void PositionChildren()
	{
		RECT client{};
		GetClientRect(g_window, &client);
		const Layout layout = ComputeLayout(client.right, client.bottom);

		MoveWindow(g_dllEdit, layout.dllEdit.left, layout.dllEdit.top,
		    layout.dllEdit.right - layout.dllEdit.left,
		    layout.dllEdit.bottom - layout.dllEdit.top, TRUE);
		MoveWindow(g_logEdit, layout.log.left, layout.log.top, layout.log.right - layout.log.left,
		    layout.log.bottom - layout.log.top, TRUE);
	}

	int HitTest(POINT point)
	{
		RECT client{};
		GetClientRect(g_window, &client);
		const Layout layout = ComputeLayout(client.right, client.bottom);

		auto inside = [point](const RECT& rect) {
			return point.x >= rect.left && point.x < rect.right && point.y >= rect.top &&
			    point.y < rect.bottom;
		};

		if (inside(layout.refresh))
			return kIdRefresh;
		if (inside(layout.browse))
			return kIdBrowse;
		if (inside(layout.inject))
			return kIdInject;
		if (inside(layout.driverRow))
			return kIdDriver;
		return kIdNone;
	}

	void UpdateHover(POINT point)
	{
		const int hover = HitTest(point);
		if (hover != g_hover)
		{
			g_hover = hover;
			InvalidateRect(g_window, nullptr, FALSE);
		}

		HCURSOR cursor = hover != kIdNone ? LoadCursorW(nullptr, IDC_HAND)
		                                  : LoadCursorW(nullptr, IDC_ARROW);
		SetCursor(cursor);
	}

	LRESULT CALLBACK WndProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam)
	{
		switch (message)
		{
		case WM_CREATE:
		{
			g_window = hwnd;

			g_dllEdit = CreateWindowExW(0, L"EDIT", L"",
			    WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL | WS_TABSTOP, 0, 0, 10, 10, hwnd,
			    nullptr, g_instance, nullptr);
			SendMessageW(g_dllEdit, WM_SETFONT, reinterpret_cast<WPARAM>(g_fontMono), TRUE);

			g_logEdit = CreateWindowExW(0, L"EDIT", L"",
			    WS_CHILD | WS_VISIBLE | ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL |
			        WS_VSCROLL,
			    0, 0, 10, 10, hwnd, nullptr, g_instance, nullptr);
			SendMessageW(g_logEdit, WM_SETFONT, reinterpret_cast<WPARAM>(g_fontMono), TRUE);
			SendMessageW(g_logEdit, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN,
			    MAKELPARAM(S(8), S(8)));
			SetWindowTheme(g_logEdit, L"DarkMode_Explorer", nullptr);

			SendMessageW(g_dllEdit, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN,
			    MAKELPARAM(S(6), S(6)));

			LoadDllPath();
			PositionChildren();

			AppendLog(L"Bnny loader ready.");
			RefreshStatus(false);
			AppendLog(g_driverActive ? L"Shield device online (" + g_driverDetail + L")."
			                         : L"Shield device offline: " + g_driverDetail);
			AppendLog(g_gamePid ? L"Game detected (PID " + std::to_wstring(g_gamePid) + L")."
			                    : L"Waiting for GTA5_Enhanced.exe.");

			if (g_driverActive && g_driverHidden)
				AppendLog(L"Shield driver unlinked; device name kept for the menu.");

			SetTimer(hwnd, 1, 2000, nullptr);
			return 0;
		}
		case WM_SIZE:
			PositionChildren();
			return 0;
		case WM_PAINT:
			Paint(hwnd);
			return 0;
		case WM_ERASEBKGND:
			return 1;
		case WM_CTLCOLOREDIT:
		case WM_CTLCOLORSTATIC:
		{
			HDC dc = reinterpret_cast<HDC>(wParam);
			SetTextColor(dc, message == WM_CTLCOLORSTATIC ? RGB(178, 189, 205) : kText);
			SetBkColor(dc, kEditBg);
			return reinterpret_cast<LRESULT>(g_editBrush);
		}
		case WM_MOUSEMOVE:
		{
			POINT point{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
			UpdateHover(point);
			TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, hwnd, 0};
			TrackMouseEvent(&track);
			return 0;
		}
		case WM_MOUSELEAVE:
			if (g_hover != kIdNone)
			{
				g_hover = kIdNone;
				InvalidateRect(hwnd, nullptr, FALSE);
			}
			return 0;
		case WM_SETCURSOR:
			if (LOWORD(lParam) == HTCLIENT)
			{
				POINT point{};
				GetCursorPos(&point);
				ScreenToClient(hwnd, &point);
				SetCursor(HitTest(point) != kIdNone ? LoadCursorW(nullptr, IDC_HAND)
				                                    : LoadCursorW(nullptr, IDC_ARROW));
				return TRUE;
			}
			break;
		case WM_LBUTTONUP:
		{
			POINT point{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
			switch (HitTest(point))
			{
			case kIdRefresh:
				RefreshStatus(true);
				AppendLog(L"Status refreshed.");
				break;
			case kIdBrowse:
				BrowseDll();
				break;
			case kIdInject:
				StartInject();
				break;
			case kIdDriver:
				LoadDriver();
				break;
			default:
				SetFocus(hwnd);
				break;
			}
			return 0;
		}
		case WM_TIMER:
			RefreshStatus(true);
			return 0;
		case kMsgResult:
		{
			std::unique_ptr<std::wstring> payload(reinterpret_cast<std::wstring*>(lParam));
			g_injecting = false;
			if (wParam)
			{
				AppendLog(L"Proxy deployed to " + (payload ? *payload : std::wstring(L"<unknown>")));
				AppendLog(L"Restart GTA V Enhanced. Menu loads via winmm.dll on game start. Press INSERT in game.");
			}
			else
			{
				AppendLog(L"Deploy failed: " + (payload ? *payload : std::wstring(L"unknown error")));
			}
			InvalidateRect(hwnd, nullptr, FALSE);
			return 0;
		}
		case kMsgDriver:
		{
			std::unique_ptr<std::wstring> text(reinterpret_cast<std::wstring*>(lParam));
			AppendLog((wParam ? L"Driver: " : L"Driver failed: ") + (text ? *text : L""));
			RefreshStatus(true);
			return 0;
		}
		case WM_CLOSE:
			DestroyWindow(hwnd);
			return 0;
		case WM_DESTROY:
			KillTimer(hwnd, 1);
			if (g_device != INVALID_HANDLE_VALUE)
			{
				CloseHandle(g_device);
				g_device = INVALID_HANDLE_VALUE;
			}
			PostQuitMessage(0);
			return 0;
		}

		return DefWindowProcW(hwnd, message, wParam, lParam);
	}
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int)
{
	g_instance = instance;

	if (!SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2))
		SetProcessDPIAware();

	HDC screen = GetDC(nullptr);
	g_dpi = GetDeviceCaps(screen, LOGPIXELSX);
	ReleaseDC(nullptr, screen);
	if (g_dpi <= 0)
		g_dpi = 96;

	EnableDebugPrivilege();

	WNDCLASSEXW wc{};
	wc.cbSize = sizeof(wc);
	wc.style = CS_HREDRAW | CS_VREDRAW;
	wc.lpfnWndProc = WndProc;
	wc.hInstance = instance;
	wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
	wc.hbrBackground = CreateSolidBrush(kBg);
	wc.lpszClassName = kClassName;

	if (!RegisterClassExW(&wc))
		return 1;

	CreateFonts();
	g_editBrush = CreateSolidBrush(kEditBg);

	RECT rect{0, 0, S(kDesignW), S(kDesignH)};
	const DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
	AdjustWindowRectEx(&rect, style, FALSE, WS_EX_CONTROLPARENT);

	const int width = rect.right - rect.left;
	const int height = rect.bottom - rect.top;

	HWND window = CreateWindowExW(WS_EX_CONTROLPARENT, kClassName, kTitle, style,
	    (GetSystemMetrics(SM_CXSCREEN) - width) / 2,
	    (GetSystemMetrics(SM_CYSCREEN) - height) / 2, width, height, nullptr, nullptr, instance,
	    nullptr);
	if (!window)
		return 1;

	BOOL dark = TRUE;
	if (FAILED(DwmSetWindowAttribute(window, 20, &dark, sizeof(dark))))
		DwmSetWindowAttribute(window, 19, &dark, sizeof(dark));

	ShowWindow(window, SW_SHOW);
	UpdateWindow(window);

	MSG message{};
	while (GetMessageW(&message, nullptr, 0, 0) > 0)
	{
		if (!IsDialogMessageW(window, &message))
		{
			TranslateMessage(&message);
			DispatchMessageW(&message);
		}
	}

	DestroyFonts();
	DeleteObject(g_editBrush);
	return 0;
}
