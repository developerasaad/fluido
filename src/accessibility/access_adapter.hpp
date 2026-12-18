// The native accessibility adapters: the bridge between the Fluido
// accessibility tree (Context::access_update) and the platform screen
// readers (UIA on Windows, AT-SPI on Linux, NSAccessibility on macOS).
//
// All adapters run on the host thread. The host polls them in its event
// loop; platform messages are dispatched there, so the tree never needs
// locking.

#pragma once

#include <fluido/accessibility.hpp>
#include <fluido/input.hpp>

#include <memory>
#include <vector>

namespace fluido {

class AccessAdapter;

/// The platform adapters, defined in their own translation units.
std::unique_ptr<AccessAdapter> make_atspi_adapter();
std::unique_ptr<AccessAdapter> make_uia_adapter(void* native_window);
std::unique_ptr<AccessAdapter> make_nsaccessibility_adapter(void* native_window);

class AccessAdapter {
  public:
    virtual ~AccessAdapter() = default;

    /// Dispatches pending platform messages. Requests from the screen
    /// reader become `Event::Access` in `events`. Returns `true` while a
    /// screen reader is listening and the tree should be built; the host
    /// then turns collection on and repaints when that changes.
    virtual bool poll(std::vector<Event>& events) = 0;

    /// Sends `tree`, the result of `Context::access_update`. Only called
    /// while `poll` returned `true`.
    virtual void update(const AccessTree& tree) = 0;

    /// Creates the adapter of this platform for the window with the native
    /// handle returned by `NativeWindow::native_handle` (an `SDL_Window*`
    /// is passed for adapters that need the host library too). Returns
    /// null on platforms without an adapter.
    static std::unique_ptr<AccessAdapter> create(void* sdl_window, void* native_window) {
        (void)sdl_window;
        (void)native_window;
#if defined(__linux__)
        return make_atspi_adapter();
#elif defined(_WIN32)
        return make_uia_adapter(native_window);
#elif defined(__APPLE__)
        return make_nsaccessibility_adapter(native_window);
#else
        return nullptr;
#endif
    }
};

}  // namespace fluido
