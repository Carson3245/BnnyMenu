#include "common.hpp"
#include "MenaceCommands.hpp"
#include "MenaceData.hpp"
#include "MenacePrograms.hpp"
#include "core/commands/Commands.hpp"
#include "core/commands/BoolCommand.hpp"
#include "core/commands/LoopedCommand.hpp"
#include "core/commands/FloatCommand.hpp"
#include "core/commands/IntCommand.hpp"
#include "core/commands/StringCommand.hpp"
#include "core/backend/ScriptMgr.hpp"
#include "game/gta/Natives.hpp"
#include "game/gta/invoker/Invoker.hpp"

#include <chrono>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <unordered_map>
#include <vector>

namespace BnnyMenu::Features::Menace
{
	namespace
	{
		void Diag(const char* fmt, ...)
		{
			char path[MAX_PATH]{};
			const char* temp = std::getenv("TEMP");
			if (!temp)
				return;
			std::snprintf(path, sizeof(path), "%s\\menace-live.log", temp);
			FILE* f = nullptr;
			if (fopen_s(&f, path, "ab") != 0 || !f)
				return;
			va_list ap;
			va_start(ap, fmt);
			std::vfprintf(f, fmt, ap);
			va_end(ap);
			std::fputc('\n', f);
			std::fflush(f);
			std::fclose(f);
		}
		using namespace Prog;

		struct TypedSlot
		{
			std::uint8_t kind = 0;
			void* ptr = nullptr;
		};

		TypedSlot g_Typed[kTypedCount];

		struct Bound
		{
			const CmdProg* prog = nullptr;
			Command* cmd = nullptr;
		};

		std::unordered_map<joaat_t, Bound>& BoundMap()
		{
			static std::unordered_map<joaat_t, Bound> s_Map;
			return s_Map;
		}

		alignas(16) std::uint8_t g_Scratch[0x4000];

		std::string MakeDescription(const MenaceEntry& e)
		{
			return std::string("Menace: ") + e.key;
		}

		std::uint64_t NowMs()
		{
			using namespace std::chrono;
			return static_cast<std::uint64_t>(duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count());
		}

		int FindTyped(const char* name)
		{
			for (int i = 0; i < kTypedCount; ++i)
			{
				if (std::strcmp(kTyped[i].cmd, name) == 0)
					return i;
			}
			return -1;
		}

		const CmdProg* FindProg(const char* name)
		{
			for (int i = 0; i < kCmdProgCount; ++i)
			{
				if (std::strcmp(kCmdProgs[i].name, name) == 0)
					return &kCmdProgs[i];
			}
			return nullptr;
		}

		class MenaceStringCommand : public StringCommand
		{
		public:
			MenaceStringCommand(const MenaceEntry& e) :
			    StringCommand(e.name, e.label, MakeDescription(e), e.string_default)
			{
			}

			const std::string& Raw() const
			{
				return m_StringValue;
			}
		};

		std::uint64_t ResolveTyped(std::uint16_t idx)
		{
			if (idx >= kTypedCount)
				return 0;

			const auto& slot = g_Typed[idx];
			if (!slot.ptr)
				return 0;

			switch (slot.kind)
			{
			case CMD_FLOAT: {
				float v = static_cast<FloatCommand*>(slot.ptr)->GetState();
				std::uint32_t bits = 0;
				std::memcpy(&bits, &v, sizeof(bits));
				return bits;
			}
			case CMD_INT:
				return static_cast<std::uint64_t>(static_cast<std::uint32_t>(static_cast<IntCommand*>(slot.ptr)->GetState()));
			case CMD_STRING:
				return static_cast<std::uint64_t>(reinterpret_cast<std::uintptr_t>(static_cast<MenaceStringCommand*>(slot.ptr)->Raw().c_str()));
			default:
				return 0;
			}
		}

		std::unordered_map<joaat_t, std::function<void()>>& ActionHandlers()
		{
			static std::unordered_map<joaat_t, std::function<void()>> s_Handlers;
			return s_Handlers;
		}

		void RunProgram(std::uint16_t progIdx)
		{
			if (progIdx == kNoProg || progIdx >= kProgramCount)
			{
				Diag("RunProgram invalid prog=%u", unsigned(progIdx));
				return;
			}

			Diag("RunProgram enter prog=%u cached=%d", unsigned(progIdx), int(NativeInvoker::AreHandlersCached()));
			if (!NativeInvoker::AreHandlersCached())
				NativeInvoker::CacheHandlers();
			Diag("RunProgram cache done cached=%d", int(NativeInvoker::AreHandlersCached()));

			const Program& pr = kPrograms[progIdx];
			if (pr.count == 0 || pr.start + pr.count > kOpCount)
			{
				Diag("RunProgram bad bounds start=%u count=%u", unsigned(pr.start), unsigned(pr.count));
				return;
			}

			static std::atomic<bool> s_Logged[kProgramCount] = {};
			const bool firstRun = !s_Logged[progIdx].exchange(true, std::memory_order_relaxed);
			if (firstRun)
			{
				const Op& o0 = kOps[pr.start];
				const auto h0 = NativeInvoker::GetNativeHandler(static_cast<NativeIndex>(o0.native));
				LOG(INFO) << "menace: run prog " << progIdx << " ops " << pr.count << " native0 " << o0.native
				          << " handler0 " << HEX(reinterpret_cast<std::uint64_t>(h0));
			}

			std::vector<std::uint64_t> rets(pr.count, 0);
			for (std::uint32_t i = 0; i < pr.count; ++i)
			{
				const Op& op = kOps[pr.start + i];
				std::uint64_t argv[16] = {};
				for (std::uint32_t ai = 0; ai < op.argc && ai < 16; ++ai)
				{
					const std::uint64_t a = kArgs[op.argOffset + ai];
					const std::uint64_t v = a & 0x00ffffffffffffffull;
					switch (static_cast<std::uint8_t>(a >> 56))
					{
					case TAG_LIT:
						argv[ai] = v;
						break;
					case TAG_RET:
						argv[ai] = (v < i) ? rets[v] : 0;
						break;
					case TAG_TYPED:
						argv[ai] = ResolveTyped(static_cast<std::uint16_t>(v));
						break;
					case TAG_STR:
						argv[ai] = (v < static_cast<std::uint64_t>(kStringCount)) ? reinterpret_cast<std::uint64_t>(kStrings[v]) : 0;
						break;
					case TAG_PED:
						argv[ai] = static_cast<std::uint64_t>(PLAYER::PLAYER_PED_ID());
						break;
					case TAG_VEH:
						argv[ai] = static_cast<std::uint64_t>(PED::GET_VEHICLE_PED_IS_IN(PLAYER::PLAYER_PED_ID(), false));
						break;
					case TAG_PID:
						argv[ai] = static_cast<std::uint64_t>(PLAYER::PLAYER_ID());
						break;
					case TAG_BUF:
						argv[ai] = reinterpret_cast<std::uint64_t>(g_Scratch + (v & 0x3fff));
						break;
					default:
						argv[ai] = v;
						break;
					}
				}

				Diag("op %u/%u native=%u argc=%u a0=0x%llx a1=0x%llx", unsigned(i), unsigned(pr.count),
				     unsigned(op.native), unsigned(op.argc),
				     op.argc > 0 ? (unsigned long long)argv[0] : 0ull,
				     op.argc > 1 ? (unsigned long long)argv[1] : 0ull);

				NativeInvoker invoker{};
				invoker.BeginCall();
				for (std::uint32_t ai = 0; ai < op.argc && ai < 16; ++ai)
					invoker.PushArg(argv[ai]);
				invoker.EndCall(static_cast<int>(op.native), false);
				rets[i] = invoker.GetReturnValue<std::uint64_t>();
				Diag("op %u returned 0x%llx", unsigned(i), (unsigned long long)rets[i]);
			}

			Diag("RunProgram exit prog=%u ret0=0x%llx", unsigned(progIdx), (unsigned long long)rets[0]);

			if (firstRun)
				LOG(INFO) << "menace: prog " << progIdx << " done ret0 " << rets[0];
		}

		void ApplyTyped(std::uint16_t typedIdx)
		{
			for (int i = 0; i < kTypedConsumerCount; ++i)
			{
				if (kTypedConsumers[i].typed != typedIdx)
					continue;

				auto& bound = BoundMap();
				auto it = bound.find(Joaat(kTypedConsumers[i].consumer));
				if (it == bound.end() || !it->second.cmd || !it->second.prog)
					continue;

				const auto* prog = it->second.prog;
				if (prog->kind != CMD_TOGGLE && prog->kind != CMD_LOOP)
					continue;

				auto* cmd = static_cast<BoolCommand*>(it->second.cmd);
				if (cmd->GetState())
					RunProgram(prog->en);
			}
		}

		class MenaceToggleCommand : public BoolCommand
		{
			const CmdProg* m_Prog;

		public:
			MenaceToggleCommand(const MenaceEntry& e, const CmdProg* prog) :
			    BoolCommand(e.name, e.label, MakeDescription(e), e.bool_default),
			    m_Prog(prog)
			{
			}

		protected:
			void OnEnable() override
			{
				Diag("toggle OnEnable %s prog=%d", GetName().c_str(), m_Prog ? int(m_Prog->en) : -1);
				LOG(INFO) << "menace: toggle on " << GetName() << " prog " << (m_Prog ? int(m_Prog->en) : -1);
				if (m_Prog)
					RunProgram(m_Prog->en);
				Diag("toggle OnEnable done %s", GetName().c_str());
			}

			void OnDisable() override
			{
				Diag("toggle OnDisable %s prog=%d", GetName().c_str(), m_Prog ? int(m_Prog->dis) : -1);
				LOG(INFO) << "menace: toggle off " << GetName() << " prog " << (m_Prog ? int(m_Prog->dis) : -1);
				if (m_Prog)
					RunProgram(m_Prog->dis);
			}
		};

		class MenaceLoopCommand : public LoopedCommand
		{
			const CmdProg* m_Prog;
			std::uint64_t m_LastRun = 0;

		public:
			MenaceLoopCommand(const MenaceEntry& e, const CmdProg* prog) :
			    LoopedCommand(e.name, e.label, MakeDescription(e)),
			    m_Prog(prog)
			{
			}

		protected:
			void OnEnable() override
			{
				Diag("loop OnEnable %s prog=%d", GetName().c_str(), m_Prog ? int(m_Prog->en) : -1);
				LOG(INFO) << "menace: loop on " << GetName() << " prog " << (m_Prog ? int(m_Prog->en) : -1);
				m_LastRun = 0;
				if (m_Prog)
					RunProgram(m_Prog->en);
				m_LastRun = NowMs();
				Diag("loop OnEnable done %s", GetName().c_str());
			}

			void OnDisable() override
			{
				if (m_Prog && m_Prog->dis != kNoProg)
				{
					LOG(INFO) << "menace: loop off " << GetName() << " prog " << int(m_Prog->dis);
					RunProgram(m_Prog->dis);
				}
			}

			void OnTick() override
			{
				if (!m_Prog || m_Prog->en == kNoProg || m_Prog->en >= kProgramCount)
					return;

				if (kPrograms[m_Prog->en].count > 64)
				{
					const std::uint64_t now = NowMs();
					if (now - m_LastRun < 100)
						return;
					m_LastRun = now;
				}

				RunProgram(m_Prog->en);
			}
		};

		class MenaceProgramActionCommand : public Command
		{
			const CmdProg* m_Prog;

		public:
			MenaceProgramActionCommand(const MenaceEntry& e, const CmdProg* prog) :
			    Command(e.name, e.label, MakeDescription(e)),
			    m_Prog(prog)
			{
			}

		protected:
			void OnCall() override
			{
				Diag("action OnCall %s prog=%d", GetName().c_str(), m_Prog ? int(m_Prog->en) : -1);
				LOG(INFO) << "menace: action " << GetName() << " prog " << (m_Prog ? int(m_Prog->en) : -1);
				if (m_Prog)
					RunProgram(m_Prog->en);
			}

			bool IsToggle() override
			{
				return false;
			}
		};

		class MenaceEmptyActionCommand : public Command
		{
		public:
			using Command::Command;

		protected:
			void OnCall() override
			{
			}

			bool IsToggle() override
			{
				return false;
			}
		};

		class MenaceInvisibleCommand : public BoolCommand
		{
		public:
			MenaceInvisibleCommand(const MenaceEntry& e) :
			    BoolCommand(e.name, e.label, MakeDescription(e), e.bool_default)
			{
			}

		protected:
			void OnEnable() override
			{
				ENTITY::SET_ENTITY_VISIBLE(PLAYER::PLAYER_PED_ID(), false, false);
			}

			void OnDisable() override
			{
				ENTITY::SET_ENTITY_VISIBLE(PLAYER::PLAYER_PED_ID(), true, false);
			}
		};

		class MenaceSpawnVehicleCommand : public Command
		{
		public:
			using Command::Command;

		protected:
			void OnCall() override
			{
				auto* modelCmd = Commands::GetCommand<StringCommand>(Joaat("vehmodelname"));
				if (!modelCmd)
					return;

				const std::string modelName = modelCmd->GetString();
				if (modelName.empty())
					return;

				const Hash model = MISC::GET_HASH_KEY(modelName.c_str());
				if (!model)
					return;

				STREAMING::REQUEST_MODEL(model);
				for (int i = 0; i < 200 && !STREAMING::HAS_MODEL_LOADED(model); ++i)
					ScriptMgr::Yield();

				if (!STREAMING::HAS_MODEL_LOADED(model))
				{
					STREAMING::SET_MODEL_AS_NO_LONGER_NEEDED(model);
					return;
				}

				const Ped ped = PLAYER::PLAYER_PED_ID();
				const Vector3 pos = ENTITY::GET_ENTITY_COORDS(ped, true);
				const float heading = ENTITY::GET_ENTITY_HEADING(ped);
				const Vehicle veh = VEHICLE::CREATE_VEHICLE(model, pos.x, pos.y, pos.z, heading, true, false, false);
				if (!veh)
				{
					STREAMING::SET_MODEL_AS_NO_LONGER_NEEDED(model);
					return;
				}

				auto* plateCmd = Commands::GetCommand<StringCommand>(Joaat("customlicenseplate"));
				auto* usePlate = Commands::GetCommand<BoolCommand>(Joaat("usecustomlicenseplate"));
				if (plateCmd && (!usePlate || usePlate->GetState()))
				{
					const std::string plate = plateCmd->GetString();
					if (!plate.empty())
						VEHICLE::SET_VEHICLE_NUMBER_PLATE_TEXT(veh, plate.c_str());
				}

				VEHICLE::SET_VEHICLE_ON_GROUND_PROPERLY(veh, 5.0f);
				PED::SET_PED_INTO_VEHICLE(ped, veh, -1);
				STREAMING::SET_MODEL_AS_NO_LONGER_NEEDED(model);
			}

			bool IsToggle() override
			{
				return false;
			}
		};

		class MenaceFloatCommand : public FloatCommand
		{
			int m_Idx;

		public:
			MenaceFloatCommand(const MenaceEntry& e) :
			    FloatCommand(e.name, e.label, MakeDescription(e), e.min_value, e.max_value, e.float_default),
			    m_Idx(FindTyped(e.name))
			{
				if (m_Idx >= 0)
				{
					g_Typed[m_Idx].kind = CMD_FLOAT;
					g_Typed[m_Idx].ptr = this;
				}
			}

		protected:
			void OnChange() override
			{
				if (m_Idx >= 0)
					ApplyTyped(static_cast<std::uint16_t>(m_Idx));
			}
		};

		class MenaceIntCommand : public IntCommand
		{
			int m_Idx;

		public:
			MenaceIntCommand(const MenaceEntry& e) :
			    IntCommand(e.name, e.label, MakeDescription(e), static_cast<int>(e.min_value), static_cast<int>(e.max_value), e.int_default),
			    m_Idx(FindTyped(e.name))
			{
				if (m_Idx >= 0)
				{
					g_Typed[m_Idx].kind = CMD_INT;
					g_Typed[m_Idx].ptr = this;
				}
			}

		protected:
			void OnChange() override
			{
				if (m_Idx >= 0)
					ApplyTyped(static_cast<std::uint16_t>(m_Idx));
			}
		};

		class MenaceStringCommandImpl : public MenaceStringCommand
		{
			int m_Idx;

		public:
			MenaceStringCommandImpl(const MenaceEntry& e) :
			    MenaceStringCommand(e),
			    m_Idx(FindTyped(e.name))
			{
				if (m_Idx >= 0)
				{
					g_Typed[m_Idx].kind = CMD_STRING;
					g_Typed[m_Idx].ptr = this;
				}
			}

		protected:
			void OnChange() override
			{
				if (m_Idx >= 0)
					ApplyTyped(static_cast<std::uint16_t>(m_Idx));
			}
		};
	}

	void MenaceRuntime::OnAction(joaat_t hash, std::function<void()> handler)
	{
		ActionHandlers()[hash] = std::move(handler);
	}

	void MenaceRuntime::Dispatch(joaat_t hash)
	{
		auto& handlers = ActionHandlers();
		auto it = handlers.find(hash);
		if (it != handlers.end() && it->second)
			it->second();
	}

	int MenaceEntryCount()
	{
		return kMenaceEntryCount;
	}

	int RegisterMenaceCommands()
	{
		int created = 0;
		auto& bound = BoundMap();

		for (const auto& e : kMenaceEntries)
		{
			if (e.alias)
				continue;

			const joaat_t hash = Joaat(e.name);
			if (Commands::GetCommand(hash))
				continue;

			const CmdProg* prog = FindProg(e.name);
			Command* cmd = nullptr;

			switch (e.kind)
			{
			case MenaceKind::Bool:
				if (prog && prog->kind == CMD_LOOP && prog->en != kNoProg)
					cmd = new MenaceLoopCommand(e, prog);
				else if (prog && prog->en != kNoProg)
					cmd = new MenaceToggleCommand(e, prog);
				else if (std::strcmp(e.name, "invisible_bool") == 0)
					cmd = new MenaceInvisibleCommand(e);
				else
					cmd = new BoolCommand(e.name, e.label, MakeDescription(e), e.bool_default);
				break;
			case MenaceKind::Action:
				if (std::strcmp(e.name, "spawnvehicle") == 0)
					cmd = new MenaceSpawnVehicleCommand(e.name, e.label, MakeDescription(e));
				else if (prog && prog->en != kNoProg)
					cmd = new MenaceProgramActionCommand(e, prog);
				else
					cmd = new MenaceEmptyActionCommand(e.name, e.label, MakeDescription(e));
				break;
			case MenaceKind::Float:
				cmd = new MenaceFloatCommand(e);
				break;
			case MenaceKind::Int:
				cmd = new MenaceIntCommand(e);
				break;
			case MenaceKind::String:
				cmd = new MenaceStringCommandImpl(e);
				break;
			}

			if (cmd)
			{
				if (prog)
					bound[hash] = Bound{prog, cmd};
				++created;
			}
		}

		Diag("register start entries=%d progs=%u", int(kMenaceEntryCount), unsigned(kProgramCount));
		LOG(INFO) << "menace: registered " << created << " commands, bound " << bound.size();
		Diag("register done created=%d bound=%zu", created, bound.size());
		return created;
	}
}
