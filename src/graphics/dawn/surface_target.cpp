// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#include "surface_target.hpp"

#include "backend_seam.hpp"
#include "handles.hpp"

namespace fluido::graphics::dawn_backend {

struct WaylandTargetSession::Impl {
    Renderer* renderer = nullptr;
    SurfaceHandle surface;
    Alpha alpha = Alpha::Opaque;
    // The last configured extent; a nonempty value means the swapchain is
    // configured.
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    // The acquired texture of the current acquire/present pair; the
    // surface texture struct holds the texture plus its status.
    WGPUTexture acquired = nullptr;
    WGPUSurfaceTexture current{};
    WaylandTargetCapabilities caps{};
};

WaylandTargetSession::WaylandTargetSession() = default;

WaylandTargetSession::WaylandTargetSession(WaylandTargetSession&&) noexcept =
    default;
WaylandTargetSession&
WaylandTargetSession::operator=(WaylandTargetSession&&) noexcept = default;
WaylandTargetSession::~WaylandTargetSession() {
    if (impl_ != nullptr) {
        unconfigure();
    }
}

Result<WaylandTargetSession> WaylandTargetSession::create(
    Renderer& renderer, void* display, void* surface, Alpha alpha) {
    if (display == nullptr || surface == nullptr) {
        return std::unexpected(Error(
            ErrorCode::InvalidArgument,
            "WaylandTargetSession::create: the display and surface pointers "
            "must be nonnull"));
    }
    // Dawn's supported Wayland surface route (ARCHITECTURE.txt section
    // 9.1): the pinned C API takes the borrowed native objects as opaque
    // pointers through the chained source descriptor.
    WGPUSurfaceSourceWaylandSurface wayland{};
    wayland.chain.sType = WGPUSType_SurfaceSourceWaylandSurface;
    wayland.display = display;
    wayland.surface = surface;
    WGPUSurfaceDescriptor descriptor{};
    descriptor.label = sv("fluido-native-surface");
    descriptor.nextInChain = &wayland.chain;
    WGPUSurface created = wgpuInstanceCreateSurface(
        detail::RendererBackendSeam::instance_of(renderer), &descriptor);
    if (created == nullptr) {
        return std::unexpected(Error(
            ErrorCode::Unsupported,
            "WaylandTargetSession::create: the Vulkan adapter cannot "
            "present to this Wayland surface (no VK_KHR_wayland_surface "
            "or the windowing path is unavailable)"));
    }

    auto impl = std::make_unique<Impl>();
    impl->renderer = &renderer;
    impl->surface = SurfaceHandle(created);
    impl->alpha = alpha;

    // Validate the swapchain capabilities now: a later failure at the
    // first window frame is a worse contract than an explicit capability
    // error at session creation (ARCHITECTURE.txt section 5.3).
    WGPUSurfaceCapabilities capabilities{};
    const WGPUStatus status = wgpuSurfaceGetCapabilities(
        created, detail::RendererBackendSeam::adapter_of(renderer),
        &capabilities);
    if (status != WGPUStatus_Success) {
        return std::unexpected(Error(
            ErrorCode::Unsupported,
            "WaylandTargetSession::create: surface capability query "
            "failed (the adapter cannot present to this surface)"));
    }
    impl->caps.opaque_supported = false;
    impl->caps.premultiplied_supported = false;
    for (std::size_t i = 0; i < capabilities.alphaModeCount; ++i) {
        if (capabilities.alphaModes[i] == WGPUCompositeAlphaMode_Opaque) {
            impl->caps.opaque_supported = true;
        }
        if (capabilities.alphaModes[i] ==
            WGPUCompositeAlphaMode_Premultiplied) {
            impl->caps.premultiplied_supported = true;
        }
    }
    // The wl ARGB8888 swapchain format of this WSI; pick the exact
    // BGRA8Unorm when advertised (the single output conversion writes the
    // encoded bytes verbatim, never the sRGB attachment variant).
    bool format_found = false;
    for (std::size_t i = 0; i < capabilities.formatCount; ++i) {
        if (capabilities.formats[i] == WGPUTextureFormat_BGRA8Unorm) {
            format_found = true;
            break;
        }
    }
    wgpuSurfaceCapabilitiesFreeMembers(capabilities);
    if (!format_found) {
        return std::unexpected(Error(
            ErrorCode::Unsupported,
            "WaylandTargetSession::create: the compositor swapchain does "
            "not expose the BGRA8 (wl ARGB8888) buffer format"));
    }
    if (alpha == Alpha::Premultiplied && !impl->caps.premultiplied_supported) {
        return std::unexpected(Error(
            ErrorCode::Unsupported,
            "WaylandTargetSession::create: the compositor does not accept "
            "premultiplied-alpha buffers on this surface"));
    }
    if (alpha == Alpha::Opaque && !impl->caps.opaque_supported) {
        return std::unexpected(Error(
            ErrorCode::Unsupported,
            "WaylandTargetSession::create: the compositor does not accept "
            "opaque buffers on this surface"));
    }

    WaylandTargetSession session;
    session.impl_ = std::move(impl);
    return session;
}

Result<WaylandTargetCapabilities> WaylandTargetSession::configure(
    std::uint32_t width, std::uint32_t height) {
    if (impl_ == nullptr || !impl_->surface) {
        return std::unexpected(Error(
            ErrorCode::InvalidState,
            "WaylandTargetSession::configure: no session"));
    }
    if (width == 0 || height == 0) {
        return std::unexpected(Error(
            ErrorCode::InvalidArgument,
            "WaylandTargetSession::configure: extent must be nonempty"));
    }
    if (impl_->acquired != nullptr) {
        return std::unexpected(Error(
            ErrorCode::InvalidState,
            "WaylandTargetSession::configure: a texture is still "
            "acquired"));
    }
    WGPUSurfaceConfiguration configuration{};
    configuration.device = detail::RendererBackendSeam::device_of(
        *impl_->renderer);
    configuration.format = WGPUTextureFormat_BGRA8Unorm;
    configuration.usage = WGPUTextureUsage_RenderAttachment;
    configuration.width = width;
    configuration.height = height;
    configuration.viewFormatCount = 0;
    configuration.viewFormats = nullptr;
    configuration.alphaMode = impl_->alpha == Alpha::Opaque
                                  ? WGPUCompositeAlphaMode_Opaque
                                  : WGPUCompositeAlphaMode_Premultiplied;
    configuration.presentMode = WGPUPresentMode_Fifo;
    wgpuSurfaceConfigure(impl_->surface.get(), &configuration);
    impl_->width = width;
    impl_->height = height;
    return impl_->caps;
}

Result<RenderTarget> WaylandTargetSession::acquire() {
    if (impl_ == nullptr || !impl_->surface) {
        return std::unexpected(Error(
            ErrorCode::InvalidState,
            "WaylandTargetSession::acquire: no session"));
    }
    if (impl_->acquired != nullptr) {
        return std::unexpected(Error(
            ErrorCode::InvalidState,
            "WaylandTargetSession::acquire: a texture is already "
            "acquired"));
    }
    if (impl_->width == 0 || impl_->height == 0) {
        return std::unexpected(Error(
            ErrorCode::InvalidState,
            "WaylandTargetSession::acquire: the session is not "
            "configured"));
    }
    WGPUSurfaceTexture texture{};
    wgpuSurfaceGetCurrentTexture(impl_->surface.get(), &texture);
    if (texture.texture == nullptr) {
        wgpuTextureRelease(texture.texture); // null-safe no-op contract
        const WGPUSurfaceGetCurrentTextureStatus status = texture.status;
        if (status == WGPUSurfaceGetCurrentTextureStatus_Outdated ||
            status == WGPUSurfaceGetCurrentTextureStatus_Lost) {
            return std::unexpected(Error(
                ErrorCode::InvalidState,
                "WaylandTargetSession::acquire: the surface is outdated; "
                "reconfigure with the current extents"));
        }
        return std::unexpected(Error(
            ErrorCode::GpuFailure,
            "WaylandTargetSession::acquire: no swapchain texture (status "
                + std::to_string(static_cast<int>(texture.status)) + ")"));
    }
    impl_->acquired = texture.texture;
    impl_->current = texture;

    TargetDescriptor descriptor;
    descriptor.extent = PixelSize{impl_->width, impl_->height};
    descriptor.format = TargetFormat::Bgra8SrgbEncoded;
    descriptor.alpha = impl_->alpha == Alpha::Opaque
                           ? TargetAlpha::Opaque
                           : TargetAlpha::Premultiplied;
    Result<RenderTarget> wrapped =
        detail::RendererBackendSeam::wrap_native_target(
            *impl_->renderer, texture.texture, descriptor);
    if (!wrapped.has_value()) {
        wgpuTextureRelease(impl_->acquired);
        impl_->acquired = nullptr;
        impl_->current = WGPUSurfaceTexture{};
        return std::unexpected(wrapped.error());
    }
    return wrapped;
}

Result<WaylandTargetSession::PresentOutcome>
WaylandTargetSession::present() {
    if (impl_ == nullptr || !impl_->surface) {
        return std::unexpected(Error(
            ErrorCode::InvalidState,
            "WaylandTargetSession::present: no session"));
    }
    if (impl_->acquired == nullptr) {
        return std::unexpected(Error(
            ErrorCode::InvalidState,
            "WaylandTargetSession::present: no texture is acquired"));
    }
    const WGPUStatus status = wgpuSurfacePresent(impl_->surface.get());
    // The acquired texture's lifetime ends with the present; the swapchain
    // owns it from here.
    wgpuTextureRelease(impl_->acquired);
    impl_->acquired = nullptr;
    impl_->current = WGPUSurfaceTexture{};

    PresentOutcome outcome;
    if (status != WGPUStatus_Success) {
        outcome.outdated = true; // reconfigured surface or lost swapchain
    } else {
        outcome.presented = true;
    }
    return outcome;
}

void WaylandTargetSession::unconfigure() {
    if (impl_ == nullptr) {
        return;
    }
    if (impl_->acquired != nullptr) {
        wgpuTextureRelease(impl_->acquired);
        impl_->acquired = nullptr;
        impl_->current = WGPUSurfaceTexture{};
    }
    if (impl_->surface) {
        wgpuSurfaceUnconfigure(impl_->surface.get());
        impl_->width = 0;
        impl_->height = 0;
    }
}

} // namespace fluido::graphics::dawn_backend
