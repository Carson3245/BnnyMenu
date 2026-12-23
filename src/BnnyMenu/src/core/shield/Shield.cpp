#include "common.hpp"
#include "core/shield/Shield.hpp"

#include <cstdint>
#include <shared.h>

namespace BnnyMenu
{
	namespace
	{
		HANDLE g_ShieldDevice = INVALID_HANDLE_VALUE;

		bool Ioctl(DWORD code, const void* in, DWORD inSize, void* out, DWORD outSize)
		{
			if (g_ShieldDevice == INVALID_HANDLE_VALUE)
				return false;

			DWORD bytes = 0;
			return DeviceIoControl(g_ShieldDevice, code,
			    const_cast<void*>(in), inSize, out, outSize, &bytes, nullptr) != FALSE;
		}

		bool ImageRange(std::uint64_t& base, std::uint64_t& size)
		{
			base = reinterpret_cast<std::uint64_t>(g_DllInstance);
			if (!base)
				return false;

			const auto dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
			if (dos->e_magic != IMAGE_DOS_SIGNATURE)
				return false;

			const auto nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(
			    reinterpret_cast<const std::uint8_t*>(base) + dos->e_lfanew);
			if (nt->Signature != IMAGE_NT_SIGNATURE ||
			    nt->OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR64_MAGIC)
				return false;

			size = nt->OptionalHeader.SizeOfImage;
			return size != 0;
		}
	}

	bool Shield::Open()
	{
		if (g_ShieldDevice != INVALID_HANDLE_VALUE)
			return true;

		// The GLOBALROOT path and the DOS symlink reach the same device. A cloak
		// that dropped only the device name leaves the symlink behind, so both
		// paths are tried before the open counts as a miss. The launcher
		// republishes the name immediately before a launch or an injection, so
		// a short retry covers the gap between the two processes.
		const wchar_t* candidates[] = {MC_CLIENT_PATH, L"\\\\.\\BnnyShieldC5F2"};
		DWORD error = ERROR_FILE_NOT_FOUND;

		for (int attempt = 0; attempt < 10; ++attempt)
		{
			for (const wchar_t* path : candidates)
			{
				g_ShieldDevice = CreateFileW(path, GENERIC_READ | GENERIC_WRITE,
				    FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
				    FILE_ATTRIBUTE_NORMAL, nullptr);
				if (g_ShieldDevice != INVALID_HANDLE_VALUE)
					return true;

				error = GetLastError();
				if (error == ERROR_ACCESS_DENIED)
					break;
			}

			if (error == ERROR_ACCESS_DENIED)
				break;
			Sleep(250);
		}

		if (error == ERROR_FILE_NOT_FOUND)
		{
			// 2 means no device object answers to the name: the driver was never
			// mapped, or its names were cloaked and not republished.
			LOG(WARNING) << "be_shield: no device name (2). Start the game through BnnyUI "
			                "so LAUNCH GAME can republish it, or reboot and MAP & VERIFY.";
		}
		else
		{
			LOG(WARNING) << "be_shield: device not available (" << error << ": open refused)";
		}
		return false;
	}

	void Shield::Close()
	{
		if (g_ShieldDevice != INVALID_HANDLE_VALUE)
		{
			CloseHandle(g_ShieldDevice);
			g_ShieldDevice = INVALID_HANDLE_VALUE;
		}
	}

	bool Shield::Ping()
	{
		MC_PING ping{};
		ping.magic = MC_MAGIC;
		ping.version = MC_VERSION;

		if (!Ioctl(MC_IOCTL_PING, &ping, sizeof(ping), &ping, sizeof(ping)))
		{
			LOG(WARNING) << "be_shield: ping ioctl failed (" << GetLastError() << ")";
			return false;
		}

		if (ping.magic != MC_MAGIC)
		{
			LOG(WARNING) << "be_shield: ping reply has a bad magic";
			return false;
		}

		// A mapped driver stays resident until the machine reboots, so the driver
		// that answers can be older than this build. The ABI is additive: accept
		// anything at or above the minimum instead of refusing the whole shield.
		if (ping.version < MC_VERSION_MIN)
		{
			LOG(WARNING) << "be_shield: driver v" << ping.version << " is older than the "
			                "minimum v" << MC_VERSION_MIN << ". Re-map be_shield.sys.";
			return false;
		}

		if (ping.version != MC_VERSION)
			LOG(INFO) << "be_shield: resident driver v" << ping.version
			          << ", client v" << MC_VERSION;

		if ((ping.flags & 1u) == 0)
			LOG(WARNING) << "be_shield: driver offsets do not match this Windows build; "
			                "hide-module will refuse";

		return true;
	}

	bool Shield::HideSelf()
	{
		std::uint64_t base = 0;
		std::uint64_t size = 0;
		if (!ImageRange(base, size))
		{
			LOG(WARNING) << "be_shield: could not read own image range";
			return false;
		}

		MC_RANGE range{};
		range.pid = GetCurrentProcessId();
		range.base = base;
		range.size = size;

		if (!Ioctl(MC_IOCTL_HIDE_MODULE, &range, sizeof(range), nullptr, 0))
		{
			const DWORD error = GetLastError();

			// 1168 is STATUS_NOT_FOUND: no loader entry exists at this base.
			// The injector hides the image before the menu starts, and a manual
			// map may never have had an entry. Both leave a module walk blind,
			// so this is the state the caller wanted.
			if (error == ERROR_NOT_FOUND)
			{
				LOG(INFO) << "be_shield: image already absent from the loader list";
				return true;
			}

			LOG(WARNING) << "be_shield: hide-module failed (" << error
			             << ") at 0x" << std::hex << base << std::dec;
			return false;
		}

		LOG(INFO) << "be_shield: image hidden at 0x" << std::hex << base
		          << " size 0x" << size << std::dec;
		return true;
	}

	bool Shield::Protect()
	{
		MC_PID request{};
		request.pid = GetCurrentProcessId();
		request.client_pid = GetCurrentProcessId();

		if (!Ioctl(MC_IOCTL_PROTECT, &request, sizeof(request), nullptr, 0))
		{
			LOG(WARNING) << "be_shield: protect failed (" << GetLastError() << ")";
			return false;
		}

		return true;
	}

	bool Shield::Cloak()
	{
		const bool ok = Ioctl(MC_IOCTL_CLOAK, nullptr, 0, nullptr, 0);
		if (!ok)
			LOG(WARNING) << "be_shield: cloak failed (" << GetLastError() << ")";

		Close();
		return ok;
	}

	bool Shield::Apply()
	{
		if (!Open())
			return false;

		if (!Ping())
		{
			Close();
			return false;
		}

		// The handle guard is best-effort. BattlEye's own object callbacks can
		// occupy every altitude the driver tries, so a refused guard must not
		// stop the image hide, which is the part that keeps the session.
		if (!Protect())
			LOG(WARNING) << "be_shield: handle protection did not apply; continuing with the image hide";

		if (!HideSelf())
		{
			// Keep the device reachable: a retry can still hide the image.
			LOG(WARNING) << "be_shield: image hide failed; the image stays visible to a "
			                "module scan";
			return false;
		}

		Cloak();
		return true;
	}
}
