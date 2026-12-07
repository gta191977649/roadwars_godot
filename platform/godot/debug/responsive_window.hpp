#pragma once
#include <algorithm>
#include <imgui.h>
#include <imgui_internal.h>

namespace roadwars::extensions {
// Apply before Begin/Draw, so clipping, scrolling and input use the resized window.
inline void constrain_debug_window(const char* name) {
    const auto display = ImGui::GetIO().DisplaySize;
    const ImVec2 maximum(std::max(1.f, display.x), std::max(1.f, display.y));
    auto* window = ImGui::FindWindowByName(name);
    const auto& next = ImGui::GetCurrentContext()->NextWindowData;
    ImVec2 size = window ? window->SizeFull : ImVec2(400, 300);
    if ((next.Flags & ImGuiNextWindowDataFlags_HasSize) &&
        (!window || (window->SetWindowSizeAllowFlags & next.SizeCond))) {
        if (next.SizeVal.x > 0)
            size.x = next.SizeVal.x;
        if (next.SizeVal.y > 0)
            size.y = next.SizeVal.y;
    }
    size.x = std::min(size.x, maximum.x);
    size.y = std::min(size.y, maximum.y);
    ImVec2 position = window ? window->Pos : ImVec2(12, 12);
    if ((next.Flags & ImGuiNextWindowDataFlags_HasPos) &&
        (!window || (window->SetWindowPosAllowFlags & next.PosCond)))
        position = ImVec2(next.PosVal.x - size.x * next.PosPivotVal.x,
                          next.PosVal.y - size.y * next.PosPivotVal.y);
    position.x = std::clamp(position.x, 0.f, maximum.x - size.x);
    position.y = std::clamp(position.y, 0.f, maximum.y - size.y);
    ImGui::SetNextWindowPos(position, ImGuiCond_Always);
    ImGui::SetNextWindowSizeConstraints(
        ImVec2(std::min(100.f, maximum.x), std::min(60.f, maximum.y)), maximum);
}

inline bool begin_debug_window(const char* name, bool* open = nullptr, ImGuiWindowFlags flags = 0) {
    constrain_debug_window(name);
    return ImGui::Begin(name, open, flags | ImGuiWindowFlags_HorizontalScrollbar);
}
} // namespace roadwars::extensions
