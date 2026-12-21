// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#include "glib_dispatch.hpp"

#include <atomic>
#include <condition_variable>
#include <mutex>
#include <set>
#include <thread>

#include <glib.h>

namespace fluido::linux_host {

namespace {

// One pending run_sync call. Shared between the caller (waiting on the
// condition) and the worker's idle source (running the function); the
// stop path completes it without running, and the ran flag keeps that
// outcome honest for the caller.
struct Pending {
    std::function<void()> fn;
    std::mutex mutex;
    std::condition_variable done;
    bool completed = false;
    bool ran = false;
};

gboolean run_pending(gpointer data) {
    auto* pending = static_cast<std::shared_ptr<Pending>*>(data);
    (*pending)->fn();
    {
        std::lock_guard<std::mutex> guard((*pending)->mutex);
        (*pending)->completed = true;
        (*pending)->ran = true;
    }
    (*pending)->done.notify_all();
    return G_SOURCE_REMOVE;
}

void drop_pending(gpointer data) {
    delete static_cast<std::shared_ptr<Pending>*>(data);
}

} // namespace

struct GlibDispatch::Impl {
    GMainContext* context = nullptr;
    GMainLoop* loop = nullptr;
    std::thread worker;
    std::atomic<bool> running{false};
    std::atomic<bool> ready{false};

    // The pending-call bookkeeping (the stop path completes them).
    std::mutex calls_mutex;
    std::set<std::shared_ptr<Pending>> calls;
};

GlibDispatch::GlibDispatch() = default;

GlibDispatch::~GlibDispatch() {
    stop();
}

Result<void> GlibDispatch::start() {
    if (impl_ != nullptr && impl_->running.load()) {
        return {};
    }
    impl_ = std::make_unique<Impl>();
    impl_->context = g_main_context_new();
    if (impl_->context == nullptr) {
        impl_.reset();
        return std::unexpected(Error(
            ErrorCode::OutOfMemory,
            "GlibDispatch::start: the main context allocation failed"));
    }
    impl_->loop = g_main_loop_new(impl_->context, FALSE);
    impl_->running.store(true);
    impl_->ready.store(false);
    impl_->worker = std::thread([this] {
        // The worker's context becomes this thread's default: the
        // run_sync closures below create their GDBus connections here,
        // binding their dispatch to this loop.
        g_main_context_push_thread_default(impl_->context);
        impl_->ready.store(true);
        g_main_loop_run(impl_->loop);
        g_main_context_pop_thread_default(impl_->context);
    });
    // Wait for the context to be the worker's thread default before any
    // caller can post work onto it.
    while (!impl_->ready.load()) {
        std::this_thread::yield();
    }
    return {};
}

void GlibDispatch::stop() {
    if (impl_ == nullptr) {
        return;
    }
    // Exactly one caller owns the teardown.
    if (!impl_->running.exchange(false)) {
        return;
    }
    {
        std::lock_guard<std::mutex> guard(impl_->calls_mutex);
        // Complete the waiting callers without running their work; the
        // loop below never dispatches their sources again.
        for (const std::shared_ptr<Pending>& pending : impl_->calls) {
            {
                std::lock_guard<std::mutex> call_guard(pending->mutex);
                pending->completed = true;
            }
            pending->done.notify_all();
        }
        impl_->calls.clear();
    }
    g_main_loop_quit(impl_->loop);
    g_main_context_wakeup(impl_->context);
    if (impl_->worker.joinable()) {
        impl_->worker.join();
    }
    if (impl_->loop != nullptr) {
        g_main_loop_unref(impl_->loop);
        impl_->loop = nullptr;
    }
    if (impl_->context != nullptr) {
        g_main_context_unref(impl_->context);
        impl_->context = nullptr;
    }
}

bool GlibDispatch::running() const noexcept {
    return impl_ != nullptr && impl_->running.load();
}

bool GlibDispatch::run_sync(const std::function<void()>& fn) {
    if (impl_ == nullptr || !impl_->running.load() || fn == nullptr) {
        return false;
    }
    auto pending = std::make_shared<Pending>();
    pending->fn = fn;
    {
        std::lock_guard<std::mutex> guard(impl_->calls_mutex);
        if (!impl_->running.load()) {
            return false;
        }
        impl_->calls.insert(pending);
    }
    g_main_context_invoke_full(
        impl_->context, G_PRIORITY_DEFAULT, &run_pending,
        new std::shared_ptr<Pending>(pending), &drop_pending);
    {
        std::unique_lock<std::mutex> guard(pending->mutex);
        pending->done.wait(guard,
                           [&pending] { return pending->completed; });
    }
    const bool ran = pending->ran;
    {
        std::lock_guard<std::mutex> calls_guard(impl_->calls_mutex);
        impl_->calls.erase(pending);
    }
    return ran;
}

} // namespace fluido::linux_host
