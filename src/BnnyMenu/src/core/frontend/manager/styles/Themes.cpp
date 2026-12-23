#include "Themes.hpp"
#include "core/commands/ColorCommand.hpp"
#include "game/frontend/submenus/Settings/GUISettings.hpp"

namespace BnnyMenu
{
	// BnnyMenu terminal palette: phosphor green on near-black, flat panels,
	// sharp corners. One accent carries every selected/positive state.
	void DefaultStyle()
	{
		ImGuiStyle& style = ImGui::GetStyle();
		style.Colors[ImGuiCol_Text] = ImVec4(0.808f, 0.965f, 0.839f, 1.00f);
		style.Colors[ImGuiCol_TextDisabled] = ImVec4(0.478f, 0.627f, 0.518f, 1.00f);
		style.Colors[ImGuiCol_WindowBg] = ImVec4(0.016f, 0.027f, 0.020f, 1.00f);
		style.Colors[ImGuiCol_ChildBg] = ImVec4(0.035f, 0.055f, 0.039f, 1.00f);
		style.Colors[ImGuiCol_PopupBg] = ImVec4(0.027f, 0.043f, 0.031f, 0.98f);
		style.Colors[ImGuiCol_Border] = ImVec4(0.102f, 0.173f, 0.122f, 0.90f);
		style.Colors[ImGuiCol_BorderShadow] = ImVec4(0.0f, 0.0f, 0.0f, 0.0f);
		style.Colors[ImGuiCol_FrameBg] = ImVec4(0.059f, 0.094f, 0.067f, 1.00f);
		style.Colors[ImGuiCol_FrameBgHovered] = ImVec4(0.094f, 0.176f, 0.114f, 1.00f);
		style.Colors[ImGuiCol_FrameBgActive] = ImVec4(0.133f, 0.255f, 0.161f, 1.00f);
		style.Colors[ImGuiCol_TitleBg] = ImVec4(0.016f, 0.027f, 0.020f, 1.00f);
		style.Colors[ImGuiCol_TitleBgActive] = ImVec4(0.035f, 0.055f, 0.039f, 1.00f);
		style.Colors[ImGuiCol_TitleBgCollapsed] = ImVec4(0.016f, 0.027f, 0.020f, 1.00f);
		style.Colors[ImGuiCol_MenuBarBg] = ImVec4(0.035f, 0.055f, 0.039f, 1.00f);
		style.Colors[ImGuiCol_Tab] = ImVec4(0.059f, 0.094f, 0.067f, 1.00f);
		style.Colors[ImGuiCol_TabHovered] = ImVec4(0.133f, 0.255f, 0.161f, 1.00f);
		style.Colors[ImGuiCol_TabActive] = ImVec4(0.227f, 0.910f, 0.431f, 0.24f);
		style.Colors[ImGuiCol_TabUnfocused] = ImVec4(0.035f, 0.055f, 0.039f, 1.00f);
		style.Colors[ImGuiCol_TabUnfocusedActive] = ImVec4(0.059f, 0.094f, 0.067f, 1.00f);
		style.Colors[ImGuiCol_ScrollbarBg] = ImVec4(0.016f, 0.027f, 0.020f, 0.90f);
		style.Colors[ImGuiCol_ScrollbarGrab] = ImVec4(0.102f, 0.173f, 0.122f, 1.00f);
		style.Colors[ImGuiCol_ScrollbarGrabHovered] = ImVec4(0.212f, 0.376f, 0.251f, 1.00f);
		style.Colors[ImGuiCol_ScrollbarGrabActive] = ImVec4(0.227f, 0.910f, 0.431f, 1.00f);
		style.Colors[ImGuiCol_CheckMark] = ImVec4(0.227f, 0.910f, 0.431f, 1.00f);
		style.Colors[ImGuiCol_SliderGrab] = ImVec4(0.227f, 0.910f, 0.431f, 0.85f);
		style.Colors[ImGuiCol_SliderGrabActive] = ImVec4(0.478f, 1.00f, 0.635f, 1.00f);
		style.Colors[ImGuiCol_Button] = ImVec4(0.059f, 0.094f, 0.067f, 1.00f);
		style.Colors[ImGuiCol_ButtonHovered] = ImVec4(0.133f, 0.255f, 0.161f, 1.00f);
		style.Colors[ImGuiCol_ButtonActive] = ImVec4(0.227f, 0.910f, 0.431f, 0.90f);
		style.Colors[ImGuiCol_Header] = ImVec4(0.133f, 0.255f, 0.161f, 0.80f);
		style.Colors[ImGuiCol_HeaderHovered] = ImVec4(0.227f, 0.910f, 0.431f, 0.28f);
		style.Colors[ImGuiCol_HeaderActive] = ImVec4(0.227f, 0.910f, 0.431f, 0.45f);
		style.Colors[ImGuiCol_Separator] = ImVec4(0.102f, 0.173f, 0.122f, 1.00f);
		style.Colors[ImGuiCol_SeparatorHovered] = ImVec4(0.227f, 0.910f, 0.431f, 0.60f);
		style.Colors[ImGuiCol_SeparatorActive] = ImVec4(0.227f, 0.910f, 0.431f, 0.90f);
		style.Colors[ImGuiCol_ResizeGrip] = ImVec4(0.102f, 0.173f, 0.122f, 0.60f);
		style.Colors[ImGuiCol_ResizeGripHovered] = ImVec4(0.227f, 0.910f, 0.431f, 0.55f);
		style.Colors[ImGuiCol_ResizeGripActive] = ImVec4(0.227f, 0.910f, 0.431f, 0.85f);
		style.Colors[ImGuiCol_TextSelectedBg] = ImVec4(0.227f, 0.910f, 0.431f, 0.28f);
		style.Colors[ImGuiCol_NavCursor] = ImVec4(0.227f, 0.910f, 0.431f, 1.00f);

		// Flat terminal: no rounded corners, tight frame, no outer borders.
		style.WindowRounding = style.ChildRounding = style.FrameRounding = 0.0f;
		style.GrabRounding = style.PopupRounding = style.ScrollbarRounding = style.TabRounding = 0.0f;
		style.WindowBorderSize = 0.0f;
		style.FrameBorderSize = 0.0f;
		style.PopupBorderSize = 1.0f;
		style.WindowPadding = ImVec2(12.0f, 12.0f);
		style.FramePadding = ImVec2(8.0f, 4.0f);
		style.ItemSpacing = ImVec2(8.0f, 6.0f);
		style.ScrollbarSize = 8.0f;
	}

	void SetupStyle()
	{
		DefaultStyle();
		InitializeColorCommands();
		ApplyThemeToImGui();
	}
}
