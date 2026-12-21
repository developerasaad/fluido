// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

// Phase 6 AT-SPI provider fixture (IMPLEMENTATION.txt section 12.3): a
// real native Application serving the committed semantics of one window
// through the platform's GDBus provider (the same public composition any
// Fluido app runs - no private adapter reach, no in-process-only tree).
// An independent python client (a separate process) enumerates the served
// tree through the real registry socket, verifies the protocol
// signatures, invokes the item's action and focus request and observes
// the live ChildrenChanged event of the action's tree mutation. The
// provider quits when the client signals completion (its done file) or
// the bounded deadline passes.

#include "test_harness.hpp"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <memory>
#include <string>

#include <fluido/accessibility/semantics.hpp>
#include <fluido/application/application.hpp>
#include <fluido/application/window.hpp>
#include <fluido/foundation/geometry.hpp>
#include <fluido/runtime/runtime.hpp>
#include <fluido/runtime/surface.hpp>
#include <fluido/ui/label.hpp>
#include <fluido/ui/panel.hpp>
#include <fluido/ui/stack.hpp>
#include <fluido/ui/view.hpp>

// The designated private test seam of this tree (the semantic draft
// builder the describe_accessibility hook consumes; the same seam
// tests/runtime holds).
#include "../../src/ui/semantics_builder.hpp" 

using namespace fluido;

namespace {

// The activated item of the fixture tree: a plain view serving the
// Activate and Focus actions through the public semantic contract; the
// recorded dispatches prove the bus round trips, and the activate
// handler grows the tree so the adapter emits a live ChildrenChanged
// event the subscribed client observes.
class ActionItem final : public View {
public:
    ActionItem(std::string name, std::string description,
               std::function<void()> on_activate)
        : name_(std::move(name)),
          description_(std::move(description)),
          on_activate_(std::move(on_activate)) {
        AccessibilityProperties properties;
        properties.name = name_;
        properties.description = description_;
        set_accessibility(properties);
    }

    int activations() const noexcept { return activations_; }
    int focus_requests() const noexcept { return focus_requests_; }

protected:
    Size measure(const Constraints& constraints,
                 const LayoutContext&) override {
        return Size{constraints.minimum.width, 24.0F};
    }
    void paint(Painter&, const PaintContext&) const override {}

    void describe_accessibility(AccessibilityBuilder& builder) const
        override {
        SemanticDraft draft;
        draft.role = SemanticRole::Text;
        draft.name = name_;
        draft.description = description_;
        draft.states.set(SemanticState::Enabled);
        draft.actions.push_back(SemanticActionId::Activate);
        draft.actions.push_back(SemanticActionId::Focus);
        builder.add_node(std::move(draft));
    }

    bool on_accessibility_action(const AccessibilityAction& action)
        override {
        switch (action.action) {
        case SemanticActionId::Activate:
            ++activations_;
            if (on_activate_) {
                on_activate_();
            }
            invalidate_accessibility();
            return true;
        case SemanticActionId::Focus:
            ++focus_requests_;
            return true;
        default:
            return false;
        }
    }

private:
    std::string name_;
    std::string description_;
    std::function<void()> on_activate_;
    int activations_ = 0;
    int focus_requests_ = 0;
};

} // namespace

int main() {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    const char* socket = std::getenv("WAYLAND_DISPLAY");
    if (socket == nullptr || *socket == '\0') {
        std::printf("atspi_provider: no WAYLAND_DISPLAY (start the "
                    "compositor harness)\n");
        return 1;
    }

    // The native application host: the real display connection, runtime
    // and GDBus provider of the platform domain.
    ApplicationOptions options;
    options.quit_on_last_window_close = false; // the fixture quits itself
    auto application_result = Application::create(options);
    if (!application_result.has_value()) {
        std::printf("atspi_provider: application creation failed: %s\n",
                    application_result.error().message().c_str());
        return 1;
    }
    std::unique_ptr<Application> app = std::move(application_result.value());
    Runtime& runtime = app->runtime();

    WindowOptions window_options;
    window_options.title = "atspi-fixture";
    window_options.size = Size{320.0F, 200.0F};
    auto window_id = app->create_window(window_options);
    if (!window_id.has_value()) {
        std::printf("atspi_provider: window creation failed: %s\n",
                    window_id.error().message().c_str());
        return 1;
    }
    Window* window = app->find_window(*window_id);
    if (window == nullptr || window->surface() == nullptr) {
        std::printf("atspi_provider: the window or its surface is "
                    "missing\n");
        return 1;
    }

    // The fixed served tree: the panel with a heading and the item the
    // client verifies. The activate handler adds one more label so the
    // publication emits a live ChildrenChanged event.
    auto panel = std::make_unique<Panel>();
    auto* panel_ptr = panel.get();
    (void)panel->add(std::make_unique<Label>("Fluido heading"));
    auto item = std::make_unique<ActionItem>(
        "Fluido item", "The accessible item under test",
        [panel_ptr]() {
            (void)panel_ptr->add(
                std::make_unique<Label>("activated item"));
        });
    ActionItem* item_ptr = item.get();
    (void)panel->add(std::move(item));
    (void)window->surface()->set_root(std::move(panel));

    const std::string done_path = "/tmp/fluido-atspi-client-done";
    (void)std::remove(done_path.c_str());

    // The completion watcher: a posted tick polls the client's done
    // file and quits the loop (the harness runs the python client as a
    // separate process beside this one).
    std::function<void(Runtime&)> watcher;
    const auto started = std::chrono::steady_clock::now();
    watcher = [&runtime, &app, &watcher, started](Runtime&) {
        if (std::FILE* done = std::fopen("/tmp/fluido-atspi-client-done",
                                         "r")) {
            std::fclose(done);
            // One extra round for the final action dispatches.
            app->quit(0);
            return;
        }
        if (std::chrono::steady_clock::now() - started >
            std::chrono::seconds(120)) {
            std::printf("atspi_provider: the bounded deadline passed "
                        "without the client's done signal\n");
            app->quit(1);
            return;
        }
        (void)runtime.post(watcher);
    };
    (void)runtime.post(watcher);

    // The honest label: the application host started; the platform's
    // accessibility provider is up only insofar as the independent
    // client's enumeration below verifies the served tree over the
    // actual bus (an absent bus or registry is a reported state, not a
    // claim of this fixture).
    std::printf("atspi_provider: application started\n");
    const auto outcome = app->run();

    std::printf("atspi_provider: activated=%d focused=%d\n",
                item_ptr->activations(), item_ptr->focus_requests());
    if (!outcome.has_value()) {
        std::printf("atspi_provider: run failed: %s\n",
                    outcome.error().message().c_str());
        return 1;
    }
    (void)std::remove(done_path.c_str());
    if (item_ptr->activations() == 0 || item_ptr->focus_requests() == 0) {
        std::printf("atspi_provider: the client's actions never "
                    "arrived\n");
        return 1;
    }
    if (outcome.has_value() && outcome.value() != 0) {
        return outcome.value();
    }
    return fluido::test::summary("atspi_provider");
}
