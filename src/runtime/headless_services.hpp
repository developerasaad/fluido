// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#pragma once

// Private runtime domain header: the deterministic host services of the
// HeadlessHost (ARCHITECTURE.txt section 9.1 - "a headless host implements
// the required deterministic behavior or returns Unsupported for
// genuinely native operations"). The clipboard is a real in-memory
// clipboard service of the host process (not a claim of wl_data_device
// integration); a clipboard read completes asynchronously at the host's
// drain boundary with the session-epoch check; drag and drop is honestly
// Unsupported; IME updates are host-driven with the recorded state.

#include <cstdint>
#include <optional>
#include <string>
#include <unordered_map>

#include "host_services.hpp"

namespace fluido {

class HeadlessHostServices final : public HostServices {
public:
    HeadlessHostServices() = default;

    // The host boundary: delivers the pending clipboard completion to the
    // registered sink (the requesting session; its epoch check rejects
    // stale results).
    void drain();

    // --- Test/host driving ----------------------------------------------------
    void set_clipboard_text(std::string text);
    const std::string& clipboard_text() const noexcept { return clipboard_; }

    // Recorded publications, keyed by surface.
    const std::optional<ImeState>& ime_state(SurfaceId surface) const;
    std::uint32_t semantic_publications(SurfaceId surface) const;

    // Delivers one IME update to the registered sink when it is the
    // session of that surface.
    Result<void> deliver_ime_update(SurfaceId surface,
                                    const TextBuffer::ImeUpdate& update);

    // --- HostServices -----------------------------------------------------------
    Result<void> request_clipboard_write(
        const ClipboardWrite& write) override;
    Result<void> request_clipboard_read(
        const ClipboardRead& read) override;
    void cancel_pending() override;
    void set_sink(HostServiceSink* sink) override;
    Result<void> request_drag_start(const DragStart& start) override;
    void publish_ime_state(SurfaceId surface,
                            const ImeState& state) override;
    void publish_semantics(SurfaceId surface,
                           const SemanticSnapshot& snapshot,
                           const SemanticDelta& delta) override;
    bool has_ime() const noexcept override;
    bool has_clipboard() const noexcept override;

private:
    std::string clipboard_;
    HostServiceSink* sink_ = nullptr;
    // The outstanding read: the request epoch and whether content exists.
    std::uint64_t pending_read_epoch_ = 0;

    struct Records {
        std::optional<ImeState> last_ime;
        std::uint32_t semantics_publications = 0;
    };
    std::unordered_map<SurfaceId, Records> records_;
};

} // namespace fluido
