#include "demo.hpp"

#include <viz/viz.hpp>

#include <memory>
#include <vector>

std::vector<DemoEntry> &demo_registry() {
    static std::vector<DemoEntry> entries;
    return entries;
}

int main() {
    // 1. Starting conditions
    viz::App app("Viz Playground");
    std::unique_ptr<Demo> active_demo;
    bool menu_open = true;

    // 2. Main loop
    for (; app.step();) {
        if (active_demo && !viz::ui::want_capture_keyboard() && app.window().key_pressed(viz::Key::Escape)) {
            menu_open = !menu_open;
        }

        if (active_demo) {
            active_demo->step(app, !menu_open);
        } else {
            app.set_2d(false);
            app.set_auto_camera(true);
            app.draw.grid_3d(10.0f, 1.0f);
            app.draw.axes_3d(2.0f);
        }

        if (!menu_open && active_demo) {
            if (viz::ui::begin_overlay("##nav", {12.0f, 12.0f})) {
                if (viz::ui::button("< Demos")) {
                    menu_open = true;
                }
                viz::ui::same_line();
                viz::ui::text(" %s", active_demo->name());
            }
            viz::ui::end();
        } else {
            viz::ui::set_next_window_pos({12.0f, 12.0f}, true);
            if (viz::ui::begin("Viz Demos", true)) {
                if (active_demo) {
                    if (viz::ui::button("Resume Current Demo")) {
                        menu_open = false;
                    }
                    viz::ui::separator();
                } else {
                    viz::ui::text("Select a demo to launch:");
                    viz::ui::separator();
                }

                for (const DemoEntry &entry : demo_registry()) {
                    if (viz::ui::button(entry.name)) {
                        active_demo = entry.create();
                        app.reset_camera();
                        app.set_2d(false);
                        app.set_auto_camera(true);
                        active_demo->init(app);
                        menu_open = false;
                    }
                    viz::ui::same_line();
                    viz::ui::text("- %s", entry.description);
                }
            }
            viz::ui::end();
        }
    }

    return 0;
}
