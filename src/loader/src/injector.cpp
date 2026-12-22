#include "injector.hpp"

#include <tlhelp32.h>
#include <psapi.h>

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <cwctype>
#include <map>
#include <memory>
#include <vector>

#include "shared.h"

namespace bnny
{
	namespace
	{
		using u8 = std::uint8_t;
		using u16 = std::uint16_t;
		using u32 = std::uint32_t;
		using u64 = std::uint64_t;

		std::wstring Lower(std::wstring value)
		{
			std::transform(value.begin(), value.end(), value.begin(),
			    [](wchar_t c) { return static_cast<wchar_t>(towlower(c)); });
			return value;
		}

		std::wstring BaseName(const std::wstring& path)
		{
			const auto slash = path.find_last_of(L"\\/");
			return slash == std::wstring::npos ? path : path.substr(slash + 1);
		}

		std::wstring ModuleKey(std::wstring name)
		{
			name = Lower(std::move(name));
			if (name.find(L'.') == std::wstring::npos)
				name += L".dll";
			return name;
		}

		std::wstring Hex(u64 value)
		{
			wchar_t text[32]{};
			swprintf_s(text, L"0x%llX", static_cast<unsigned long long>(value));
			return text;
		}

		bool ListProcessThreads(DWORD pid, std::vector<DWORD>& ids, std::wstring& error)
		{
			HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
			if (snapshot == INVALID_HANDLE_VALUE)
			{
				error = L"CreateToolhelp32Snapshot(threads) failed: " + FormatWin32Error(GetLastError());
				return false;
			}

			THREADENTRY32 entry{};
			entry.dwSize = sizeof(entry);

			if (Thread32First(snapshot, &entry))
			{
				do
				{
					if (entry.th32OwnerProcessID != pid)
						continue;
					if (entry.th32ThreadID != GetCurrentThreadId())
						ids.push_back(entry.th32ThreadID);
				} while (Thread32Next(snapshot, &entry));
			}

			CloseHandle(snapshot);
			if (ids.empty())
			{
				error = L"no injectable thread found";
				return false;
			}
			return true;
		}

		struct Backend
		{
			DWORD pid = 0;
			HANDLE process = nullptr;
			HANDLE device = INVALID_HANDLE_VALUE;
			bool kernel = false;
			bool loading = false;

			bool Read(u64 address, void* buffer, std::size_t size) const
			{
				if (size == 0)
					return true;

				if (!kernel)
				{
					SIZE_T done = 0;
					return ReadProcessMemory(process, reinterpret_cast<LPCVOID>(address), buffer,
					           size, &done) != FALSE &&
					    done == size;
				}

				auto* output = static_cast<u8*>(buffer);
				while (size > 0)
				{
					const DWORD chunk = static_cast<DWORD>(std::min<std::size_t>(size, MC_MAX_COPY));
					MC_REQUEST request{};
					request.pid = pid;
					request.address = address;
					request.size = chunk;

					DWORD returned = 0;
					if (!DeviceIoControl(device, MC_IOCTL_COPY, &request, sizeof(request),
					        output, chunk, &returned, nullptr) ||
					    returned != chunk)
						return false;

					output += chunk;
					address += chunk;
					size -= chunk;
				}
				return true;
			}

			template <typename T>
			bool Read(u64 address, T& value) const
			{
				return Read(address, &value, sizeof(value));
			}

			bool Write(u64 address, const void* buffer, std::size_t size) const
			{
				if (size == 0)
					return true;

				if (!kernel)
				{
					SIZE_T done = 0;
					return WriteProcessMemory(process, reinterpret_cast<LPVOID>(address), buffer,
					           size, &done) != FALSE &&
					    done == size;
				}

				const auto* input = static_cast<const u8*>(buffer);
				while (size > 0)
				{
					const DWORD chunk = static_cast<DWORD>(std::min<std::size_t>(size, MC_MAX_COPY));
					std::vector<u8> block(sizeof(MC_REQUEST) + chunk);
					auto* request = reinterpret_cast<MC_REQUEST*>(block.data());
					request->pid = pid;
					request->write = 1;
					request->address = address;
					request->size = chunk;
					std::memcpy(block.data() + sizeof(MC_REQUEST), input, chunk);

					DWORD returned = 0;
					if (!DeviceIoControl(device, MC_IOCTL_COPY, block.data(),
					        static_cast<DWORD>(block.size()), nullptr, 0, &returned, nullptr))
						return false;

					input += chunk;
					address += chunk;
					size -= chunk;
				}
				return true;
			}

			u64 Alloc(u64 size, DWORD protect, u64 hint = 0) const
			{
				if (!kernel)
					return reinterpret_cast<u64>(VirtualAllocEx(process,
					    reinterpret_cast<void*>(hint), static_cast<SIZE_T>(size),
					    MEM_COMMIT | MEM_RESERVE, protect));

				MC_ALLOC request{};
				request.pid = pid;
				request.protect = protect;
				request.size = size;
				request.address = hint;

				DWORD returned = 0;
				if (!DeviceIoControl(device, MC_IOCTL_ALLOC, &request, sizeof(request), &request,
				        sizeof(request), &returned, nullptr))
					return 0;

				return request.address;
			}

			void Free(u64 address) const
			{
				if (!address)
					return;

				if (!kernel)
				{
					VirtualFreeEx(process, reinterpret_cast<void*>(address), 0, MEM_RELEASE);
					return;
				}

				MC_RANGE request{};
				request.pid = pid;
				request.base = address;
				request.size = 0;

				DWORD returned = 0;
				DeviceIoControl(device, MC_IOCTL_FREE, &request, sizeof(request), nullptr, 0,
				    &returned, nullptr);
			}

			bool Protect(u64 address, u64 size, DWORD protect) const
			{
				if (!kernel)
				{
					DWORD old = 0;
					return VirtualProtectEx(process, reinterpret_cast<void*>(address),
					           static_cast<SIZE_T>(size), protect, &old) != FALSE;
				}

				MC_ALLOC request{};
				request.pid = pid;
				request.protect = protect;
				request.size = size;
				request.address = address;

				DWORD returned = 0;
				return DeviceIoControl(device, MC_IOCTL_MEMPROTECT, &request, sizeof(request),
				           &request, sizeof(request), &returned, nullptr) != FALSE;
			}

			bool Modules(std::map<std::wstring, u64>& modules, std::wstring& error) const
			{
				modules.clear();

				if (!kernel)
				{
					DWORD needed = 0;
					if (!EnumProcessModulesEx(process, nullptr, 0, &needed, LIST_MODULES_ALL))
					{
						error = L"EnumProcessModulesEx failed: " + FormatWin32Error(GetLastError());
						return false;
					}

					std::vector<HMODULE> list(needed / sizeof(HMODULE));
					if (!EnumProcessModulesEx(process, list.data(), needed, &needed,
					        LIST_MODULES_ALL))
					{
						error = L"EnumProcessModulesEx failed: " + FormatWin32Error(GetLastError());
						return false;
					}

					for (HMODULE module : list)
					{
						wchar_t path[MAX_PATH]{};
						if (!GetModuleFileNameExW(process, module, path, MAX_PATH))
							continue;
						modules[Lower(BaseName(path))] = reinterpret_cast<u64>(module);
					}
					return true;
				}

				constexpr u32 capacity = 1024;
				const std::size_t header = sizeof(MC_MODULE_LIST) - sizeof(MC_MODULE);
				std::vector<u8> buffer(header + capacity * sizeof(MC_MODULE));
				MC_PID request{pid, 0};

				DWORD returned = 0;
				auto* list = reinterpret_cast<MC_MODULE_LIST*>(buffer.data());
				if (!DeviceIoControl(device, MC_IOCTL_WALK, &request, sizeof(request),
				        buffer.data(), static_cast<DWORD>(buffer.size()), &returned, nullptr))
				{
					error = L"module walk failed: " + FormatWin32Error(GetLastError());
					return false;
				}

				const u32 count = std::min<u32>(list->count, capacity);
				for (u32 i = 0; i < count; ++i)
				{
					const wchar_t* name = reinterpret_cast<const wchar_t*>(list->modules[i].name);
					modules[Lower(name)] = list->modules[i].base;
				}
				return true;
			}

			bool LoadModule(const std::wstring& name, std::wstring& error);
			bool Exec(u64 stub, u64 stack, u64 data, u64 flag, u64 stage, DWORD timeoutMs,
			    std::wstring& error) const;
		};

		struct ExportTable
		{
			u64 base = 0;
			u32 directoryRva = 0;
			IMAGE_EXPORT_DIRECTORY directory{};
			std::vector<u8> data;
		};

		std::shared_ptr<ExportTable> LoadExportTable(const Backend& backend, u64 base,
		    std::wstring& error)
		{
			IMAGE_DOS_HEADER dos{};
			if (!backend.Read(base, dos) || dos.e_magic != IMAGE_DOS_SIGNATURE)
			{
				error = L"invalid DOS header at " + Hex(base);
				return nullptr;
			}

			IMAGE_NT_HEADERS64 nt{};
			if (!backend.Read(base + dos.e_lfanew, nt) || nt.Signature != IMAGE_NT_SIGNATURE)
			{
				error = L"invalid NT header at " + Hex(base);
				return nullptr;
			}

			const auto& entry = nt.OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT];
			if (entry.VirtualAddress == 0 || entry.Size < sizeof(IMAGE_EXPORT_DIRECTORY))
			{
				error = L"no export directory at " + Hex(base);
				return nullptr;
			}

			auto table = std::make_shared<ExportTable>();
			table->base = base;
			table->directoryRva = entry.VirtualAddress;
			table->data.resize(entry.Size);
			if (!backend.Read(base + entry.VirtualAddress, table->data.data(),
			        table->data.size()))
			{
				error = L"cannot read export directory at " + Hex(base);
				return nullptr;
			}

			std::memcpy(&table->directory, table->data.data(), sizeof(table->directory));
			return table;
		}

		bool SafeRva(const std::vector<u8>& data, u32 rva, std::size_t size)
		{
			return rva <= data.size() && size <= data.size() - rva;
		}

		u64 ResolveExport(Backend& backend,
		    std::map<std::wstring, std::shared_ptr<ExportTable>>& cache,
		    const std::wstring& moduleName, const char* functionName, u16 ordinal,
		    bool byOrdinal, std::map<std::wstring, u64>& modules, std::wstring& error,
		    int depth = 0)
		{
			if (depth > 8)
			{
				error = L"export forwarder chain is too deep";
				return 0;
			}

			const std::wstring key = ModuleKey(moduleName);
			if (modules.find(key) == modules.end() && !backend.LoadModule(moduleName, error))
				return 0;

			const u64 base = modules[key];
			auto found = cache.find(key);
			if (found == cache.end())
			{
				auto table = LoadExportTable(backend, base, error);
				if (!table)
					return 0;
				found = cache.emplace(key, std::move(table)).first;
			}

			const ExportTable& table = *found->second;
			const auto& exports = table.directory;

			if (exports.NumberOfFunctions == 0 || exports.NumberOfNames == 0)
			{
				error = L"module has no named exports: " + moduleName;
				return 0;
			}

			const u32 directoryRva = table.directoryRva;
			if (exports.AddressOfFunctions < directoryRva || exports.AddressOfNames < directoryRva ||
			    exports.AddressOfNameOrdinals < directoryRva)
			{
				error = L"export tables precede the export directory: " + moduleName;
				return 0;
			}

			const u32 functionsOffset = exports.AddressOfFunctions - directoryRva;
			const u32 namesOffset = exports.AddressOfNames - directoryRva;
			const u32 ordinalsOffset = exports.AddressOfNameOrdinals - directoryRva;

			if (!SafeRva(table.data, functionsOffset,
			        static_cast<std::size_t>(exports.NumberOfFunctions) * sizeof(u32)) ||
			    !SafeRva(table.data, namesOffset,
			        static_cast<std::size_t>(exports.NumberOfNames) * sizeof(u32)) ||
			    !SafeRva(table.data, ordinalsOffset,
			        static_cast<std::size_t>(exports.NumberOfNames) * sizeof(u16)))
			{
				error = L"export tables are out of bounds: " + moduleName;
				return 0;
			}

			const auto* functions = reinterpret_cast<const u32*>(table.data.data() + functionsOffset);
			const auto* names = reinterpret_cast<const u32*>(table.data.data() + namesOffset);
			const auto* ordinals = reinterpret_cast<const u16*>(table.data.data() + ordinalsOffset);

			DWORD index = 0;
			bool resolvedName = false;

			if (byOrdinal)
			{
				if (ordinal < exports.Base || ordinal - exports.Base >= exports.NumberOfFunctions)
				{
					error = L"ordinal not found in " + moduleName;
					return 0;
				}
				index = ordinal - exports.Base;
				resolvedName = true;
			}
			else
			{
				for (DWORD i = 0; i < exports.NumberOfNames; ++i)
				{
					const u32 nameRva = names[i];
					if (nameRva < directoryRva ||
					    !SafeRva(table.data, nameRva - directoryRva,
					        sizeof(IMAGE_IMPORT_BY_NAME)))
						continue;

					const char* candidate = reinterpret_cast<const char*>(table.data.data() +
					    (nameRva - directoryRva));
					const std::size_t available = table.data.size() - (nameRva - directoryRva);
					const std::size_t length = strnlen_s(candidate, available);
					if (length == 0 || length == available ||
					    std::strcmp(candidate, functionName) != 0)
						continue;

					index = ordinals[i];
					if (index >= exports.NumberOfFunctions)
						continue;

					resolvedName = true;
					break;
				}
			}

			if (!resolvedName)
			{
				error = L"export not found: " + moduleName + L"!" +
				    std::wstring(functionName, functionName + std::strlen(functionName));
				return 0;
			}

			const u32 rva = functions[index];
			if (rva == 0)
			{
				error = L"null export RVA in " + moduleName;
				return 0;
			}

			if (rva >= directoryRva && rva < directoryRva + static_cast<u32>(table.data.size()))
			{
				const u32 offset = rva - directoryRva;
				if (!SafeRva(table.data, offset, 1))
				{
					error = L"export forwarder is out of bounds";
					return 0;
				}

				const char* forwarder = reinterpret_cast<const char*>(table.data.data() + offset);
				const std::size_t available = table.data.size() - offset;
				const std::size_t length = strnlen_s(forwarder, available);
				if (length == 0 || length == available)
				{
					error = L"malformed export forwarder";
					return 0;
				}

				const std::string text(forwarder, length);
				const auto dot = text.find('.');
				if (dot == std::string::npos || dot + 1 >= text.size())
				{
					error = L"malformed export forwarder target";
					return 0;
				}

				const std::wstring targetModule(text.begin(), text.begin() + dot);
				return ResolveExport(backend, cache, targetModule, text.c_str() + dot + 1, 0,
				    false, modules, error, depth + 1);
			}

			return base + rva;
		}

		bool ApplyRelocations(std::vector<u8>& image, u64 preferredBase, u64 remoteBase,
		    std::wstring& error)
		{
			const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(image.data());
			auto* nt = reinterpret_cast<IMAGE_NT_HEADERS64*>(image.data() + dos->e_lfanew);
			const u64 delta = remoteBase - preferredBase;

			const auto& directory = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_BASERELOC];
			if (directory.Size == 0)
			{
				if (delta != 0)
				{
					error = L"image has no relocations and cannot move";
					return false;
				}
				return true;
			}

			u32 offset = 0;
			while (offset < directory.Size)
			{
				if (directory.VirtualAddress + offset + sizeof(IMAGE_BASE_RELOCATION) > image.size())
				{
					error = L"relocation block is out of bounds";
					return false;
				}

				const auto* block = reinterpret_cast<const IMAGE_BASE_RELOCATION*>(
				    image.data() + directory.VirtualAddress + offset);
				if (block->SizeOfBlock < sizeof(IMAGE_BASE_RELOCATION))
					break;

				const u32 count = (block->SizeOfBlock - sizeof(IMAGE_BASE_RELOCATION)) / sizeof(u16);
				const auto* entries = reinterpret_cast<const u16*>(block + 1);

				for (u32 i = 0; i < count; ++i)
				{
					const u32 type = entries[i] >> 12;
					const u32 rva = block->VirtualAddress + (entries[i] & 0x0FFF);
					if (type == IMAGE_REL_BASED_ABSOLUTE)
						continue;
					if (type == IMAGE_REL_BASED_DIR64)
					{
						if (rva + sizeof(u64) > image.size())
						{
							error = L"DIR64 relocation is out of bounds";
							return false;
						}
						*reinterpret_cast<u64*>(image.data() + rva) += delta;
					}
					else if (type == IMAGE_REL_BASED_HIGHLOW)
					{
						if (rva + sizeof(u32) > image.size())
						{
							error = L"HIGHLOW relocation is out of bounds";
							return false;
						}
						*reinterpret_cast<u32*>(image.data() + rva) += static_cast<u32>(delta);
					}
					else
					{
						error = L"unsupported relocation type";
						return false;
					}
				}

				offset += block->SizeOfBlock;
			}

			return true;
		}

		bool ResolveImports(Backend& backend, std::vector<u8>& image,
		    std::map<std::wstring, u64>& modules, std::wstring& error)
		{
			std::map<std::wstring, std::shared_ptr<ExportTable>> cache;

			const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(image.data());
			const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(image.data() + dos->e_lfanew);
			const auto& directory = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
			if (directory.Size == 0)
				return true;

			auto* descriptor = reinterpret_cast<IMAGE_IMPORT_DESCRIPTOR*>(
			    image.data() + directory.VirtualAddress);

			for (; descriptor->Name != 0; ++descriptor)
			{
				if (descriptor->Name >= image.size())
				{
					error = L"import descriptor name is out of bounds";
					return false;
				}

				const char* dllName = reinterpret_cast<const char*>(image.data() + descriptor->Name);
				const std::wstring moduleName(dllName, dllName + std::strlen(dllName));
				if (modules.find(ModuleKey(moduleName)) == modules.end() &&
				    !backend.LoadModule(moduleName, error))
					return false;

				const u32 thunkRva = descriptor->OriginalFirstThunk != 0
				    ? descriptor->OriginalFirstThunk
				    : descriptor->FirstThunk;
				if (thunkRva == 0 || descriptor->FirstThunk == 0)
				{
					error = L"import thunk table is missing";
					return false;
				}

				for (u32 index = 0;; ++index)
				{
					const u64 thunkOffset = thunkRva + static_cast<u64>(index) * sizeof(u64);
					const u64 iatOffset = descriptor->FirstThunk + static_cast<u64>(index) * sizeof(u64);
					if (thunkOffset + sizeof(u64) > image.size() || iatOffset + sizeof(u64) > image.size())
					{
						error = L"import thunk table is out of bounds";
						return false;
					}

					const u64 thunk = *reinterpret_cast<const u64*>(image.data() + thunkOffset);
					if (thunk == 0)
						break;

					u64 address = 0;
					if (thunk & IMAGE_ORDINAL_FLAG64)
					{
						const u16 ordinal = static_cast<u16>(thunk & 0xFFFF);
						address = ResolveExport(backend, cache, moduleName, nullptr, ordinal,
						    true, modules, error);
					}
					else
					{
						if (thunk >= image.size())
						{
							error = L"import name is out of bounds";
							return false;
						}
						const auto* import = reinterpret_cast<const IMAGE_IMPORT_BY_NAME*>(
						    image.data() + thunk);
						address = ResolveExport(backend, cache, moduleName,
						    reinterpret_cast<const char*>(import->Name), 0, false,
						    modules, error);
					}

					if (address == 0)
						return false;

					*reinterpret_cast<u64*>(image.data() + iatOffset) = address;
				}
			}

			return true;
		}

		DWORD SectionProtection(u32 characteristics)
		{
			const bool executable = (characteristics & IMAGE_SCN_MEM_EXECUTE) != 0;
			const bool writable = (characteristics & IMAGE_SCN_MEM_WRITE) != 0;

			if (executable)
				return writable ? PAGE_EXECUTE_READWRITE : PAGE_EXECUTE_READ;
			return writable ? PAGE_READWRITE : PAGE_READONLY;
		}

		bool SetSectionProtections(const Backend& backend, u64 base,
		    const IMAGE_NT_HEADERS64* nt, std::wstring& error)
		{
			if (!backend.Protect(base, nt->OptionalHeader.SizeOfHeaders, PAGE_READONLY))
			{
				error = L"cannot protect headers";
				return false;
			}

			const auto* section = IMAGE_FIRST_SECTION(nt);
			for (WORD i = 0; i < nt->FileHeader.NumberOfSections; ++i)
			{
				if (section[i].VirtualAddress == 0 || section[i].Misc.VirtualSize == 0)
					continue;

				if (!backend.Protect(base + section[i].VirtualAddress,
				        section[i].Misc.VirtualSize,
				        SectionProtection(section[i].Characteristics)))
				{
					error = L"cannot protect section " + std::to_wstring(i);
					return false;
				}
			}

			return true;
		}

		// ------------------------------------------------------------ stubs --
		struct StubData
		{
			u64 entryPoint;
			u64 exceptionTable;
			u32 exceptionCount;
			u32 padding;
			u64 imageBase;
			u64 addFunctionTable;
			u64 flagAddress;
			u64 stageAddress;
			u32 flagValue;
			u32 stageValue;
			u64 startedAddress;
			u32 startedValue;
			u32 padding2;
		};

		static_assert(offsetof(StubData, flagValue) == 0x38, "stub data layout");
		static_assert(offsetof(StubData, stageValue) == 0x3C, "stub data layout");
		static_assert(offsetof(StubData, startedAddress) == 0x40, "stub data layout");
		static_assert(offsetof(StubData, startedValue) == 0x48, "stub data layout");

		const u8 kEntryStub[] = {
		    0x48, 0x83, 0xEC, 0x20,                   // sub rsp, 0x20
		    0x49, 0x8B, 0x44, 0x24, 0x30,             // mov rax, [r12+0x30]
		    0xC7, 0x00, 0x01, 0x00, 0x00, 0x00,       // stage = 1
		    0x49, 0x8B, 0x44, 0x24, 0x20,             // mov rax, [r12+0x20]
		    0x48, 0x85, 0xC0,                         // test rax, rax
		    0x74, 0x00,                               // jz entry (no unwind table)
		    0x49, 0x8B, 0x4C, 0x24, 0x08,             // mov rcx, [r12+8]
		    0x41, 0x8B, 0x54, 0x24, 0x10,             // mov edx, [r12+0x10]
		    0x4D, 0x8B, 0x44, 0x24, 0x18,             // mov r8, [r12+0x18]
		    0xFF, 0xD0,                               // call rax
		    0x49, 0x8B, 0x44, 0x24, 0x30,             // entry: mov rax, [r12+0x30]
		    0xC7, 0x00, 0x02, 0x00, 0x00, 0x00,       // stage = 2
		    0x49, 0x8B, 0x4C, 0x24, 0x18,             // mov rcx, [r12+0x18]
		    0xBA, 0x01, 0x00, 0x00, 0x00,             // mov edx, 1
		    0x45, 0x33, 0xC0,                         // xor r8d, r8d
		    0x49, 0x8B, 0x44, 0x24, 0x00,             // mov rax, [r12]
		    0xFF, 0xD0,                               // call rax
		    0x49, 0x8B, 0x44, 0x24, 0x28,             // mov rax, [r12+0x28]
		    0xC7, 0x00, 0x01, 0x00, 0x00, 0x00,       // flag = 1
		    0xEB, 0xFE                                // jmp $
		};

		const u8 kLoadStub[] = {
		    0x48, 0x83, 0xEC, 0x20,                   // sub rsp, 0x20
		    0x49, 0x8B, 0x0C, 0x24,                   // mov rcx, [r12]
		    0x49, 0x8B, 0x44, 0x24, 0x08,             // mov rax, [r12+8]
		    0xFF, 0xD0,                               // call rax
		    0x49, 0x89, 0x44, 0x24, 0x10,             // mov [r12+0x10], rax
		    0x49, 0x8B, 0x44, 0x24, 0x18,             // mov rax, [r12+0x18]
		    0xC7, 0x00, 0x01, 0x00, 0x00, 0x00,       // flag = 1
		    0xEB, 0xFE                                // jmp $
		};

		// User-APC entry stub. The atomic swap on startedValue makes only one
		// queued APC run DllMain; duplicates return immediately. The final
		// RET returns to the APC dispatcher instead of parking the thread.
		const u8 kApcEntryStub[] = {
		    0x48, 0x83, 0xEC, 0x20,                   // sub rsp, 0x20
		    0x49, 0x8B, 0x4C, 0x24, 0x40,             // mov rcx, [r12+0x40]
		    0xB8, 0x01, 0x00, 0x00, 0x00,             // mov eax, 1
		    0x87, 0x01,                               // xchg [rcx], eax
		    0x85, 0xC0,                               // test eax, eax
		    0x75, 0x5A,                               // jnz done
		    0x49, 0x8B, 0x44, 0x24, 0x28,             // mov rax, [r12+0x28]
		    0x83, 0x38, 0x00,                         // cmp dword [rax], 0
		    0x75, 0x50,                               // jne done
		    0x49, 0x8B, 0x44, 0x24, 0x30,             // mov rax, [r12+0x30]
		    0xC7, 0x00, 0x01, 0x00, 0x00, 0x00,       // stage = 1
		    0x49, 0x8B, 0x44, 0x24, 0x20,             // mov rax, [r12+0x20]
		    0x48, 0x85, 0xC0,                         // test rax, rax
		    0x74, 0x11,                               // jz entry
		    0x49, 0x8B, 0x4C, 0x24, 0x08,             // mov rcx, [r12+8]
		    0x41, 0x8B, 0x54, 0x24, 0x10,             // mov edx, [r12+0x10]
		    0x4D, 0x8B, 0x44, 0x24, 0x18,             // mov r8, [r12+0x18]
		    0xFF, 0xD0,                               // call rax
		    0x49, 0x8B, 0x44, 0x24, 0x30,             // entry: mov rax, [r12+0x30]
		    0xC7, 0x00, 0x02, 0x00, 0x00, 0x00,       // stage = 2
		    0x49, 0x8B, 0x4C, 0x24, 0x18,             // mov rcx, [r12+0x18]
		    0xBA, 0x01, 0x00, 0x00, 0x00,             // mov edx, 1
		    0x45, 0x33, 0xC0,                         // xor r8d, r8d
		    0x49, 0x8B, 0x44, 0x24, 0x00,             // mov rax, [r12]
		    0xFF, 0xD0,                               // call rax
		    0x49, 0x8B, 0x44, 0x24, 0x28,             // mov rax, [r12+0x28]
		    0xC7, 0x00, 0x01, 0x00, 0x00, 0x00,       // flag = 1
		    0x48, 0x83, 0xC4, 0x20,                   // done: add rsp, 0x20
		    0xC3                                      // ret
		};

		const u8 kApcLoadStub[] = {
		    0x48, 0x83, 0xEC, 0x20,                   // sub rsp, 0x20
		    0x49, 0x8B, 0x4C, 0x24, 0x28,             // mov rcx, [r12+0x28]
		    0xB8, 0x01, 0x00, 0x00, 0x00,             // mov eax, 1
		    0x87, 0x01,                               // xchg [rcx], eax
		    0x85, 0xC0,                               // test eax, eax
		    0x75, 0x1B,                               // jnz done
		    0x49, 0x8B, 0x0C, 0x24,                   // mov rcx, [r12]
		    0x49, 0x8B, 0x44, 0x24, 0x08,             // mov rax, [r12+8]
		    0xFF, 0xD0,                               // call rax
		    0x49, 0x89, 0x44, 0x24, 0x10,             // mov [r12+0x10], rax
		    0x49, 0x8B, 0x44, 0x24, 0x18,             // mov rax, [r12+0x18]
		    0xC7, 0x00, 0x01, 0x00, 0x00, 0x00,       // flag = 1
		    0x48, 0x83, 0xC4, 0x20,                   // done: add rsp, 0x20
		    0xC3                                      // ret
		};

		void BuildApcTrampoline(u8* dst, u64 entry)
		{
			const u8 prefix[] = {0x41, 0x54, 0x49, 0x89, 0xCC, 0x48, 0xB8};
			const u8 suffix[] = {0xFF, 0xD0, 0x41, 0x5C, 0xC3};
			memcpy(dst, prefix, sizeof(prefix));
			memcpy(dst + 7, &entry, sizeof(entry));
			memcpy(dst + 15, suffix, sizeof(suffix));
		}

		struct LoadData
		{
			u64 path;
			u64 function;
			u64 result;
			u64 flagAddress;
			u32 flagValue;
			u32 padding;
			u64 startedAddress;
			u32 startedValue;
			u32 padding2;
		};

		bool Backend::Exec(u64 stub, u64 stack, u64 data, u64 flag, u64 stage, DWORD timeoutMs,
		    std::wstring& error) const
		{
			std::vector<DWORD> threads;
			if (!ListProcessThreads(pid, threads, error))
				return false;

			const std::size_t limit = std::min<std::size_t>(threads.size(), 24);

			if (kernel)
			{
				MC_EXEC request{};
				request.pid = pid;
				request.stub = stub;
				request.stack = stack;
				request.data = data;
				request.flag = flag;
				request.stage_address = stage;
				request.timeout_ms = timeoutMs;
				request.thread_count = static_cast<u32>(limit);
				for (std::size_t i = 0; i < limit; ++i)
					request.tids[i] = threads[i];

				DWORD returned = 0;
				const BOOL ok = DeviceIoControl(device, MC_IOCTL_EXEC, &request,
				    sizeof(request), &request, sizeof(request), &returned, nullptr);
				if (request.completed)
					return true;

				const DWORD deviceError = ok ? 0 : GetLastError();
				error = L"kernel exec stopped at stage " + std::to_wstring(request.stage) +
				    L" on thread " + std::to_wstring(request.thread_index) +
				    L" (threads=" + std::to_wstring(request.thread_count) +
				    L", hijack=" + Hex(request.last_status) +
				    L", enum=" + Hex(request.enum_status) + L")";
				if (deviceError)
					error += L": " + FormatWin32Error(deviceError);
				return false;
			}

			using NtAlertResumeThreadFn = LONG(NTAPI*)(HANDLE, PULONG);
			static const auto ntAlertResumeThread = reinterpret_cast<NtAlertResumeThreadFn>(
			    GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtAlertResumeThread"));

			const int timeout = static_cast<int>(timeoutMs);

			for (std::size_t index = 0; index < limit; ++index)
			{
				const DWORD threadId = threads[index];
				u32 zero = 0;
				Write(flag, &zero, sizeof(zero));
				if (stage)
					Write(stage, &zero, sizeof(zero));

				HANDLE thread = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT |
				        THREAD_SET_CONTEXT | THREAD_QUERY_INFORMATION,
				    FALSE, threadId);
				if (!thread)
					continue;

				if (SuspendThread(thread) == static_cast<DWORD>(-1))
				{
					CloseHandle(thread);
					continue;
				}

				CONTEXT original{};
				original.ContextFlags = CONTEXT_FULL;
				const bool haveContext = GetThreadContext(thread, &original) != FALSE;
				bool contextSet = false;
				bool resumed = false;

				if (haveContext)
				{
					CONTEXT hijacked = original;
					hijacked.ContextFlags = CONTEXT_FULL;
					hijacked.Rip = stub;
					hijacked.Rsp = stack;
					hijacked.R12 = data;
					contextSet = SetThreadContext(thread, &hijacked) != FALSE;
				}

				if (contextSet)
				{
					if (ntAlertResumeThread)
						resumed = ntAlertResumeThread(thread, nullptr) >= 0;
					else
						resumed = ResumeThread(thread) != static_cast<DWORD>(-1);
				}

				bool completed = false;
				bool entryStarted = false;
				bool stubStarted = false;

				if (resumed)
				{
					constexpr int quickTimeout = 400;
					for (int elapsed = 0;; elapsed += 5)
					{
						u32 value = 0;
						if (Read(flag, &value, sizeof(value)) && value == 1)
						{
							completed = true;
							break;
						}

						if ((elapsed % 25) == 0 && stage)
						{
							u32 entryStage = 0;
							if (Read(stage, &entryStage, sizeof(entryStage)))
							{
								if (entryStage >= 1)
									stubStarted = true;
								if (entryStage >= 2)
									entryStarted = true;
							}
						}

						if (elapsed >= timeout)
							break;
						if (!stubStarted && elapsed >= quickTimeout)
							break;

						Sleep(5);
					}
				}

				if (resumed)
					SuspendThread(thread);
				if (haveContext)
					SetThreadContext(thread, &original);
				ResumeThread(thread);
				CloseHandle(thread);

				if (completed)
					return true;

				if (entryStarted)
				{
					error = L"entry point was called but did not signal completion";
					return false;
				}
			}

			error = L"no thread accepted the stub";
			return false;
		}

		bool Backend::LoadModule(const std::wstring& name, std::wstring& error)
		{
			if (loading)
			{
				error = L"recursive module load: " + name;
				return false;
			}

			loading = true;

			struct Guard
			{
				bool& flag;
				~Guard() { flag = false; }
			} guard{loading};

			std::map<std::wstring, u64> modules;
			if (!Modules(modules, error))
				return false;

			const std::wstring key = ModuleKey(name);
			if (modules.find(key) != modules.end())
				return true;

			if (!kernel)
			{
				std::map<std::wstring, std::shared_ptr<ExportTable>> cache;
				const u64 loadLibrary = ResolveExport(*this, cache, L"kernel32.dll",
				    "LoadLibraryW", 0, false, modules, error);
				if (!loadLibrary)
					return false;

				const std::size_t bytes = (name.size() + 1) * sizeof(wchar_t);
				const u64 remotePath = Alloc(bytes, PAGE_READWRITE);
				if (!remotePath)
				{
					error = L"cannot allocate module path";
					return false;
				}

				if (!Write(remotePath, name.c_str(), bytes))
				{
					error = L"cannot write module path";
					Free(remotePath);
					return false;
				}

				HANDLE thread = CreateRemoteThread(process, nullptr, 0,
				    reinterpret_cast<LPTHREAD_START_ROUTINE>(loadLibrary),
				    reinterpret_cast<void*>(remotePath), 0, nullptr);
				if (!thread)
				{
					error = L"CreateRemoteThread(LoadLibrary) failed: " +
					    FormatWin32Error(GetLastError());
					Free(remotePath);
					return false;
				}

				WaitForSingleObject(thread, 15000);
				CloseHandle(thread);
				Free(remotePath);

				if (!Modules(modules, error))
					return false;
				if (modules.find(key) == modules.end())
				{
					error = L"dependency did not load: " + name;
					return false;
				}
				return true;
			}

			// Kernel path: resolve LoadLibraryW in the target, then run a small
			// stub on a hijacked thread. No remote thread object is created.
			{
				std::map<std::wstring, std::shared_ptr<ExportTable>> cache;
				const u64 loadLibrary = ResolveExport(*this, cache, L"kernel32.dll",
				    "LoadLibraryW", 0, false, modules, error);
				if (!loadLibrary)
					return false;

				const std::size_t pathBytes = (name.size() + 1) * sizeof(wchar_t);
				const u64 remotePath = Alloc(pathBytes, PAGE_READWRITE);
				const u64 stub = Alloc(0x100, PAGE_READWRITE);
				const u64 data = Alloc(0x100, PAGE_READWRITE);
				const u64 stack = Alloc(0x8000, PAGE_READWRITE);

				bool ok = remotePath && stub && data && stack;
				if (ok)
				{
					LoadData loader{};
					loader.path = remotePath;
					loader.function = loadLibrary;
					loader.flagAddress = data + offsetof(LoadData, flagValue);
					loader.startedAddress = data + offsetof(LoadData, startedValue);

					u8 trampoline[20];
					BuildApcTrampoline(trampoline, stub + 0x40);

					ok = Write(remotePath, name.c_str(), pathBytes) &&
					     Write(data, &loader, sizeof(loader)) &&
					     Write(stub, trampoline, sizeof(trampoline)) &&
					     Write(stub + 0x40, kApcLoadStub, sizeof(kApcLoadStub)) &&
					     Protect(stub, 0x100, PAGE_EXECUTE_READ);

					if (ok)
						ok = Exec(stub, stack + 0x8000 - 0x20, data,
						    data + offsetof(LoadData, flagValue), 0, 5000, error);

					if (ok)
					{
						Modules(modules, error);
						if (modules.find(key) == modules.end())
						{
							error = L"dependency did not load: " + name;
							ok = false;
						}
					}
				}
				else
				{
					error = L"kernel allocation failed for " + name;
				}

				Free(stack);
				// Queued user APCs may still reference the stub, data and path.
				return ok;
			}
		}
	}

	std::wstring FormatWin32Error(DWORD error)
	{
		wchar_t* buffer = nullptr;
		const DWORD length = FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM |
		        FORMAT_MESSAGE_IGNORE_INSERTS,
		    nullptr, error, 0, reinterpret_cast<LPWSTR>(&buffer), 0, nullptr);

		std::wstring message = length && buffer ? std::wstring(buffer, length) : L"error " + std::to_wstring(error);
		if (buffer)
			LocalFree(buffer);

		while (!message.empty() && (message.back() == L'\r' || message.back() == L'\n'))
			message.pop_back();

		return message;
	}

	bool IsTargetX64(HANDLE process)
	{
		BOOL wow64 = FALSE;
		return IsWow64Process(process, &wow64) && !wow64;
	}

	namespace
	{
		bool ReadFileBytes(const std::wstring& path, std::vector<u8>& bytes, std::wstring& error)
		{
			HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
			    OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
			if (file == INVALID_HANDLE_VALUE)
			{
				error = L"cannot open DLL: " + FormatWin32Error(GetLastError());
				return false;
			}

			LARGE_INTEGER size{};
			if (!GetFileSizeEx(file, &size) || size.QuadPart <= 0 || size.QuadPart > 0x7FFFFFFF)
			{
				error = L"invalid DLL size";
				CloseHandle(file);
				return false;
			}

			bytes.resize(static_cast<std::size_t>(size.QuadPart));
			DWORD read = 0;
			const bool ok = ReadFile(file, bytes.data(), static_cast<DWORD>(bytes.size()), &read,
			                    nullptr) &&
			                read == bytes.size();
			CloseHandle(file);

			if (!ok)
			{
				error = L"cannot read DLL: " + FormatWin32Error(GetLastError());
				return false;
			}

			return true;
		}

		bool ApplyShield(Backend& backend, u64 base, u64 size, std::wstring& error)
		{
			if (!backend.kernel)
				return true;

			DWORD returned = 0;
			MC_PID protect{backend.pid, GetCurrentProcessId()};
			if (!DeviceIoControl(backend.device, MC_IOCTL_PROTECT, &protect, sizeof(protect),
			        nullptr, 0, &returned, nullptr))
			{
				error = L"shield protect failed: " + FormatWin32Error(GetLastError());
				return false;
			}

			MC_RANGE range{};
			range.pid = backend.pid;
			range.base = base;
			range.size = size;
			if (!DeviceIoControl(backend.device, MC_IOCTL_HIDE_MODULE, &range, sizeof(range),
			        nullptr, 0, &returned, nullptr))
			{
				error = L"shield hide-module failed: " + FormatWin32Error(GetLastError());
				return false;
			}

			return true;
		}

		bool MapInto(Backend& backend, const std::vector<u8>& file, u32& finalStage,
		    std::wstring& error)
		{
			finalStage = 0;

			if (file.size() < sizeof(IMAGE_DOS_HEADER))
			{
				error = L"DLL is too small";
				return false;
			}

			const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(file.data());
			if (dos->e_magic != IMAGE_DOS_SIGNATURE || dos->e_lfanew <= 0 ||
			    static_cast<std::size_t>(dos->e_lfanew) + sizeof(IMAGE_NT_HEADERS64) > file.size())
			{
				error = L"DLL has an invalid DOS header";
				return false;
			}

			const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(file.data() + dos->e_lfanew);
			if (nt->Signature != IMAGE_NT_SIGNATURE ||
			    nt->OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR64_MAGIC ||
			    nt->FileHeader.Machine != IMAGE_FILE_MACHINE_AMD64)
			{
				error = L"DLL is not x64";
				return false;
			}

			if (nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_TLS].Size != 0)
			{
				error = L"DLL uses TLS; manual mapping is not supported";
				return false;
			}

			const u64 preferredBase = nt->OptionalHeader.ImageBase;
			const u64 imageSize = nt->OptionalHeader.SizeOfImage;
			if (imageSize == 0 || imageSize > 0x40000000)
			{
				error = L"DLL image size is invalid";
				return false;
			}

			std::map<std::wstring, u64> modules;
			if (!backend.Modules(modules, error))
				return false;

			u64 remoteBase = backend.Alloc(imageSize, PAGE_EXECUTE_READWRITE, preferredBase);
			if (!remoteBase)
				remoteBase = backend.Alloc(imageSize, PAGE_EXECUTE_READWRITE);

			if (!remoteBase)
			{
				error = L"cannot allocate image memory";
				return false;
			}

			std::vector<u8> image(static_cast<std::size_t>(imageSize), 0);
			const std::size_t headersSize = std::min<std::size_t>(
			    nt->OptionalHeader.SizeOfHeaders, file.size());
			std::memcpy(image.data(), file.data(), headersSize);

			const auto* section = IMAGE_FIRST_SECTION(nt);
			for (WORD i = 0; i < nt->FileHeader.NumberOfSections; ++i)
			{
				if (section[i].VirtualAddress == 0 || section[i].SizeOfRawData == 0)
					continue;

				const std::size_t source = section[i].PointerToRawData;
				const std::size_t destination = section[i].VirtualAddress;
				const std::size_t length = std::min<std::size_t>(section[i].SizeOfRawData,
				    section[i].Misc.VirtualSize);
				if (source + length > file.size() || destination + length > image.size())
				{
					error = L"DLL section is out of bounds";
					backend.Free(remoteBase);
					return false;
				}

				std::memcpy(image.data() + destination, file.data() + source, length);
			}

			if (!ApplyRelocations(image, preferredBase, remoteBase, error) ||
			    !ResolveImports(backend, image, modules, error))
			{
				backend.Free(remoteBase);
				return false;
			}

			auto* mappedNt = reinterpret_cast<IMAGE_NT_HEADERS64*>(image.data() + dos->e_lfanew);
			mappedNt->OptionalHeader.ImageBase = remoteBase;

			if (!backend.Write(remoteBase, image.data(), image.size()))
			{
				error = L"cannot write image to target";
				backend.Free(remoteBase);
				return false;
			}

			if (!SetSectionProtections(backend, remoteBase, mappedNt, error))
			{
				backend.Free(remoteBase);
				return false;
			}

			if (!ApplyShield(backend, remoteBase, imageSize, error))
			{
				backend.Free(remoteBase);
				return false;
			}

			const auto& exceptionDirectory =
			    mappedNt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXCEPTION];
			const u64 exceptionTable = exceptionDirectory.VirtualAddress != 0
			    ? remoteBase + exceptionDirectory.VirtualAddress
			    : 0;
			const u32 exceptionCount = static_cast<u32>(exceptionDirectory.Size /
			    sizeof(RUNTIME_FUNCTION));

			u64 addFunctionTable = 0;
			if (exceptionCount != 0)
			{
				std::map<std::wstring, std::shared_ptr<ExportTable>> cache;
				addFunctionTable = ResolveExport(backend, cache, L"ntdll.dll",
				    "RtlAddFunctionTable", 0, false, modules, error);
				if (!addFunctionTable)
				{
					backend.Free(remoteBase);
					return false;
				}
			}

			const u64 data = backend.Alloc(0x100, PAGE_READWRITE);
			const u64 stub = backend.Alloc(0x100, PAGE_READWRITE);
			const u64 stack = backend.Alloc(0x10000, PAGE_READWRITE);

			if (!data || !stub || !stack)
			{
				error = L"cannot allocate the entry stub";
				backend.Free(stack);
				backend.Free(stub);
				backend.Free(data);
				backend.Free(remoteBase);
				return false;
			}

			StubData stubData{};
			stubData.entryPoint = remoteBase + mappedNt->OptionalHeader.AddressOfEntryPoint;
			stubData.exceptionTable = exceptionTable;
			stubData.exceptionCount = exceptionCount;
			stubData.imageBase = remoteBase;
			stubData.addFunctionTable = addFunctionTable;
			stubData.flagAddress = data + offsetof(StubData, flagValue);
			stubData.stageAddress = data + offsetof(StubData, stageValue);
			stubData.startedAddress = data + offsetof(StubData, startedValue);

			u8 trampoline[20];
			BuildApcTrampoline(trampoline, stub + 0x40);

			bool ok = backend.Write(data, &stubData, sizeof(stubData)) &&
		                  backend.Write(stub, trampoline, sizeof(trampoline)) &&
		                  backend.Write(stub + 0x40, kApcEntryStub, sizeof(kApcEntryStub)) &&
		                  backend.Protect(stub, 0x100, PAGE_EXECUTE_READ);

			if (!ok)
			{
				error = L"cannot stage the entry stub";
				backend.Free(stack);
				backend.Free(stub);
				backend.Free(data);
				backend.Free(remoteBase);
				return false;
			}

			ok = backend.Exec(stub, stack + 0x10000 - 0x20, data,
			    data + offsetof(StubData, flagValue),
			    data + offsetof(StubData, stageValue), 5000, error);

			backend.Read(data + offsetof(StubData, stageValue), finalStage);

			if (!ok)
			{
				// A queued user APC may still call DllMain. Keep the image,
				// stub and data mapped so a late delivery is not a UAF.
				return false;
			}

			// Duplicate APCs may still execute the stub and read StubData,
			// so both stay mapped for the life of the process. The stack is
			// not used by APC delivery and can be released.
			backend.Free(stack);
			return true;
		}
	}

	bool InjectDll(DWORD pid, const std::wstring& dllPath, std::wstring& error, bool preferKernel,
	    HANDLE device)
	{
		error.clear();

		std::vector<u8> file;
		if (!ReadFileBytes(dllPath, file, error))
			return false;

		std::wstring userError;
		std::wstring kernelError;
		u32 userStage = 0;
		u32 kernelStage = 0;
		bool kernelTried = false;

		auto tryKernel = [&]() -> bool {
			kernelTried = true;

			HANDLE localDevice = device;
			const bool opened = localDevice == INVALID_HANDLE_VALUE;
			if (opened)
			{
				localDevice = CreateFileW(MC_CLIENT_PATH, GENERIC_READ | GENERIC_WRITE,
				    FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
			}
			if (localDevice == INVALID_HANDLE_VALUE)
			{
				kernelError = L"shield device unavailable: " + FormatWin32Error(GetLastError());
				return false;
			}

			Backend backend{pid, nullptr, localDevice, true};
			const bool ok = MapInto(backend, file, kernelStage, kernelError);
			if (opened)
				CloseHandle(localDevice);
			return ok;
		};

		if (preferKernel && tryKernel())
			return true;

		if (preferKernel && kernelStage >= 2)
		{
			error = L"kernel injection failed after entry: " + kernelError;
			return false;
		}

		HANDLE process = OpenProcess(PROCESS_ALL_ACCESS, FALSE, pid);
		if (process && IsTargetX64(process))
		{
			Backend backend{pid, process, INVALID_HANDLE_VALUE, false};
			const bool ok = MapInto(backend, file, userStage, userError);
			CloseHandle(process);

			if (ok)
				return true;

			if (userStage >= 2)
			{
				error = L"user-mode injection failed after entry: " + userError;
				return false;
			}
		}
		else if (process)
		{
			CloseHandle(process);
			userError = L"target is not x64";
		}
		else
		{
			userError = L"OpenProcess failed: " + FormatWin32Error(GetLastError());
		}

		if (!preferKernel && tryKernel())
			return true;

		if (!preferKernel && kernelStage >= 2)
		{
			error = L"kernel injection failed after entry: " + kernelError;
			return false;
		}

		error = L"injection failed - user: " + userError;
		if (kernelTried)
			error += L"; kernel: " + kernelError;
		return false;
	}
}

