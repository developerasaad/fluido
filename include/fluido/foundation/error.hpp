// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

#pragma once

#include <expected>
#include <string>
#include <string_view>
#include <utility>

namespace fluido {

// Machine-readable classification of a failed operation. The code drives
// control flow; the diagnostic message on Error explains the failure.
enum class ErrorCode {
    InvalidArgument,
    InvalidState,
    InvalidHandle,
    Unsupported,
    NativeFailure,
    GpuFailure,
    DeviceLost,
    OutOfMemory,
    IoFailure,
    Cancelled,
};

// Short stable label of an error code, for diagnostics and tests.
constexpr std::string_view to_string(ErrorCode code) noexcept {
    switch (code) {
    case ErrorCode::InvalidArgument: return "InvalidArgument";
    case ErrorCode::InvalidState: return "InvalidState";
    case ErrorCode::InvalidHandle: return "InvalidHandle";
    case ErrorCode::Unsupported: return "Unsupported";
    case ErrorCode::NativeFailure: return "NativeFailure";
    case ErrorCode::GpuFailure: return "GpuFailure";
    case ErrorCode::DeviceLost: return "DeviceLost";
    case ErrorCode::OutOfMemory: return "OutOfMemory";
    case ErrorCode::IoFailure: return "IoFailure";
    case ErrorCode::Cancelled: return "Cancelled";
    }
    return "Unknown";
}

// A failed operation's classification plus an actionable diagnostic message
// naming the operation and the concrete reason.
class Error {
public:
    Error() = default;

    Error(ErrorCode code, std::string message)
        : code_(code), message_(std::move(message)) {}

    ErrorCode code() const noexcept { return code_; }
    const std::string& message() const noexcept { return message_; }

private:
    ErrorCode code_ = ErrorCode::InvalidState;
    std::string message_;
};

// Result of a fallible operation: the value, or an Error carrying the reason.
template <class T>
using Result = std::expected<T, Error>;

} // namespace fluido
