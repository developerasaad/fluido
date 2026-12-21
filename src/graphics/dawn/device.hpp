// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#pragma once

// Private backend header: the device context of the one renderer. Owns the
// instance, the explicitly selected Vulkan adapter, the device and queue,
// the validation error-scope processing and the device generation. All
// waits use the TimedWaitAny instance feature exactly as the Phase 0
// dependency proof validated at this pin; normal renders never block on
// the GPU.

#include <cstdint>
#include <optional>
#include <string>

#include "handles.hpp"

namespace fluido::graphics::dawn_backend {

struct DeviceRequestOutcome {
    std::string adapter_description;
    std::string failure;
};

class DeviceContext {
public:
    DeviceContext() = default;
    DeviceContext(const DeviceContext&) = delete;
    DeviceContext& operator=(const DeviceContext&) = delete;

    // Creates the instance, requests a Vulkan adapter and a device, and
    // verifies the adapter reports the Vulkan backend. Returns the
    // descriptive adapter line on success; a failure message otherwise.
    [[nodiscard]] DeviceRequestOutcome request_device();

    // Adopts pinned Dawn references of an embedding host
    // (ARCHITECTURE.txt section 7.3): each handle gets its own retained
    // reference (the host keeps its originals), and the context releases
    // exactly those retained references on destruction. The adopted
    // device's loss handling stays the host's contract; the renderer
    // observes it through the generation.
    [[nodiscard]] DeviceRequestOutcome adopt(WGPUInstance instance,
                                            WGPUAdapter adapter,
                                            WGPUDevice device,
                                            WGPUQueue queue);

    ~DeviceContext() = default;

    WGPUInstance instance() const noexcept { return instance_.get(); }
    WGPUAdapter adapter() const noexcept { return adapter_.get(); }
    WGPUDevice device() const noexcept { return device_.get(); }
    WGPUQueue queue() const noexcept { return queue_.get(); }

    // Monotonic generation of this context; device loss detection raises
    // it. Anything holding older targets/images fails its checks.
    std::uint32_t generation() const noexcept { return generation_; }

    // Validation-error state of the last processed error scope.
    bool has_pending_validation_error() const noexcept {
        return validation_error_.has_value();
    }
    const std::string& validation_error() const noexcept {
        return validation_error_.has_value() ? *validation_error_ : empty_;
    }

    // Pumps the instance once without blocking so completed callbacks
    // (error scopes, maps) are delivered.
    void tick();

    // Blocks (bounded) until the future completes; used only by the
    // explicit readback path and device creation.
    void wait_future(WGPUFuture future);

    // Observes the processed outcome of an error scope callback.
    void record_validation(bool ok, const char* message);

private:
    InstanceHandle instance_;
    AdapterHandle adapter_;
    DeviceHandle device_;
    QueueHandle queue_;
    std::uint32_t generation_ = 1;
    std::optional<std::string> validation_error_;
    std::string empty_;
};

} // namespace fluido::graphics::dawn_backend
