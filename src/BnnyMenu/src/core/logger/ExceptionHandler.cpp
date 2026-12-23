#include "ExceptionHandler.hpp"

#include "StackTrace.hpp"

#include <hde64.h>

#include <atomic>

namespace BnnyMenu
{
	ExceptionHandler::ExceptionHandler()
	{
		LOG(INFO) << "ExceptionHandler initialized";
		m_OldErrorMode = SetErrorMode(0);
		m_Handler = reinterpret_cast<void*>(SetUnhandledExceptionFilter(&VectoredExceptionHandler));
	}

	ExceptionHandler::~ExceptionHandler()
	{
		SetErrorMode(m_OldErrorMode);
		SetUnhandledExceptionFilter(reinterpret_cast<decltype(&VectoredExceptionHandler)>(m_Handler));
	}

	inline static StackTrace trace;

	// The filter can re-enter through its own logging. One pass at a time is
	// all that is safe; anything deeper goes straight to the game's handler.
	// Not thread_local: a manually mapped image has no loader-allocated TLS
	// block, so this would dereference a TEB slot the loader never set up.
	static int s_HandlerDepth = 0;

	// A single faulting instruction in a hot loop used to be resumed forever.
	// The cap turns an unrecoverable crash into a real one instead of a hang.
	static std::atomic<unsigned> s_Recoveries{0};

	static bool CaptureStackTrace(EXCEPTION_POINTERS* exception_info)
	{
		__try
		{
			trace.NewStackTrace(exception_info);
			return true;
		}
		__except (EXCEPTION_EXECUTE_HANDLER)
		{
			return false;
		}
	}

	static bool DecodeInstruction(uint64_t rip, hde64s* opcode)
	{
		__try
		{
			hde64_disasm(reinterpret_cast<void*>(rip), opcode);
			return true;
		}
		__except (EXCEPTION_EXECUTE_HANDLER)
		{
			return false;
		}
	}

	LONG VectoredExceptionHandler(EXCEPTION_POINTERS* exception_info)
	{
		if (s_HandlerDepth != 0)
			return EXCEPTION_CONTINUE_SEARCH;

		s_HandlerDepth = 1;

		if (!exception_info || !exception_info->ExceptionRecord || !exception_info->ContextRecord)
		{
			s_HandlerDepth = 0;
			return EXCEPTION_CONTINUE_SEARCH;
		}

		const auto exception_code = exception_info->ExceptionRecord->ExceptionCode;
		if (exception_code == EXCEPTION_BREAKPOINT || exception_code == DBG_PRINTEXCEPTION_C || exception_code == DBG_PRINTEXCEPTION_WIDE_C)
		{
			s_HandlerDepth = 0;
			return EXCEPTION_CONTINUE_SEARCH;
		}

		if (CaptureStackTrace(exception_info))
		{
			LOG(FATAL) << trace;
		}
		else
		{
			LOG(FATAL) << "exception 0x" << std::hex << exception_code << std::dec
			           << " at 0x" << reinterpret_cast<void*>(exception_info->ContextRecord->Rip);
		}

		// Only an access violation is worth a resume attempt. Other exception
		// classes carry no access type in ExceptionInformation[0]; guessing at
		// them and rewriting RIP is what turns a clean fault into corruption.
		if (exception_code != EXCEPTION_ACCESS_VIOLATION || exception_info->ExceptionRecord->NumberParameters < 2)
		{
			s_HandlerDepth = 0;
			return EXCEPTION_CONTINUE_SEARCH;
		}

		if (s_Recoveries.fetch_add(1, std::memory_order_relaxed) >= 32)
		{
			LOG(FATAL) << "exception recovery limit reached; leaving the fault to the game";
			s_HandlerDepth = 0;
			return EXCEPTION_CONTINUE_SEARCH;
		}

		auto* context = exception_info->ContextRecord;
		auto* record = exception_info->ExceptionRecord;

		if (record->ExceptionInformation[0] == EXCEPTION_EXECUTE_FAULT)
		{
			auto return_address_ptr = reinterpret_cast<uint64_t*>(context->Rsp);
			if (IsBadReadPtr(return_address_ptr, 8))
			{
				LOG(FATAL) << "cannot resume: no valid return address";
				s_HandlerDepth = 0;
				return EXCEPTION_CONTINUE_SEARCH;
			}

			context->Rip = *return_address_ptr;
			context->Rsp += 8;
		}
		else
		{
			hde64s opcode{};
			if (!DecodeInstruction(context->Rip, &opcode))
			{
				s_HandlerDepth = 0;
				return EXCEPTION_CONTINUE_SEARCH;
			}

			if ((opcode.flags & F_ERROR) || opcode.len == 0 || opcode.len > 15)
			{
				LOG(FATAL) << "cannot resume: undecodable instruction";
				s_HandlerDepth = 0;
				return EXCEPTION_CONTINUE_SEARCH;
			}

			if (opcode.opcode == 0xFF && opcode.modrm_reg == 4) // JMP (FF /4)
			{
				auto return_address_ptr = reinterpret_cast<uint64_t*>(context->Rsp);
				if (IsBadReadPtr(return_address_ptr, 8))
				{
					LOG(FATAL) << "cannot resume: no valid return address";
					s_HandlerDepth = 0;
					return EXCEPTION_CONTINUE_SEARCH;
				}

				context->Rip = *return_address_ptr;
				context->Rsp += 8;
			}
			else
			{
				context->Rip += opcode.len;

				if (opcode.opcode == 0x8B && opcode.modrm_mod != 3)
				{
					const uint8_t regIdx = opcode.rex_r << 3 | opcode.modrm_reg;
					switch (regIdx)
					{
					case 0: context->Rax = 0; break;
					case 1: context->Rcx = 0; break;
					case 2: context->Rdx = 0; break;
					case 3: context->Rbx = 0; break;
					case 4: context->Rsp = 0; break;
					case 5: context->Rbp = 0; break;
					case 6: context->Rsi = 0; break;
					case 7: context->Rdi = 0; break;
					case 8: context->R8 = 0; break;
					case 9: context->R9 = 0; break;
					case 10: context->R10 = 0; break;
					case 11: context->R11 = 0; break;
					case 12: context->R12 = 0; break;
					case 13: context->R13 = 0; break;
					case 14: context->R14 = 0; break;
					case 15: context->R15 = 0; break;
					}
				}
			}
		}

		s_HandlerDepth = 0;
		return EXCEPTION_CONTINUE_EXECUTION;
	}
}

static BnnyMenu::ExceptionHandler _ExceptionHandler{};
