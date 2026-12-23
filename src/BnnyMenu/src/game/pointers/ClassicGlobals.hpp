#pragma once
// ClassicGlobals.hpp - the five globals an external menu needs before it can
// walk anything: World, ReplayInterface, Viewport, Camera, BlipList.
//
// These are the names the public tables use, and the signatures below are the
// classic ones. They are declared here so the same scanner that measures
// Pointers.cpp can measure these too, and so a feature can resolve them by
// pattern instead of taking an RVA from a forum post.
//
// RVAs for build 1.73 - 1158.13 live in Offsets1158.hpp; this file is the
// evidence they were measured from.

#include "core/memory/Pattern.hpp"

namespace BnnyMenu::Classic
{
	// mov rax, [rip+x] ; mov rcx, [rax+8] ; test rcx,rcx ; je .. ; mov eax,[rcx+..]
	constexpr auto worldPtrn = Pattern<"48 8B 05 ? ? ? ? 48 8B 48 08 48 85 C9 74 52 8B 81">("World");

	// mov rax, [rip+x] ; mov word [rip+y], cx ; mov [rax+rdx*8], r13
	constexpr auto replayInterfacePtrn =
	    Pattern<"48 8B 05 ? ? ? ? 66 89 0D ? ? ? ? 4C 89 2C D0">("ReplayInterface");

	// mov rdx, [rip+x] ; lea rbp, [rip+y] ; mov rcx, rbp
	constexpr auto viewportPtrn = Pattern<"48 8B 15 ? ? ? ? 48 8D 2D ? ? ? ? 48 8B CD">("Viewport");

	// mov rax, [rip+x] ; mov rbx, [rax+..] ; jmp
	constexpr auto cameraPtrn = Pattern<"48 8B 05 ? ? ? ? 48 8B 98 ? ? ? ? EB">("Camera");

	// lea r8, [rip+x] ; movzx eax, cx
	constexpr auto blipListPtrn = Pattern<"4C 8D 05 ? ? ? ? 0F B7 C1">("BlipList");

	// Where each match lands, and which operand carries the global. Offset 3 is
	// the disp32 of a 7-byte `mov reg, [rip+disp]`; offset 7 for the Viewport
	// form, where the lea's own operand is the second field.
	struct Location
	{
		const char* Name;
		std::uint32_t Match;
		std::uint32_t Disp;
	};

	inline constexpr Location kLocations[] = {
	    {"World", 0, 3},
	    {"ReplayInterface", 0, 3},
	    {"Viewport", 0, 3},
	    {"Camera", 0, 3},
	    {"BlipList", 0, 3},
	};
}
