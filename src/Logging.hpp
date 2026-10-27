#pragma once

#include <filesystem>
#include <string>
#include <string_view>

namespace irst {

/// Normalizes control characters and translates line-breaking characters into
/// escaped literals.
[[nodiscard]] std::string sanitize_log_field(std::string_view input);

/// Configures process logging from environment variables.
void configure_logging_from_environment();

/// Returns the configured directory for trace-level IR frame dumps.
[[nodiscard]] std::filesystem::path debug_frame_directory();

/// Returns true when debug logging is enabled.
[[nodiscard]] bool debug_logging_enabled();

/// Returns true when trace logging is enabled.
[[nodiscard]] bool trace_logging_enabled();

} // namespace irst
