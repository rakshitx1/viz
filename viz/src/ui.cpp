#include "viz/ui.hpp"

#include "imgui.h"

#include <cstdarg>

namespace viz::ui {

bool begin(const char* title, bool auto_resize) {
    const ImGuiWindowFlags flags = auto_resize ? ImGuiWindowFlags_AlwaysAutoResize : ImGuiWindowFlags_None;
    return ImGui::Begin(title, nullptr, flags);
}

bool begin_overlay(const char* id, Vec2 pos) {
    ImGui::SetNextWindowPos(ImVec2(pos.x, pos.y), ImGuiCond_Always);
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings;
    return ImGui::Begin(id, nullptr, flags);
}

bool begin_overlay_top_right(const char* id, Vec2 margin) {
    const ImVec2 disp = ImGui::GetIO().DisplaySize;
    ImGui::SetNextWindowPos(ImVec2(disp.x - margin.x, margin.y), ImGuiCond_Always, ImVec2(1.0f, 0.0f));
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings;
    return ImGui::Begin(id, nullptr, flags);
}

void end() {
    ImGui::End();
}

void set_next_window_pos(Vec2 pos, bool first_use_only) {
    ImGui::SetNextWindowPos(ImVec2(pos.x, pos.y), first_use_only ? ImGuiCond_FirstUseEver : ImGuiCond_Always);
}

void same_line() {
    ImGui::SameLine();
}

void text(const char* fmt, ...) {
    va_list args;
    va_start(args, fmt);
    ImGui::TextV(fmt, args);
    va_end(args);
}

void text_colored(const Color& color, const char* fmt, ...) {
    va_list args;
    va_start(args, fmt);
    ImGui::TextColoredV(ImVec4(color.r, color.g, color.b, color.a), fmt, args);
    va_end(args);
}

void separator() {
    ImGui::Separator();
}

bool button(const char* label) {
    return ImGui::Button(label);
}

bool toggle_button(const char* label, bool active) {
    if (active) {
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.75f, 0.18f, 0.18f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.88f, 0.25f, 0.25f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.62f, 0.12f, 0.12f, 1.0f));
    }
    const bool clicked = ImGui::Button(label);
    if (active) {
        ImGui::PopStyleColor(3);
    }
    return clicked;
}

bool checkbox(const char* label, bool* value) {
    return ImGui::Checkbox(label, value);
}

bool slider_float(const char* label, float* value, float min_val, float max_val) {
    return ImGui::SliderFloat(label, value, min_val, max_val);
}

bool slider_int(const char* label, int* value, int min_val, int max_val) {
    return ImGui::SliderInt(label, value, min_val, max_val);
}

bool color_edit(const char* label, Color* color) {
    float c[4] = {color->r, color->g, color->b, color->a};
    const bool changed = ImGui::ColorEdit4(label, c);
    if (changed) {
        color->r = c[0];
        color->g = c[1];
        color->b = c[2];
        color->a = c[3];
    }
    return changed;
}

void set_font_scale(float scale) {
    if (ImGui::GetCurrentContext() && scale > 0.0f) {
        ImGui::GetIO().FontGlobalScale = scale;
    }
}

bool want_capture_mouse() {
    return ImGui::GetCurrentContext() && ImGui::GetIO().WantCaptureMouse;
}

bool want_capture_keyboard() {
    return ImGui::GetCurrentContext() && ImGui::GetIO().WantCaptureKeyboard;
}

void legend(const char* id, Vec2 pos, const std::vector<LegendEntry>& entries) {
    if (entries.empty()) {
        return;
    }
    if (begin_overlay(id, pos)) {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const float box_sz = ImGui::GetTextLineHeight() * 0.78f;
        for (const LegendEntry& e : entries) {
            const ImVec2 p = ImGui::GetCursorScreenPos();
            const float y_pad = (ImGui::GetTextLineHeight() - box_sz) * 0.5f;
            const ImU32 col = ImGui::ColorConvertFloat4ToU32(ImVec4(e.color.r, e.color.g, e.color.b, e.color.a));
            dl->AddRectFilled(ImVec2(p.x, p.y + y_pad), ImVec2(p.x + box_sz, p.y + y_pad + box_sz), col, 2.0f);
            ImGui::Dummy(ImVec2(box_sz, ImGui::GetTextLineHeight()));
            ImGui::SameLine();
            ImGui::TextUnformatted(e.label.c_str());
        }
    }
    end();
}

} // namespace viz::ui
