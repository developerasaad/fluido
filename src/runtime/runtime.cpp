// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#include <fluido/runtime/runtime.hpp>

#include <deque>
#include <functional>
#include <mutex>
#include <utility>

#include "host_services.hpp"

#include "../ui/tree.hpp"

#include <fluido/graphics/renderer.hpp>
#include <fluido/text/text_system.hpp>

#include <fluido/runtime/surface.hpp>

namespace fluido {

namespace {

constexpr std::size_t kMaxPostedTasks = 1024;

} // namespace

struct Runtime::Impl {
    explicit Impl(RuntimeOptions initial_options)
        : options(std::move(initial_options)) {}

    RuntimeOptions options;

    Result<std::unique_ptr<TextSystem>> text =
        TextSystem::create(FontPreferences{});
    Result<std::unique_ptr<Renderer>> renderer = Renderer::create();

    // Surface registry: slots with generations, never reissued.
    struct SurfaceSlot {
        std::unique_ptr<Surface> surface;
        std::uint32_t generation = 1;
        bool used = false;
    };
    std::vector<SurfaceSlot> surface_slots;
    std::vector<std::uint32_t> free_surface_slots;

    // Posted work: bounded, thread-safe, closed on shutdown.
    std::mutex posts_mutex;
    std::deque<std::function<void(Runtime&)>> posts;
    bool closed = false;

    // The host's services (installed by the owning host before surfaces
    // are created; null when no host installed any).
    HostServices* host_services = nullptr;

    // Text and renderer creation failures are deferred to create().
    bool services_valid() const noexcept {
        return text.has_value() && renderer.has_value();
    }
};

Runtime::Runtime() = default;

Runtime::~Runtime() = default;

Result<std::unique_ptr<Runtime>> Runtime::create(RuntimeOptions options) {
    auto result = std::unique_ptr<Runtime>(new Runtime());
    result->impl_ = std::make_unique<Impl>(std::move(options));
    if (!result->impl_->services_valid()) {
        const Error& error = !result->impl_->text.has_value()
                                 ? result->impl_->text.error()
                                 : result->impl_->renderer.error();
        return std::unexpected(Error(
            error.code(),
            "Runtime::create: the " +
                std::string(!result->impl_->text.has_value()
                                ? "text system"
                                : "renderer") +
                " failed: " + error.message()));
    }
    return result;
}

Result<SurfaceId> Runtime::create_surface() {
    std::uint32_t slot = 0;
    if (impl_->free_surface_slots.empty()) {
        slot = static_cast<std::uint32_t>(impl_->surface_slots.size()) + 1;
        impl_->surface_slots.push_back(Impl::SurfaceSlot{});
    } else {
        slot = impl_->free_surface_slots.back();
        impl_->free_surface_slots.pop_back();
    }
    Impl::SurfaceSlot& entry = impl_->surface_slots[slot - 1];
    entry.surface = std::unique_ptr<Surface>(new Surface());
    entry.used = true;
    entry.surface->attach(*this, SurfaceId{slot, entry.generation});
    return SurfaceId{slot, entry.generation};
}

Surface* Runtime::find_surface(SurfaceId id) noexcept {
    if (id.slot() == 0 || id.slot() > impl_->surface_slots.size()) {
        return nullptr;
    }
    Impl::SurfaceSlot& entry = impl_->surface_slots[id.slot() - 1];
    if (!entry.used || entry.generation != id.generation()) {
        return nullptr;
    }
    return entry.surface.get();
}

Result<void> Runtime::destroy_surface(SurfaceId id) {
    Surface* surface = find_surface(id);
    if (surface == nullptr) {
        return std::unexpected(Error(
            ErrorCode::InvalidHandle,
            "Runtime::destroy_surface: the surface identity is stale"));
    }
    Impl::SurfaceSlot& entry = impl_->surface_slots[id.slot() - 1];
    entry.surface.reset();
    entry.used = false;
    entry.generation += 1; // future identities of this slot differ
    impl_->free_surface_slots.push_back(id.slot());
    return {};
}

TextSystem& Runtime::text_system() noexcept {
    return *impl_->text.value();
}

Renderer& Runtime::renderer() noexcept {
    return *impl_->renderer.value();
}

Result<void> Runtime::post(std::function<void(Runtime&)> task) {
    if (!task) {
        return std::unexpected(Error(
            ErrorCode::InvalidArgument,
            "Runtime::post: the task must not be empty"));
    }
    std::lock_guard<std::mutex> guard(impl_->posts_mutex);
    if (impl_->closed) {
        return std::unexpected(Error(
            ErrorCode::InvalidState,
            "Runtime::post: the runtime is closed; posts are rejected"));
    }
    if (impl_->posts.size() >= kMaxPostedTasks) {
        return std::unexpected(Error(
            ErrorCode::OutOfMemory,
            "Runtime::post: the bounded posted-work queue is full"));
    }
    impl_->posts.push_back(std::move(task));
    if (impl_->options.on_post_wake) {
        impl_->options.on_post_wake(); // wakes the host from any thread
    }
    return {};
}

void Runtime::run_posts() {
    // One dispatch turn takes the batch queued at its boundary only; the
    // work this batch posts itself runs in a subsequent turn (the host
    // loop returns to its dispatch, the surface pumps and the compositor
    // between the two). An unbounded self-draining loop here would starve
    // the host for as long as one self-reposting task keeps feeding the
    // queue (the demo-watcher starvation of the interrupted session).
    std::size_t budget = impl_->posts.size();
    while (budget > 0) {
        std::function<void(Runtime&)> task;
        {
            std::lock_guard<std::mutex> guard(impl_->posts_mutex);
            if (impl_->posts.empty()) {
                return;
            }
            task = std::move(impl_->posts.front());
            impl_->posts.pop_front();
        }
        --budget;
        task(*this);
    }
}

void Runtime::close(bool drain) {
    if (drain) {
        // The shutdown drain is exhaustive by contract: it keeps taking
        // batches until the queue is empty (close() runs once from the
        // owner thread; the posted work cannot starve anything after it).
        while (!impl_->posts.empty()) {
            run_posts();
        }
    }
    std::lock_guard<std::mutex> guard(impl_->posts_mutex);
    impl_->closed = true;
    impl_->posts.clear(); // queued closures cancel, never execute
}

const RuntimeOptions& Runtime::options() const noexcept {
    return impl_->options;
}

std::size_t Runtime::surface_count() const noexcept {
    std::size_t count = 0;
    for (const Impl::SurfaceSlot& slot : impl_->surface_slots) {
        if (slot.used) {
            ++count;
        }
    }
    return count;
}

std::size_t Runtime::pending_posts() const noexcept {
    std::lock_guard<std::mutex> guard(impl_->posts_mutex);
    return impl_->posts.size();
}

void detail::HostServiceLink::install(Runtime& runtime,
                                       HostServices* services) {
    runtime.impl_->host_services = services;
}

HostServices* detail::HostServiceLink::services_of(Runtime& runtime) {
    return runtime.impl_->host_services;
}

} // namespace fluido
