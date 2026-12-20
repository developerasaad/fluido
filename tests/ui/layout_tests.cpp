// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

// Phase 4 layout tests (IMPLEMENTATION.txt 10.4): initial constrained
// measurement, flex shrink/grow, nested Stack/Overlay, baseline
// alignment, RTL leading/trailing, width-dependent wrapping, appearance
// text scale and the exact arranged bounds of the core views. Asserts
// actual bounds against the layout contracts, never previous-frame
// shapes.

#include "test_harness.hpp"

#include <memory>

#include "tree.hpp"
#include "fontconfig_source.hpp"

#include <fluido/appearance/appearance.hpp>
#include <fluido/text/text_system.hpp>
#include <fluido/ui/divider.hpp>
#include <fluido/ui/label.hpp>
#include <fluido/ui/overlay.hpp>
#include <fluido/ui/panel.hpp>
#include <fluido/ui/stack.hpp>

using namespace fluido;

namespace {

const AppearanceSnapshot kSnapshot =
    AppearanceSnapshot::resolve(AppearancePreferences{}, 1);

// Runs one root layout at a bounded size and asserts on the laid-out
// tree inside `body` (the tree owns the views; the callback scope is the
// assertion window).
template <class Body>
void with_layout(std::unique_ptr<View> root, const Size& size,
                 const AppearanceSnapshot& snapshot, TextSystem& text,
                 LayoutDirection direction, Body&& body) {
    ViewTree tree;
    tree.set_root(std::move(root));
    tree.run_layout(Constraints::unbounded().narrowed(size), direction,
                    1.0F, &text, &snapshot);
    tree.settle_layout();
    body(tree);
}

}  // namespace

int main() {
    std::setvbuf(stdout, nullptr, _IONBF, 0);

    auto text_created = TextSystem::create();
    if (!text_created.has_value()) {
        std::printf("layout_tests: TextSystem creation failed: %s\n",
                    text_created.error().message().c_str());
        return 1;
    }
    std::unique_ptr<TextSystem> text = std::move(text_created.value());

    // --- Vertical Stack: spacing and padding ------------------------------------
    {
        auto stack = std::make_unique<Stack>(Axis::Vertical);
        stack->set_spacing(4.0F);
        stack->set_padding(Insets{10.0F, 8.0F, 10.0F, 8.0F});
        auto first = std::make_unique<Label>("one");
        auto second = std::make_unique<Label>("two");
        Label* first_label = first.get();
        Label* second_label = second.get();
        stack->add(std::move(first));
        stack->add(std::move(second));
        with_layout(std::move(stack), Size{100.0F, 200.0F}, kSnapshot,
                    *text, LayoutDirection::Ltr, [&](ViewTree&) {
            // Stacked vertically in order: padding around, spacing
            // between; identical text heights.
            CHECK_NEAR(first_label->bounds().origin.y, 8.0F, 0.5F);
            CHECK_NEAR(first_label->bounds().origin.x, 10.0F, 0.5F);
            const float first_height = first_label->bounds().size.height;
            CHECK(first_height > 0.0F);
            CHECK_NEAR(second_label->bounds().origin.y,
                       8.0F + first_height + 4.0F, 1.0F);
            CHECK_NEAR(second_label->bounds().size.height, first_height,
                       0.5F);
        });
    }

    // --- Horizontal Stack with cross alignment ------------------------------------
    {
        auto stack = std::make_unique<Stack>(Axis::Horizontal);
        auto left = std::make_unique<Label>("L");
        LayoutProperties tall;
        tall.preferred_width = 20.0F;
        tall.preferred_height = 50.0F;
        left->set_layout(tall);
        auto right = std::make_unique<Label>("r");
        LayoutProperties centered;
        centered.cross_alignment = CrossAxisAlignment::Center;
        right->set_layout(centered);
        Label* left_ptr = left.get();
        Label* right_ptr = right.get();
        stack->add(std::move(left));
        stack->add(std::move(right));
        with_layout(std::move(stack), Size{100.0F, 50.0F}, kSnapshot, *text,
                    LayoutDirection::Ltr, [&](ViewTree&) {
            // Stretch: the first child fills the 50-height stack; the
            // second centers its own content height.
            CHECK_NEAR(left_ptr->bounds().size.height, 50.0F, 1.0F);
            CHECK(right_ptr->bounds().size.height < 50.0F);
        });
    }

    // --- Flex grow distributes the remaining space -----------------------------------
    {
        auto stack = std::make_unique<Stack>(Axis::Horizontal);
        Label* labels[2] = {nullptr, nullptr};
        for (int i = 0; i < 2; ++i) {
            auto child = std::make_unique<Label>(i == 0 ? "a" : "b");
            LayoutProperties flex;
            flex.flex_grow = 1.0F;
            flex.preferred_width = 10.0F; // base size
            flex.cross_alignment = CrossAxisAlignment::Stretch;
            child->set_layout(flex);
            labels[i] = child.get();
            stack->add(std::move(child));
        }
        with_layout(std::move(stack), Size{100.0F, 30.0F}, kSnapshot, *text,
                    LayoutDirection::Ltr, [&](ViewTree&) {
            // 100 units minus 20 base = 80 extra split equally: 50 wide
            // each, the second at x=50.
            CHECK_NEAR(labels[0]->bounds().size.width, 50.0F, 1.5F);
            CHECK_NEAR(labels[1]->bounds().size.width, 50.0F, 1.5F);
            CHECK_NEAR(labels[1]->bounds().origin.x, 50.0F, 1.5F);
        });
    }

    // --- Flex shrink when the space is insufficient ---------------------------------
    {
        auto stack = std::make_unique<Stack>(Axis::Horizontal);
        Label* labels[2] = {nullptr, nullptr};
        for (int i = 0; i < 2; ++i) {
            auto child = std::make_unique<Label>(i == 0 ? "a" : "b");
            LayoutProperties flex;
            flex.flex_shrink = 1.0F;
            flex.preferred_width = 60.0F; // 120 total in 100 available
            flex.cross_alignment = CrossAxisAlignment::Stretch;
            child->set_layout(flex);
            labels[i] = child.get();
            stack->add(std::move(child));
        }
        with_layout(std::move(stack), Size{100.0F, 30.0F}, kSnapshot, *text,
                    LayoutDirection::Ltr, [&](ViewTree&) {
            // The owed 20 units split equally: each child 50 wide.
            CHECK_NEAR(labels[0]->bounds().size.width, 50.0F, 1.5F);
            CHECK_NEAR(labels[1]->bounds().size.width, 50.0F, 1.5F);
        });
    }

    // --- RTL: the semantic start is the trailing edge ----------------------------------
    {
        auto stack = std::make_unique<Stack>(Axis::Horizontal);
        auto first = std::make_unique<Label>("1");
        auto second = std::make_unique<Label>("2");
        Label* labels[2] = {first.get(), second.get()};
        stack->add(std::move(first));
        stack->add(std::move(second));
        with_layout(std::move(stack), Size{100.0F, 30.0F}, kSnapshot, *text,
                    LayoutDirection::Rtl, [&](ViewTree&) {
            // In RTL the first child sits at the right edge; the second
            // to its left.
            CHECK(labels[0]->bounds().right() > labels[1]->bounds().right());
            CHECK_NEAR(labels[0]->bounds().right(), 100.0F, 2.0F);
        });
    }

    // --- Baseline alignment of labels in a horizontal stack -------------------------
    {
        auto stack = std::make_unique<Stack>(Axis::Horizontal);
        auto small = std::make_unique<Label>("ie");
        LayoutProperties baseline_small;
        baseline_small.align_baseline = true;
        small->set_layout(baseline_small);
        auto large = std::make_unique<Label>("Mg");
        LayoutProperties big;
        big.preferred_width = 80.0F;
        big.preferred_height = 60.0F;
        big.align_baseline = true;
        large->set_layout(big);
        Label* small_ptr = small.get();
        Label* large_ptr = large.get();
        stack->add(std::move(small));
        stack->add(std::move(large));
        with_layout(std::move(stack), Size{200.0F, 60.0F}, kSnapshot,
                    *text, LayoutDirection::Ltr, [&](ViewTree&) {
            // Baselines align across the row.
            CHECK_NEAR(small_ptr->content_baseline() +
                           small_ptr->bounds().origin.y,
                       large_ptr->content_baseline() +
                           large_ptr->bounds().origin.y,
                       1.5F);
        });
    }

    // --- Width-dependent text height -------------------------------------------------
    {
        const TextStyle body = kSnapshot.text_style(TextRole::Body);
        const std::string words =
            "The retained tree wraps this line of text into several lines";
        const Result<TextLayout> wide =
            text->layout(words, body, TextConstraints{400.0F, 0});
        const Result<TextLayout> narrow =
            text->layout(words, body, TextConstraints{80.0F, 0});
        CHECK(wide.has_value());
        CHECK(narrow.has_value());
        CHECK(narrow->metrics().height > wide->metrics().height);

        auto label = std::make_unique<Label>(words);
        Label* label_view = label.get();
        with_layout(std::move(label), Size{80.0F, 200.0F}, kSnapshot, *text,
                    LayoutDirection::Ltr, [&](ViewTree&) {
            // The arranged height reflects the wrapped height, not a
            // previous-frame guess.
            CHECK(label_view->bounds().size.height >=
                  narrow->metrics().height - 1.0F);
            CHECK(label_view->bounds().size.width <= 82.0F);
        });
    }

    // --- Appearance text scale grows the measured label ----------------------------------
    {
        float plain_height = 0.0F;
        {
            auto label = std::make_unique<Label>("Fluido scale");
            Label* view = label.get();
            with_layout(std::move(label), Size{400.0F, 100.0F}, kSnapshot,
                        *text, LayoutDirection::Ltr, [&](ViewTree&) {
                            plain_height = view->bounds().size.height;
                        });
        }
        CHECK(plain_height > 0.0F);
        AppearancePreferences scaled_preferences;
        scaled_preferences.text_scale = 2.0F;
        const AppearanceSnapshot scaled_snapshot =
            AppearanceSnapshot::resolve(scaled_preferences, 2);
        auto label = std::make_unique<Label>("Fluido scale");
        Label* view = label.get();
        with_layout(std::move(label), Size{400.0F, 200.0F}, scaled_snapshot,
                    *text, LayoutDirection::Ltr, [&](ViewTree&) {
                        CHECK(view->bounds().size.height > plain_height);
                    });
    }

    // --- Overlay alignment -----------------------------------------------------------------
    {
        auto overlay = std::make_unique<Overlay>();
        auto centered = std::make_unique<Label>("c");
        LayoutProperties center;
        center.cross_alignment = CrossAxisAlignment::Center;
        center.main_alignment = MainAxisAlignment::Center;
        centered->set_layout(center);
        Label* child = centered.get();
        overlay->add(std::move(centered));
        with_layout(std::move(overlay), Size{100.0F, 100.0F}, kSnapshot,
                    *text, LayoutDirection::Ltr, [&](ViewTree&) {
            // Centered: positive origin with space on every side.
            CHECK(child->bounds().origin.x > 0.0F);
            CHECK(child->bounds().origin.y > 0.0F);
            CHECK(child->bounds().right() < 100.0F);
            CHECK(child->bounds().bottom() < 100.0F);
        });
    }

    // --- Panel insets the content -----------------------------------------------------------------
    {
        const float inset = kSnapshot.density().panel_content_inset;
        auto panel = std::make_unique<Panel>();
        auto content = std::make_unique<Label>("content");
        Label* content_label = content.get();
        panel->add(std::move(content));
        with_layout(std::move(panel), Size{100.0F, 100.0F}, kSnapshot,
                    *text, LayoutDirection::Ltr, [&](ViewTree&) {
            CHECK_NEAR(content_label->bounds().origin.x, inset, 0.5F);
            CHECK_NEAR(content_label->bounds().origin.y, inset, 0.5F);
            CHECK_NEAR(content_label->bounds().right(), 100.0F - inset,
                       1.0F);
        });
    }

    // --- Divider thickness ------------------------------------------------------------------
    {
        auto stack = std::make_unique<Stack>(Axis::Vertical);
        auto divider = std::make_unique<Divider>(Axis::Horizontal);
        Divider* divider_view = divider.get();
        stack->add(std::move(divider));
        with_layout(std::move(stack), Size{100.0F, 100.0F}, kSnapshot,
                    *text, LayoutDirection::Ltr, [&](ViewTree&) {
            // The divider occupies a one-unit slot across the stack.
            CHECK_NEAR(divider_view->bounds().size.height, 1.0F, 0.01F);
            CHECK_NEAR(divider_view->bounds().size.width, 100.0F, 0.5F);
        });
    }

    // --- Nested stack inside a panel ---------------------------------------------------------
    {
        auto panel = std::make_unique<Panel>();
        auto stack = std::make_unique<Stack>(Axis::Vertical);
        stack->set_spacing(6.0F);
        auto title = std::make_unique<Label>("Nested");
        auto divider = std::make_unique<Divider>(Axis::Horizontal);
        Label* title_label = title.get();
        Divider* divider_view = divider.get();
        stack->add(std::move(title));
        stack->add(std::move(divider));
        panel->add(std::move(stack));
        const float inset = kSnapshot.density().panel_content_inset;
        with_layout(std::move(panel), Size{120.0F, 120.0F}, kSnapshot,
                    *text, LayoutDirection::Ltr, [&](ViewTree&) {
            CHECK_NEAR(title_label->bounds().origin.x, inset, 0.5F);
            CHECK_NEAR(title_label->bounds().origin.y, inset, 0.5F);
            // The divider follows the title plus spacing.
            CHECK_NEAR(divider_view->bounds().origin.y,
                       title_label->bounds().bottom() + 6.0F, 2.0F);
        });
    }

    // The embedding process finalizes the shared font state after the last
    // text system is gone (Fontconfig's global state is process-owned).
    text::finalize_process_fonts();
    return ::fluido::test::summary("layout_tests");
}
