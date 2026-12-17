#include "viz/ui.hpp"

#include "imgui.h"

#include <cstdarg>

namespace viz::ui {

    bool begin(const char *title, bool auto_resize) {
        const ImGuiWindowFlags flags = auto_resize ? ImGuiWindowFlags_AlwaysAutoResize : ImGuiWindowFlags_None;
        return ImGui::Begin(title, nullptr, flags);
    }

    bool begin_overlay(const char *id, Vec2 pos) {
        ImGui::SetNextWindowPos(ImVec2(pos.x, pos.y), ImGuiCond_Always);
        const ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings;
        return ImGui::Begin(id, nullptr, flags);
    }

    void end() { ImGui::End(); }

    void set_next_window_pos(Vec2 pos, bool first_use_only) { ImGui::SetNextWindowPos(ImVec2(pos.x, pos.y), first_use_only ? ImGuiCond_FirstUseEver : ImGuiCond_Always); }

    void same_line() { ImGui::SameLine(); }

    void text(const char *fmt, ...) {
        va_list args;
        va_start(args, fmt);
        ImGui::TextV(fmt, args);
        va_end(args);
    }

    void separator() { ImGui::Separator(); }

    bool button(const char *label) { return ImGui::Button(label); }

    bool checkbox(const char *label, bool *value) { return ImGui::Checkbox(label, value); }

    bool slider_float(const char *label, float *value, float min_val, float max_val) { return ImGui::SliderFloat(label, value, min_val, max_val); }

    bool slider_int(const char *label, int *value, int min_val, int max_val) { return ImGui::SliderInt(label, value, min_val, max_val); }

    bool color_edit(const char *label, Color *color) {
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

    bool want_capture_mouse() { return ImGui::GetCurrentContext() && ImGui::GetIO().WantCaptureMouse; }

    bool want_capture_keyboard() { return ImGui::GetCurrentContext() && ImGui::GetIO().WantCaptureKeyboard; }

} // namespace viz::ui
