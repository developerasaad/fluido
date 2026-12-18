// Shared driver for the interaction tests, the port of the `Rig` in the
// upstream tests/interaction.rs: runs UI code frame by frame with scripted
// input and the reference relayout retries.

#pragma once

#include <fluido/context.hpp>
#include <fluido/geometry.hpp>
#include <fluido/input.hpp>
#include <fluido/ui.hpp>
#include <fluido/widgets/panel.hpp>

#include <functional>
#include <vector>

namespace fluido::test {

struct Rig {
    Context ctx;
    double t = 0.0;

    void frame(const std::vector<Event>& ev, const std::function<void(Context&)>& f) {
        t += 1.0 / 60.0;
        ctx.begin_frame(vec2(800.0f, 600.0f), 1.0f, t, ev);
        f(ctx);
        ctx.end_frame();
        for (int i = 0; i < 3; ++i) {
            if (!ctx.wants_relayout()) break;
            ctx.begin_frame(vec2(800.0f, 600.0f), 1.0f, t, {});
            f(ctx);
            ctx.end_frame();
        }
    }
    void idle(int n, const std::function<void(Context&)>& f) {
        for (int i = 0; i < n; ++i) frame({}, f);
    }
    void click(const Vec2& p, const std::function<void(Context&)>& f) {
        frame({Event::pointer_moved(p)}, f);
        frame({Event::pointer_down()}, f);
        frame({Event::pointer_up()}, f);
        frame({}, f);
    }
    void drag(const Vec2& a, const Vec2& b, const std::function<void(Context&)>& f) {
        frame({Event::pointer_moved(a)}, f);
        frame({Event::pointer_down()}, f);
        for (int i = 1; i <= 20; ++i) {
            frame({Event::pointer_moved(a.lerp(b, static_cast<float>(i) / 20.0f))}, f);
        }
        idle(30, f);
        frame({Event::pointer_up()}, f);
        frame({}, f);
    }
};

inline void page(Context& ctx, const std::function<void(Ui&)>& f) {
    region(ctx, Id::make("page"), rect(50.0f, 50.0f, 600.0f, 500.0f), f);
}

}  // namespace fluido::test
