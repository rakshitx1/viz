#pragma once

#include "viz/types.hpp"

#include <string>
#include <vector>

namespace viz::ui {

bool begin(const char* title, bool auto_resize = false);
bool begin_overlay(const char* id, Vec2 pos);
bool begin_overlay_top_right(const char* id, Vec2 margin = {12.0f, 12.0f});
void end();

void set_next_window_pos(Vec2 pos, bool first_use_only = false);
void same_line();

void text(const char* fmt, ...);
void text_colored(const Color& color, const char* fmt, ...);
void separator();
bool button(const char* label);
bool toggle_button(const char* label, bool active);
bool checkbox(const char* label, bool* value);
bool slider_float(const char* label, float* value, float min_val, float max_val);
bool slider_int(const char* label, int* value, int min_val, int max_val);
bool color_edit(const char* label, Color* color);

void set_font_scale(float scale);

bool want_capture_mouse();
bool want_capture_keyboard();

struct LegendEntry {
    std::string label;
    Color color;
};

void legend(const char* id, Vec2 pos, const std::vector<LegendEntry>& entries);

} // namespace viz::ui
