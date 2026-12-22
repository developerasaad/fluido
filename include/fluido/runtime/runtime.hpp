// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#pragma once

#include <cstdint>
#include <functional>
#include <memory>

#include <fluido/appearance/appearance.hpp>
#include <fluido/foundation/error.hpp>
#include <fluido/foundation/identity.hpp>
#include <fluido/foundation/time.hpp>
#include <fluido/text/text_system.hpp>

// Export control for libfluido (see foundation/geometry.hpp).
#ifndef FLUIDO_API
#define FLUIDO_API
#endif

namespace fluido {

namespace detail {

class HostServiceLink; // private runtime seam (src/runtime/host_services.hpp)

} // namespace detail

class Renderer;
class Surface;

// Creation options of one Runtime.
struct RuntimeOptions {
    // Default appearance preferences of every surface without an
    // override.
    AppearancePreferences appearance{};
    // Called by post() from any thread to wake the host loop (the owner
    // thread drains the queue at its boundary). Headless hosts may leave
    // it unset; the Wayland host installs its event-loop wake.
    std::function<void()> on_post_wake;
};

// The owner of the shared services and the surface registry
// (ARCHITECTURE.txt section 3): one TextSystem, one Renderer and one
// posted-work queue for every surface. Public mutation, input dispatch
// and frame preparation run on the owner thread; post() is the only
// thread-safe entry.
class Runtime {
public:
    FLUIDO_API static Result<std::unique_ptr<Runtime>> create(
        RuntimeOptions options = {});

    Runtime(const Runtime&) = delete;
    Runtime& operator=(const Runtime&) = delete;
    FLUIDO_API ~Runtime();

private:
    Runtime();

public:
    // Surface registry: generation-scoped identities; destroyed slots
    // never reissue an identity.
    FLUIDO_API Result<SurfaceId> create_surface();
    FLUIDO_API Surface* find_surface(SurfaceId id) noexcept;
    FLUIDO_API Result<void> destroy_surface(SurfaceId id);

    // Shared services.
    FLUIDO_API TextSystem& text_system() noexcept;
    FLUIDO_API Renderer& renderer() noexcept;

    // --- Posted work --------------------------------------------------------
    // Thread-safe, bounded queue of owner-thread work. The wake callback
    // of the options fires on each successful post; closing rejects and
    // cancels later posts.
    FLUIDO_API Result<void> post(std::function<void(Runtime&)> task);
    // Runs the batch queued at this dispatch boundary on the owner
    // thread; work posted by that batch defers to a subsequent call (no
    // self-reposting task starves the host loop between dispatches).
    FLUIDO_API void run_posts();
    // Rejects and cancels all later posts; the queue itself drains first
    // when requested (the drain is exhaustive even under re-posting).
    FLUIDO_API void close(bool drain);

    // The options this runtime was created with (default appearance and
    // the wake callback the host installed).
    FLUIDO_API const RuntimeOptions& options() const noexcept;

    FLUIDO_API std::size_t surface_count() const noexcept;
    FLUIDO_API std::size_t pending_posts() const noexcept;

private:
    friend class detail::HostServiceLink;
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace fluido
