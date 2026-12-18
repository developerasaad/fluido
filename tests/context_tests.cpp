#include "test_harness.hpp"

#include <fluido/ui.hpp>

#include <cassert>

using namespace fluido;

static void frame(Context& ctx, const std::vector<Event>& ev, auto&& f) {
    static double t = 0;
    t += 1.0 / 60.0;
    ctx.begin_frame(vec2(200.0f, 200.0f), 1.0f, t, ev);
    f(ctx);
    ctx.end_frame();
}

static void run_all_context_tests() {
    // Port of the upstream context tests.
    {
        // topmost_layer_gets_the_click
        Context ctx;
        const Id low = Id::make("low");
        const Id high = Id::make("high");
        std::pair<bool, bool> got{false, false};
        const auto run = [&](Context& c, const std::vector<Event>& ev) {
            frame(c, ev, [&](Context& cc) {
                const std::size_t a = cc.layer(Id::make("a"), Order::Content);
                const std::size_t b = cc.layer(Id::make("b"), Order::Popup);
                const Rect r = rect(0.0f, 0.0f, 100.0f, 100.0f);
                if (cc.interact(high, r, r, b, Sense::Click).clicked) got.second = true;
                if (cc.interact(low, r, r, a, Sense::Click).clicked) got.first = true;
            });
        };
        run(ctx, {Event::pointer_moved(vec2(10.0f, 10.0f))});
        run(ctx, {Event::pointer_down()});
        run(ctx, {Event::pointer_up()});
        std::printf("topmost: %d %d\n", got.first, got.second);
        assert(!got.first && got.second);
    }
    {
        // tab_moves_focus_and_space_clicks
        Context ctx;
        const Id a = Id::make("a");
        const Id b = Id::make("b");
        std::optional<Id> clicked;
        const auto run = [&](Context& c, const std::vector<Event>& ev) {
            frame(c, ev, [&](Context& cc) {
                const std::size_t l = cc.layer(Id::make("l"), Order::Content);
                for (const Id id : {a, b}) {
                    cc.focusable(id);
                    if (cc.interact(id, rect(0.0f, 0.0f, 9.0f, 9.0f), Rect::EVERYTHING(), l, Sense::Click).clicked) {
                        clicked = id;
                    }
                }
            });
        };
        run(ctx, {});
        run(ctx, {Event::key(Key::Tab())});
        run(ctx, {Event::key(Key::Tab())});
        run(ctx, {Event::key(Key::Space())});
        std::printf("focus click: %s\n", clicked ? "yes" : "no");
        assert(clicked == std::optional<Id>(b));
    }
    {
        // glass_flips_with_hysteresis
        Context ctx;
        const Id id = Id::make("g");
        const auto settle = [&](Context& c, float luma) {
            float d = 0;
            for (int i = 0; i < 120; ++i) {
                c.apply_stats({{id.value, luma, 0.0f}});
                frame(c, {}, [&](Context& cc) { d = cc.backdrop(id, true).darkness; });
            }
            return d;
        };
        assert(settle(ctx, 0.9f) == 0.0f);
        assert(settle(ctx, 0.36f) == 0.0f);
        assert(settle(ctx, 0.1f) == 1.0f);
        assert(settle(ctx, 0.36f) == 1.0f);
        assert(settle(ctx, 0.6f) == 0.0f);
        std::printf("hysteresis ok\n");
    }
    {
        // morph_follows_its_view_and_travels_to_a_new_one
        Context ctx;
        const Id key = Id::make("cover");
        const Id grid = Id::make("grid");
        const Id detail = Id::make("detail");
        const Rect small = rect(10.0f, 10.0f, 50.0f, 50.0f);
        const Rect large = rect(100.0f, 100.0f, 200.0f, 200.0f);
        Rect shown;
        frame(ctx, {}, [&](Context& c) { shown = c.morph(key, grid, small); });
        assert(shown == small);
        const Rect moved = small.translate(vec2(0.0f, 30.0f));
        frame(ctx, {}, [&](Context& c) { shown = c.morph(key, grid, moved); });
        assert(shown == moved);
        frame(ctx, {}, [&](Context& c) { shown = c.morph(key, detail, large); });
        assert(shown.width() < large.width() && shown.min.x < large.min.x);
        assert(ctx.is_morphing(key));
        for (int i = 0; i < 120; ++i) {
            frame(ctx, {}, [&](Context& c) { shown = c.morph(key, detail, large); });
        }
        assert(shown == large);
        assert(!ctx.is_morphing(key));
        std::printf("morph ok\n");
    }
    {
        // Ui layout: a row of two labels then a card.
        Context ctx;
        for (int i = 0; i < 6; ++i) {
            frame(ctx, {}, [&](Context& c) {
                const std::size_t l = c.layer(Id::make("page"), Order::Content);
                Ui ui(c, l, Id::make("page"), rect(10.0f, 10.0f, 300.0f, 400.0f));
                const Rect a = ui.label("Alpha").rect;
                const Rect b = ui.label("Beta").rect;
                assert(a.width() > 1.0f && b.width() > 1.0f);
                assert(b.min.y >= a.max.y - 0.01f);
                ui.horizontal([&](Ui& row) {
                    const Rect c1 = row.label("One").rect;
                    const Rect c2 = row.label("Two").rect;
                    assert(c1.min.x < c2.min.x && std::abs(c1.min.y - c2.min.y) < 2.0f);
                });
            });
        }
        std::printf("layout ok\n");
    }
    std::printf("ALL CONTEXT/UI TESTS PASSED\n");
}

FLUIDO_TEST(context, upstream_context_and_ui_tests) {
    run_all_context_tests();
}
