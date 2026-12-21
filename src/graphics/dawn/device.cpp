// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#include "device.hpp"

#include <cstdio>
#include <cstring>

namespace fluido::graphics::dawn_backend {

namespace {

struct AdapterRequest {
    WGPURequestAdapterStatus status = WGPURequestAdapterStatus_Error;
    WGPUAdapter adapter = nullptr;
};

void on_adapter(WGPURequestAdapterStatus status, WGPUAdapter adapter,
                WGPUStringView, void* userdata1, void*) {
    auto* out = static_cast<AdapterRequest*>(userdata1);
    out->status = status;
    out->adapter = adapter;
}

struct DeviceRequest {
    WGPURequestDeviceStatus status = WGPURequestDeviceStatus_Error;
    WGPUDevice device = nullptr;
    char message[512]{};
};

void on_device(WGPURequestDeviceStatus status, WGPUDevice device,
               WGPUStringView message, void* userdata1, void*) {
    auto* out = static_cast<DeviceRequest*>(userdata1);
    out->status = status;
    out->device = device;
    if (status != WGPURequestDeviceStatus_Success && message.data != nullptr) {
        std::snprintf(out->message, sizeof(out->message), "%.*s",
                      static_cast<int>(message.length), message.data);
    }
}

} // namespace

DeviceRequestOutcome DeviceContext::request_device() {
    DeviceRequestOutcome outcome;

    // Instance with the TimedWaitAny feature every bounded wait uses.
    {
        const WGPUInstanceFeatureName timed = WGPUInstanceFeatureName_TimedWaitAny;
        WGPUInstanceDescriptor desc{};
        desc.requiredFeatureCount = 1;
        desc.requiredFeatures = &timed;
        instance_ = InstanceHandle(wgpuCreateInstance(&desc));
        if (!instance_) {
            outcome.failure = "wgpuCreateInstance failed";
            return outcome;
        }
    }

    // Adapter with the Vulkan backend forced: no silent fallback.
    {
        WGPURequestAdapterOptions options{};
        options.backendType = WGPUBackendType_Vulkan;
        options.powerPreference = WGPUPowerPreference_HighPerformance;
        AdapterRequest request;
        WGPURequestAdapterCallbackInfo info{};
        info.mode = WGPUCallbackMode_WaitAnyOnly;
        info.callback = &on_adapter;
        info.userdata1 = &request;
        const WGPUFuture future =
            wgpuInstanceRequestAdapter(instance_.get(), &options, info);
        wait_future(future);
        if (request.status != WGPURequestAdapterStatus_Success ||
            request.adapter == nullptr) {
            outcome.failure = "no Vulkan adapter";
            return outcome;
        }
        adapter_ = AdapterHandle(request.adapter);
    }

    {
        WGPUAdapterInfo info{};
        if (wgpuAdapterGetInfo(adapter_.get(), &info) == WGPUStatus_Success) {
            char line[512]{};
            std::snprintf(line, sizeof(line), "%.*s %.*s (backend %d)",
                          static_cast<int>(info.vendor.length),
                          info.vendor.data ? info.vendor.data : "",
                          static_cast<int>(info.architecture.length),
                          info.architecture.data ? info.architecture.data : "",
                          static_cast<int>(info.backendType));
            outcome.adapter_description = line;
            if (info.backendType != WGPUBackendType_Vulkan) {
                outcome.failure =
                    "adapter does not report the Vulkan backend";
                return outcome;
            }
            wgpuAdapterInfoFreeMembers(info);
        } else {
            outcome.failure = "wgpuAdapterGetInfo failed";
            return outcome;
        }
    }

    {
        WGPUDeviceDescriptor desc{};
        desc.label = sv("fluido-renderer");
        DeviceRequest request;
        WGPURequestDeviceCallbackInfo info{};
        info.mode = WGPUCallbackMode_WaitAnyOnly;
        info.callback = &on_device;
        info.userdata1 = &request;
        const WGPUFuture future =
            wgpuAdapterRequestDevice(adapter_.get(), &desc, info);
        wait_future(future);
        if (request.status != WGPURequestDeviceStatus_Success ||
            request.device == nullptr) {
            outcome.failure = "device request failed";
            if (request.message[0] != '\0') {
                outcome.failure += std::string(": ") + request.message;
            }
            return outcome;
        }
        device_ = DeviceHandle(request.device);
        queue_ = QueueHandle(wgpuDeviceGetQueue(device_.get()));
        if (!queue_) {
            outcome.failure = "wgpuDeviceGetQueue returned null";
            device_.reset();
            adapter_.reset();
            return outcome;
        }
    }
    return outcome;
}

DeviceRequestOutcome DeviceContext::adopt(WGPUInstance instance,
                                          WGPUAdapter adapter,
                                          WGPUDevice device,
                                          WGPUQueue queue) {
    DeviceRequestOutcome outcome;
    if (instance == nullptr || adapter == nullptr || device == nullptr ||
        queue == nullptr) {
        outcome.failure = "adopt: every reference must be nonnull";
        return outcome;
    }
    // Retained references of the borrowed handles: the host keeps its
    // originals, the context owns and releases exactly these.
    wgpuInstanceAddRef(instance);
    wgpuAdapterAddRef(adapter);
    wgpuDeviceAddRef(device);
    wgpuQueueAddRef(queue);
    instance_ = InstanceHandle(instance);
    adapter_ = AdapterHandle(adapter);
    device_ = DeviceHandle(device);
    queue_ = QueueHandle(queue);

    {
        WGPUAdapterInfo info{};
        if (wgpuAdapterGetInfo(adapter, &info) == WGPUStatus_Success) {
            char line[512]{};
            std::snprintf(line, sizeof(line), "%.*s %.*s (backend %d, adopted)",
                          static_cast<int>(info.vendor.length),
                          info.vendor.data ? info.vendor.data : "",
                          static_cast<int>(info.architecture.length),
                          info.architecture.data ? info.architecture.data : "",
                          static_cast<int>(info.backendType));
            outcome.adapter_description = line;
            if (info.backendType != WGPUBackendType_Vulkan) {
                outcome.failure =
                    "adopted adapter does not report the Vulkan backend";
                return outcome;
            }
            wgpuAdapterInfoFreeMembers(info);
        } else {
            outcome.failure = "adopt: wgpuAdapterGetInfo failed";
            return outcome;
        }
    }
    return outcome;
}

void DeviceContext::tick() {
    if (instance_) {
        wgpuInstanceWaitAny(instance_.get(), 0, nullptr, 0);
    }
}

void DeviceContext::wait_future(WGPUFuture future) {
    if (!instance_) {
        return;
    }
    WGPUFutureWaitInfo info{};
    info.future = future;
    for (;;) {
        const WGPUWaitStatus status =
            wgpuInstanceWaitAny(instance_.get(), 1, &info, 1000'000'000ull);
        if (status == WGPUWaitStatus_TimedOut) {
            continue;
        }
        break;
    }
}

void DeviceContext::record_validation(bool ok, const char* message) {
    if (!ok) {
        if (message != nullptr && message[0] != '\0') {
            validation_error_ = message;
        } else {
            validation_error_ = "validation error without a message";
        }
        // A validation failure of a submission is fatal to the device
        // state of this phase; the generation invalidates every lease.
        ++generation_;
    }
}

} // namespace fluido::graphics::dawn_backend
