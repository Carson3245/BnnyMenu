#include "Mcp.hpp"
#include "McpUtil.hpp"

#include "core/commands/Command.hpp"
#include "core/commands/Commands.hpp"
#include "core/memory/ModuleMgr.hpp"
#include "core/frontend/Notifications.hpp"
#include "game/backend/Players.hpp"
#include "game/backend/Self.hpp"
#include "game/backend/Tunables.hpp"
#include "game/gta/Entity.hpp"
#include "game/gta/Natives.hpp"
#include "game/gta/Pools.hpp"
#include "game/gta/ScriptFunction.hpp"
#include "game/gta/ScriptGlobal.hpp"
#include "game/gta/ScriptLocal.hpp"
#include "game/gta/ScriptPointer.hpp"
#include "game/gta/Scripts.hpp"
#include "game/pointers/Pointers.hpp"
#include "types/network/netObject.hpp"
#include "types/rage/atArray.hpp"
#include "types/script/scrThread.hpp"

#include <TlHelp32.h>

#include <algorithm>
#include <cmath>
#include <string_view>

namespace BnnyMenu::Mcp::Tools
{
	namespace
	{
		struct NativeName
		{
			const char* Name;
			int Index;
		};

#if __has_include("game/mcp/NativeTable.inc")
#include "game/mcp/NativeTable.inc"
#else
		static const NativeName g_NativeTable[] = {{"", -1}};
		static constexpr size_t g_NativeTableSize = 0;
#endif

		json Vec3(const rage::fvector3& v)
		{
			return json::array({v.x, v.y, v.z});
		}

		template<typename T>
		uint64_t PtrValue(T value)
		{
			return static_cast<uint64_t>(reinterpret_cast<uintptr_t>(value));
		}

		// A tool body is always run through this so the game touches happen on
		// a fiber. The wrapper also keeps the try/catch in one place.
		json OnGame(std::function<json()> fn, std::chrono::milliseconds timeout = std::chrono::milliseconds(8000))
		{
			return CallOnGameThread(std::move(fn), timeout);
		}

		json EntityJson(Entity entity)
		{
			json out;
			out["handle"] = entity.GetHandle();
			out["model"] = Hex(static_cast<uint64_t>(entity.GetModel()));
			out["position"] = Vec3(entity.GetPosition());
			out["rotation"] = Vec3(entity.GetRotation());
			out["health"] = entity.GetHealth();
			out["max_health"] = entity.GetMaxHealth();
			out["valid"] = entity.IsValid();

			if (auto* object = entity.GetNetworkObject())
			{
				out["net_id"] = object->m_ObjectId;
				out["net_owner"] = static_cast<int>(object->m_OwnerId);
				out["net_remote"] = object->m_IsRemote;
				out["net_has_control"] = entity.HasControl();
			}
			return out;
		}

		json PlayerJson(Player player)
		{
			json out;
			out["id"] = player.GetId();
			out["name"] = player.GetName() ? player.GetName() : "";
			out["host"] = player.IsHost();
			out["local"] = player.IsLocal();
			out["rank"] = player.GetRank();
			out["rp"] = player.GetRP();
			out["money"] = player.GetMoney();

			if (auto ped = player.GetPed())
			{
				out["ped"] = ped.GetHandle();
				out["position"] = Vec3(ped.GetPosition());
				out["health"] = ped.GetHealth();
				out["armour"] = ped.GetArmour();
				out["wanted"] = player.GetWantedLevel();

				auto vehicle = ped.GetVehicle();
				out["in_vehicle"] = static_cast<bool>(vehicle);
				if (vehicle)
					out["vehicle"] = vehicle.GetHandle();
			}
			return out;
		}

		int FindNativeIndex(std::string_view name)
		{
			const auto wanted = Lower(std::string(name));
			for (const auto& entry : g_NativeTable)
			{
				if (entry.Index < 0)
					continue;
				if (Lower(entry.Name) == wanted)
					return entry.Index;
			}
			return -1;
		}

		json HandleHealth(const json&)
		{
			json out;
			out["pid"] = GetCurrentProcessId();
			out["port"] = Server::Port();
			out["requests"] = Server::RequestsHandled();
			out["tools"] = Server::ToolNames().size();
			out["error"] = Server::LastError();

			return OnGame([out]() mutable {
				out["freemode"] = Scripts::FindScriptThread("freemode"_J) != nullptr;
				out["players"] = Players::GetPlayers().size();
				if (auto* module = ModuleMgr.Get("GTA5_Enhanced.exe"_J))
					out["game_base"] = Hex(module->Base());
				return out;
			});
		}

		json HandleModules(const json&)
		{
			json modules = json::array();
			for (auto& [hash, module] : ModuleMgr.GetModules())
			{
				modules.push_back(json{
				    {"name", std::string(module->Name())},
				    {"base", Hex(module->Base())},
				    {"size", module->Size()},
				});
			}
			return Elide(json{{"modules", modules}}, 512);
		}

		json HandleThreads(const json& args)
		{
			const int cap = static_cast<int>(Args::Int(args, "cap", 512, 1, 4096));
			json list = json::array();

			const HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
			if (snapshot == INVALID_HANDLE_VALUE)
				throw McpError("thread snapshot failed");

			THREADENTRY32 entry{};
			entry.dwSize = sizeof(entry);
			const DWORD pid = GetCurrentProcessId();

			if (Thread32First(snapshot, &entry))
			{
				do
				{
					if (entry.th32OwnerProcessID != pid || static_cast<int>(list.size()) >= cap)
						continue;

					DWORD exit_code = 0;
					if (HANDLE thread = OpenThread(THREAD_QUERY_LIMITED_INFORMATION, FALSE, entry.th32ThreadID))
					{
						GetExitCodeThread(thread, &exit_code);
						CloseHandle(thread);
					}

					list.push_back(json{{"tid", entry.th32ThreadID}, {"exit_code", exit_code}});
				} while (Thread32Next(snapshot, &entry));
			}
			CloseHandle(snapshot);

			return json{{"count", list.size()}, {"threads", list}};
		}

		json HandlePointers(const json&)
		{
			json out;
			out["script_globals"]     = Hex(PtrValue(Pointers.ScriptGlobals));
			out["script_threads"]     = Hex(PtrValue(Pointers.ScriptThreads));
			out["script_programs"]    = Hex(PtrValue(Pointers.ScriptPrograms));
			out["script_vm"]          = Hex(PtrValue(Pointers.ScriptVM));
			out["net_object_mgr"]     = Hex(PtrValue(Pointers.NetworkObjectMgr));
			out["network_player_mgr"] = Hex(PtrValue(Pointers.NetworkPlayerMgr));
			out["ped_factory"]        = Hex(PtrValue(Pointers.PedFactory));
			out["ped_pool"]           = Hex(PtrValue(Pointers.PedPool));
			out["object_pool"]        = Hex(PtrValue(Pointers.ObjectPool));
			out["vehicle_pool"]       = Hex(PtrValue(Pointers.VehiclePool));
			out["net_catalog"]        = Hex(PtrValue(Pointers.NetCatalog));
			out["transaction_mgr"]    = Hex(PtrValue(Pointers.TransactionMgr));
			out["network_session"]    = Hex(PtrValue(Pointers.NetworkSession));
			out["migrate_object"]     = Hex(PtrValue(Pointers.MigrateObject));
			out["request_control"]    = Hex(PtrValue(Pointers.RequestControl));
			out["get_net_object"]     = Hex(PtrValue(Pointers.GetNetObjectById));
			out["network_time"]       = Hex(PtrValue(Pointers.NetworkTime));
			out["game_version"]       = Pointers.GameVersion ? Pointers.GameVersion : "";
			out["online_version"]     = Pointers.OnlineVersion ? Pointers.OnlineVersion : "";
			if (auto* module = ModuleMgr.Get("GTA5_Enhanced.exe"_J))
				out["game_base"] = Hex(module->Base());
			return out;
		}

		json HandleScriptThreads(const json&)
		{
			return OnGame([] {
				json list = json::array();
				if (!Pointers.ScriptThreads)
					throw McpError("script thread array not resolved");

				for (auto& thread : *Pointers.ScriptThreads)
				{
					if (!thread || !thread->m_Context.m_ThreadId)
						continue;
					list.push_back(json{
					    {"thread_id", thread->m_Context.m_ThreadId},
					    {"hash", Hex(thread->m_ScriptHash)},
					    {"name", std::string(thread->m_ScriptName)},
					    {"state", static_cast<int>(thread->m_Context.m_State)},
					    {"pc", Hex(thread->m_Context.m_ProgramCounter)},
					    {"stack_size", thread->m_Context.m_StackSize},
					});
				}
				return json{{"count", list.size()}, {"threads", list}};
			});
		}

		json HandleScriptLocals(const json& args)
		{
			const std::string name  = Args::Str(args, "script", "freemode", 128);
			const int index         = static_cast<int>(Args::Int(args, "index", 0, 0, 0x100000));
			const int count         = static_cast<int>(Args::Int(args, "count", 16, 1, 1024));

			return OnGame([name, index, count] {
				auto* thread = Scripts::FindScriptThread(Joaat(name));
				if (!thread)
					throw McpError("script not running: " + name);

				json locals = json::array();
				for (int i = 0; i < count; i++)
				{
					ScriptLocal local(thread, static_cast<size_t>(index + i));
					if (!local.CanAccess())
					{
						locals.push_back(json{{"index", index + i}, {"readable", false}});
						continue;
					}
					const uint64_t raw = *local.As<uint64_t*>();
					json item{{"index", index + i}, {"raw", Hex(raw, 16)}};
					item["int"] = static_cast<int64_t>(raw);
					if (int32_t low = static_cast<int32_t>(raw & 0xFFFFFFFF); low > -1000000 && low < 1000000)
						item["int32"] = low;
					float as_float = 0.0f;
					std::memcpy(&as_float, &raw, sizeof(as_float));
					if (std::isfinite(as_float) && std::fabs(as_float) > 0.0001f && std::fabs(as_float) < 1.0e7f)
						item["float"] = as_float;
					locals.push_back(std::move(item));
				}
				return json{{"script", name}, {"thread_id", thread->m_Context.m_ThreadId}, {"locals", locals}};
			});
		}

		json HandleScriptLocalWrite(const json& args)
		{
			const std::string name = Args::Str(args, "script", "freemode", 128);
			const int index        = static_cast<int>(Args::Int(args, "index", 0, 0, 0x100000));
			const int64_t value    = Args::Int(args, "value", 0, INT64_MIN, INT64_MAX);

			return OnGame([name, index, value] {
				auto* thread = Scripts::FindScriptThread(Joaat(name));
				if (!thread)
					throw McpError("script not running: " + name);

				ScriptLocal local(thread, static_cast<size_t>(index));
				if (!local.CanAccess())
					throw McpError("local not readable");

				*local.As<int64_t*>() = value;
				return json{{"script", name}, {"index", index}, {"wrote", value}};
			});
		}

		json HandleScriptGlobals(const json& args)
		{
			const int64_t base  = Args::Int(args, "base", 0x40001, 0, 0x3FFFFFF);
			const int index     = static_cast<int>(Args::Int(args, "index", 0, 0, 0x100000));
			const int count     = static_cast<int>(Args::Int(args, "count", 8, 1, 1024));

			return OnGame([base, index, count] {
				ScriptGlobal root(static_cast<size_t>(base));
				if (!root.CanAccess())
					throw McpError("global block not mapped");

				json values = json::array();
				for (int i = 0; i < count; i++)
				{
					const uint64_t raw = *root.At(static_cast<std::ptrdiff_t>(index) + i).As<uint64_t*>();
					json item{{"index", index + i}, {"raw", Hex(raw, 16)}};
					item["int"] = static_cast<int64_t>(raw);
					float as_float = 0.0f;
					std::memcpy(&as_float, &raw, sizeof(as_float));
					if (std::isfinite(as_float) && std::fabs(as_float) < 1.0e9f)
						item["float"] = as_float;
					values.push_back(std::move(item));
				}
				return json{{"base", Hex(static_cast<uint64_t>(base))}, {"values", values}};
			});
		}

		json HandleScriptGlobalWrite(const json& args)
		{
			const int64_t base = Args::Int(args, "base", 0x40001, 0, 0x3FFFFFF);
			const int index    = static_cast<int>(Args::Int(args, "index", 0, 0, 0x100000));
			const int64_t value = Args::Int(args, "value", 0, INT64_MIN, INT64_MAX);

			return OnGame([base, index, value] {
				ScriptGlobal root(static_cast<size_t>(base));
				if (!root.CanAccess())
					throw McpError("global block not mapped");

				auto cell = root.At(static_cast<std::ptrdiff_t>(index));
				*cell.As<int64_t*>() = value;
				return json{{"base", Hex(static_cast<uint64_t>(base))}, {"index", index}, {"wrote", value}};
			});
		}

		json HandleTunable(const json& args)
		{
			const std::string name = Args::Str(args, "name", "", 128);
			const int index        = static_cast<int>(Args::Int(args, "index", -1, -1, 0x100000));

			return OnGame([name, index] {
				std::optional<ScriptGlobal> cell;
				if (!name.empty())
					cell = Tunables::GetTunable(Joaat(name));
				if (!cell && index >= 0)
					cell = ScriptGlobal(0x40001).At(index);
				if (!cell)
					throw McpError("tunable not cached: " + (name.empty() ? std::to_string(index) : name));
				if (!cell->CanAccess())
					throw McpError("tunable block not mapped");

				const uint64_t raw = *cell->As<uint64_t*>();
				float as_float = 0.0f;
				std::memcpy(&as_float, &raw, sizeof(as_float));
				return json{{"value", static_cast<int64_t>(raw)}, {"float", as_float}, {"raw", Hex(raw, 16)}};
			});
		}

		json HandleNativesSearch(const json& args)
		{
			const std::string query = Lower(Args::Str(args, "query", "", 128));
			const int cap           = static_cast<int>(Args::Int(args, "cap", 40, 1, 500));

			json hits = json::array();
			for (const auto& entry : g_NativeTable)
			{
				if (entry.Index < 0)
					continue;
				if (!query.empty() && Lower(entry.Name).find(query) == std::string::npos)
					continue;
				hits.push_back(json{{"name", entry.Name}, {"index", entry.Index}});
				if (static_cast<int>(hits.size()) >= cap)
					break;
			}
			return json{{"count", hits.size()}, {"natives", hits}};
		}

		json HandleNativeCall(const json& args)
		{
			const std::string name = Args::Str(args, "name", "", 128);
			int index = static_cast<int>(Args::Int(args, "index", -1, -1, 0x10000));
			if (index < 0 && !name.empty())
				index = FindNativeIndex(name);
			if (index < 0)
				throw McpError("native not resolved: " + (name.empty() ? std::to_string(index) : name));

			std::vector<uint64_t> argv;
			if (args.contains("args") && args["args"].is_array())
			{
				for (auto& item : args["args"])
				{
					if (argv.size() >= 32)
						throw McpError("at most 32 args");
					if (item.is_string())
						argv.push_back(static_cast<uint64_t>(FromHex(item.get<std::string>())));
					else if (item.is_number())
						argv.push_back(static_cast<uint64_t>(item.get<int64_t>()));
					else if (item.is_boolean())
						argv.push_back(item.get<bool>() ? 1 : 0);
					else
						throw McpError("args must be numbers, hex strings or bools");
				}
			}

			return OnGame([index, argv] {
				if (!NativeInvoker::AreHandlersCached())
					NativeInvoker::CacheHandlers();
				if (index >= static_cast<int>(g_Crossmap.size()))
					throw McpError("native index out of range");

				NativeInvoker invoker;
				invoker.BeginCall();
				for (uint64_t value : argv)
					invoker.PushArg(value);
				invoker.EndCall(index, false);

				const uint64_t result = invoker.GetReturnValue<uint64_t>();
				return json{{"index", index}, {"return", Hex(result, 16)}, {"return_int", static_cast<int64_t>(result)}};
			});
		}

		json HandleScriptFunction(const json& args)
		{
			const std::string script  = Args::Str(args, "script", "freemode", 128);
			const std::string pattern = Args::Str(args, "pattern", "", 512);
			const int offset          = static_cast<int>(Args::Int(args, "offset", 0, -0x10000, 0x10000));
			const bool rip            = Args::Bool(args, "rip", false);

			if (pattern.empty())
				throw McpError("pattern required");

			std::vector<uint64_t> argv;
			if (args.contains("args") && args["args"].is_array())
			{
				for (auto& item : args["args"])
				{
					if (argv.size() >= 32)
						throw McpError("at most 32 args");
					if (item.is_string())
						argv.push_back(FromHex(item.get<std::string>()));
					else if (item.is_number())
						argv.push_back(static_cast<uint64_t>(item.get<int64_t>()));
					else if (item.is_boolean())
						argv.push_back(item.get<bool>() ? 1 : 0);
					else
						throw McpError("args must be numbers, hex strings or bools");
				}
			}

			return OnGame([script, pattern, offset, rip, argv] {
				auto hash = Joaat(script);
				if (!Scripts::FindScriptThread(hash))
					throw McpError("script not running: " + script);

				ScriptFunction function(hash, ScriptPointer("mcp", SimplePattern(pattern), offset, rip));
				uint64_t result = 0;
				function.Invoke(argv, &result, sizeof(result));
				return json{{"script", script}, {"return", Hex(result, 16)}, {"return_int", static_cast<int64_t>(result)}};
			}, std::chrono::milliseconds(15000));
		}

		json HandleScriptStart(const json& args)
		{
			const std::string name = Args::Str(args, "script", "", 128);
			if (name.empty())
				throw McpError("script required");

			return OnGame([name] {
				const int id = Scripts::StartScript(Joaat(name));
				return json{{"script", name}, {"thread_id", id}};
			}, std::chrono::milliseconds(15000));
		}

		json HandleSelf(const json&)
		{
			return OnGame([] {
				json out;
				auto ped = Self::GetPed();
				if (!ped)
					throw McpError("no local ped (loading screen?)");
				out["ped"] = EntityJson(ped);
				out["player"] = PlayerJson(Self::GetPlayer());
				if (auto vehicle = Self::GetVehicle())
					out["vehicle"] = EntityJson(vehicle);
				return out;
			});
		}

		json HandlePlayers(const json&)
		{
			return OnGame([] {
				json list = json::array();
				for (auto& [id, player] : Players::GetPlayers())
					list.push_back(PlayerJson(player));
				return json{{"count", list.size()}, {"players", list}};
			});
		}

		json HandleEntities(const json& args)
		{
			const std::string pool = Lower(Args::Str(args, "pool", "vehicle", 32));
			const int cap          = static_cast<int>(Args::Int(args, "cap", 64, 1, 2048));
			const double max_dist  = Args::Number(args, "max_distance", 300.0, 0.0, 10000.0);

			return OnGame([pool, cap, max_dist] {
				json list = json::array();
				int total = 0;
				const auto origin = Self::GetPed().GetPosition();

				auto push = [&](Entity entity) {
					if (static_cast<int>(list.size()) >= cap)
						return;
					if (max_dist > 0.0)
					{
						const auto pos = entity.GetPosition();
						const double dx = pos.x - origin.x;
						const double dy = pos.y - origin.y;
						const double dz = pos.z - origin.z;
						if (std::sqrt(dx * dx + dy * dy + dz * dz) > max_dist)
							return;
					}
					list.push_back(EntityJson(entity));
				};

				if (pool == "ped")
				{
					for (auto ped : Pools::GetPeds())
					{
						total++;
						push(ped);
					}
				}
				else if (pool == "object")
				{
					for (auto object : Pools::GetObjects())
					{
						total++;
						push(object);
					}
				}
				else
				{
					for (auto vehicle : Pools::GetVehicles())
					{
						total++;
						push(vehicle);
					}
				}

				return json{{"pool", pool}, {"total", total}, {"shown", list.size()}, {"entities", list}};
			});
		}

		json HandleCommands(const json& args)
		{
			const std::string filter = Lower(Args::Str(args, "filter", "", 128));

			json list = json::array();
			for (auto& [hash, command] : Commands::GetCommands())
			{
				if (!command)
					continue;
				const auto name = Lower(command->GetName());
				if (!filter.empty() && name.find(filter) == std::string::npos)
					continue;
				json item{
				    {"name", command->GetName()},
				    {"label", command->GetLabel()},
				    {"toggle", command->IsToggle()},
				};
				if (command->IsToggle())
					item["state"] = command->GetToggleState();
				list.push_back(std::move(item));
			}
			return Elide(json{{"count", list.size()}, {"commands", list}}, 512);
		}

		json HandleCommandCall(const json& args)
		{
			const std::string name = Args::Str(args, "name", "", 128);
			if (name.empty())
				throw McpError("name required");

			const bool has_state = args.contains("state") && args["state"].is_boolean();
			const bool state     = Args::Bool(args, "state", false);

			return OnGame([name, has_state, state] {
				auto& commands = Commands::GetCommands();
				const auto it = commands.find(Joaat(name));
				if (it == commands.end() || !it->second)
					throw McpError("command not found: " + name);

				Command* command = it->second;
				if (has_state && command->IsToggle())
					command->SetToggleState(state);
				else
					command->Call();

				return json{{"name", name}, {"called", true}, {"toggle", command->IsToggle()}};
			});
		}

		json HandleNotify(const json& args)
		{
			const std::string title   = Args::Str(args, "title", "MCP", 128);
			const std::string message = Args::Str(args, "message", "ping", 1024);
			const std::string type    = Lower(Args::Str(args, "type", "info", 16));

			NotificationType kind = NotificationType::Info;
			if (type == "success")
				kind = NotificationType::Success;
			else if (type == "warning")
				kind = NotificationType::Warning;
			else if (type == "error")
				kind = NotificationType::Error;

			Notifications::Show(title, message, kind, 8000);
			return json{{"shown", true}, {"title", title}, {"message", message}};
		}

		json HandleSession(const json&)
		{
			return OnGame([] {
				json out;
				out["players"] = Players::GetPlayers().size();
				out["session_started"] = NETWORK::NETWORK_IS_SESSION_STARTED();
				out["session_active"]  = NETWORK::NETWORK_IS_SESSION_ACTIVE();
				out["multiplayer"]     = NETWORK::NETWORK_IS_IN_MP_CUTSCENE() ? "cutscene" : "ingame";
				auto self = Self::GetPlayer();
				out["local_id"] = self.GetId();
				out["host"]     = self.IsHost();
				return out;
			});
		}

		json HandleWallet(const json&)
		{
			return OnGame([] {
				return json{
				    {"wallet", MONEY::NETWORK_GET_VC_WALLET_BALANCE(-1)},
				    {"bank", MONEY::NETWORK_GET_VC_BANK_BALANCE()},
				    {"remaining_transfer", MONEY::NETWORK_GET_REMAINING_TRANSFER_BALANCE()},
				};
			});
		}

		json HandleReadMemory(const json& args)
		{
			const uint64_t address = static_cast<uint64_t>(Args::Int(args, "address", 0, 0, INT64_MAX));
			const int length       = static_cast<int>(Args::Int(args, "length", 64, 1, 0x100000));

			auto bytes = ReadBytes(static_cast<uintptr_t>(address), static_cast<size_t>(length));
			if (bytes.empty())
				throw McpError("read refused: address not in a readable committed region");

			return json{{"address", Hex(address)}, {"length", bytes.size()}, {"hex", ToHex(bytes.data(), bytes.size())}};
		}

		json HandleWriteMemory(const json& args)
		{
			const uint64_t address   = static_cast<uint64_t>(Args::Int(args, "address", 0, 0, INT64_MAX));
			const std::string hex    = Args::Str(args, "hex", "", 8192);

			std::vector<uint8_t> bytes;
			bytes.reserve(hex.size() / 2);
			for (size_t i = 0; i + 1 < hex.size(); i += 2)
			{
				auto digit = [](char c) {
					if (c >= '0' && c <= '9')
						return c - '0';
					if (c >= 'a' && c <= 'f')
						return c - 'a' + 10;
					if (c >= 'A' && c <= 'F')
						return c - 'A' + 10;
					return -1;
				};
				const int high = digit(hex[i]);
				const int low  = digit(hex[i + 1]);
				if (high < 0 || low < 0)
					throw McpError("hex must be an even-length string of hex digits");
				bytes.push_back(static_cast<uint8_t>((high << 4) | low));
			}
			if (bytes.empty())
				throw McpError("hex required");

			if (!WriteBytes(static_cast<uintptr_t>(address), bytes))
				throw McpError("write refused: address not in a writable committed region");

			return json{{"address", Hex(address)}, {"length", bytes.size()}};
		}

		json HandlePatternScan(const json& args)
		{
			const std::string module  = Args::Str(args, "module", "GTA5_Enhanced.exe", 128);
			const std::string pattern = Args::Str(args, "pattern", "", 512);
			const int cap             = static_cast<int>(Args::Int(args, "cap", 8, 1, 128));

			if (pattern.empty())
				throw McpError("pattern required");

			auto* mod = ModuleMgr.Get(std::string_view(module));
			if (!mod)
				throw McpError("module not loaded: " + module);

			const uintptr_t base = mod->Base();
			const size_t size    = mod->Size();
			json hits = json::array();

			uintptr_t cursor = base;
			while (static_cast<int>(hits.size()) < cap && cursor < base + size)
			{
				const uintptr_t hit = FindPattern(cursor, size - (cursor - base), pattern);
				if (!hit)
					break;
				hits.push_back(Hex(hit));
				cursor = hit + 1;
			}

			return json{{"module", module}, {"base", Hex(base)}, {"size", size}, {"count", hits.size()}, {"hits", hits}};
		}
	}

	void RegisterTools()
	{
		Server::Register({
		    "health",
		    "Liveness and build state: pid, port, freemode thread, player count, game base.",
		    json::parse(R"({"type":"object","properties":{},"additionalProperties":false})"),
		    HandleHealth,
		});

		Server::Register({
		    "modules",
		    "Every loaded module with base and size.",
		    json::parse(R"({"type":"object","properties":{},"additionalProperties":false})"),
		    HandleModules,
		});

		Server::Register({
		    "threads",
		    "Native threads in the game process.",
		    json::parse(R"({"type":"object","properties":{"cap":{"type":"integer","minimum":1,"maximum":4096}},"additionalProperties":false})"),
		    HandleThreads,
		});

		Server::Register({
		    "pointers",
		    "The menu's resolved pointer table: script globals, pools, net object manager, script VM.",
		    json::parse(R"({"type":"object","properties":{},"additionalProperties":false})"),
		    HandlePointers,
		});

		Server::Register({
		    "script_threads",
		    "Running script threads with id, name, hash, state, pc.",
		    json::parse(R"({"type":"object","properties":{},"additionalProperties":false})"),
		    HandleScriptThreads,
		});

		Server::Register({
		    "script_locals",
		    "Read locals of a running script. Index is absolute.",
		    json::parse(R"({"type":"object","properties":{"script":{"type":"string"},"index":{"type":"integer"},"count":{"type":"integer","minimum":1,"maximum":1024}},"additionalProperties":false})"),
		    HandleScriptLocals,
		});

		Server::Register({
		    "script_local_write",
		    "Write one local as int64.",
		    json::parse(R"({"type":"object","properties":{"script":{"type":"string"},"index":{"type":"integer"},"value":{"type":"integer"}},"required":["script","index","value"]})"),
		    HandleScriptLocalWrite,
		});

		Server::Register({
		    "script_globals",
		    "Read globals: base is the encoded block (Global_262145 is 0x40001), index is added.",
		    json::parse(R"({"type":"object","properties":{"base":{"type":"integer"},"index":{"type":"integer"},"count":{"type":"integer","minimum":1,"maximum":1024}},"additionalProperties":false})"),
		    HandleScriptGlobals,
		});

		Server::Register({
		    "script_global_write",
		    "Write one global as int64.",
		    json::parse(R"({"type":"object","properties":{"base":{"type":"integer"},"index":{"type":"integer"},"value":{"type":"integer"}},"required":["base","index","value"]})"),
		    HandleScriptGlobalWrite,
		});

		Server::Register({
		    "tunable",
		    "Read a tunable by name (joaat) or by raw index into the tunable block.",
		    json::parse(R"({"type":"object","properties":{"name":{"type":"string"},"index":{"type":"integer"}},"additionalProperties":false})"),
		    HandleTunable,
		});

		Server::Register({
		    "natives_search",
		    "Search the native index table by substring.",
		    json::parse(R"({"type":"object","properties":{"query":{"type":"string"},"cap":{"type":"integer","minimum":1,"maximum":500}},"additionalProperties":false})"),
		    HandleNativesSearch,
		});

		Server::Register({
		    "native_call",
		    "Call a native by name or index with up to 32 integer arguments. Returns the raw return value.",
		    json::parse(R"({"type":"object","properties":{"name":{"type":"string"},"index":{"type":"integer"},"args":{"type":"array"}},"additionalProperties":false})"),
		    HandleNativeCall,
		});

		Server::Register({
		    "script_function",
		    "Call a function inside a running script by byte pattern, the same way the menu does. Args are pushed as script stack values.",
		    json::parse(R"({"type":"object","properties":{"script":{"type":"string"},"pattern":{"type":"string"},"offset":{"type":"integer"},"rip":{"type":"boolean"},"args":{"type":"array"}},"required":["script","pattern"]})"),
		    HandleScriptFunction,
		});

		Server::Register({
		    "script_start",
		    "Start a script by name.",
		    json::parse(R"({"type":"object","properties":{"script":{"type":"string"}},"required":["script"]})"),
		    HandleScriptStart,
		});

		Server::Register({
		    "self",
		    "Local ped, player state and current vehicle.",
		    json::parse(R"({"type":"object","properties":{},"additionalProperties":false})"),
		    HandleSelf,
		});

		Server::Register({
		    "players",
		    "Every player in the session with ped, position, health, armour, vehicle.",
		    json::parse(R"({"type":"object","properties":{},"additionalProperties":false})"),
		    HandlePlayers,
		});

		Server::Register({
		    "entities",
		    "Walk a pool: ped, vehicle or object. Optional distance filter from the local ped.",
		    json::parse(R"({"type":"object","properties":{"pool":{"type":"string"},"cap":{"type":"integer","minimum":1,"maximum":2048},"max_distance":{"type":"number"}},"additionalProperties":false})"),
		    HandleEntities,
		});

		Server::Register({
		    "commands",
		    "List the menu's own commands with toggle state.",
		    json::parse(R"({"type":"object","properties":{"filter":{"type":"string"}},"additionalProperties":false})"),
		    HandleCommands,
		});

		Server::Register({
		    "command_call",
		    "Call a menu command by name. Toggle commands accept an explicit state.",
		    json::parse(R"({"type":"object","properties":{"name":{"type":"string"},"state":{"type":"boolean"}},"required":["name"]})"),
		    HandleCommandCall,
		});

		Server::Register({
		    "notify",
		    "Post an in-game notification, as proof the socket reached the script context.",
		    json::parse(R"({"type":"object","properties":{"title":{"type":"string"},"message":{"type":"string"},"type":{"type":"string"}},"additionalProperties":false})"),
		    HandleNotify,
		});

		Server::Register({
		    "session",
		    "Session state: player count, started/active flags, local id, host.",
		    json::parse(R"({"type":"object","properties":{},"additionalProperties":false})"),
		    HandleSession,
		});

		Server::Register({
		    "wallet",
		    "Local cash: wallet, bank, and the remaining share-cash allowance the job-share receiver honours.",
		    json::parse(R"({"type":"object","properties":{},"additionalProperties":false})"),
		    HandleWallet,
		});

		Server::Register({
		    "read_memory",
		    "Read bytes at an absolute address with a region guard.",
		    json::parse(R"({"type":"object","properties":{"address":{"type":"integer"},"length":{"type":"integer","minimum":1,"maximum":1048576}},"required":["address"]})"),
		    HandleReadMemory,
		});

		Server::Register({
		    "write_memory",
		    "Write bytes at an absolute address with a region guard and icache flush.",
		    json::parse(R"({"type":"object","properties":{"address":{"type":"integer"},"hex":{"type":"string"}},"required":["address","hex"]})"),
		    HandleWriteMemory,
		});

		Server::Register({
		    "pattern_scan",
		    "Scan a module for a masked byte pattern.",
		    json::parse(R"({"type":"object","properties":{"module":{"type":"string"},"pattern":{"type":"string"},"cap":{"type":"integer","minimum":1,"maximum":128}},"required":["pattern"]})"),
		    HandlePatternScan,
		});
	}
}

// The tool table lives under Tools so each handler keeps internal linkage.
// Mcp::RegisterTools is the single entry point the server calls.
namespace BnnyMenu::Mcp
{
	void RegisterTools()
	{
		Tools::RegisterTools();
	}
}