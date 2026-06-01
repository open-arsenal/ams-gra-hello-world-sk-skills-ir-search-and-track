#include "Logging.hpp"

#include <cstdlib>
#include <stdexcept>
#include <string>
#include <string_view>

#include <spdlog/spdlog.h>

namespace irst {
namespace {

constexpr const char *kLogLevelEnv = "IR_SEARCH_SKILL_LOG_LEVEL";
constexpr const char *kDebugFrameDirEnv = "IR_SEARCH_SKILL_DEBUG_FRAME_DIR";
constexpr const char *kDefaultDebugFrameDir = "/home/app/debug-data";

[[nodiscard]] spdlog::level::level_enum
parse_log_level(std::string_view value) {
  if (value == "info") {
    return spdlog::level::info;
  }
  if (value == "debug") {
    return spdlog::level::debug;
  }
  if (value == "trace") {
    return spdlog::level::trace;
  }
  throw std::invalid_argument(
      "IR_SEARCH_SKILL_LOG_LEVEL must be one of: info, debug, trace");
}

} // namespace

void configure_logging_from_environment() {
  spdlog::level::level_enum level = spdlog::level::info;
  if (const char *value = std::getenv(kLogLevelEnv); value != nullptr) {
    if (std::string_view{value}.empty()) {
      throw std::invalid_argument(
          "IR_SEARCH_SKILL_LOG_LEVEL must not be empty");
    }
    level = parse_log_level(value);
  }

  if (const char *frame_dir = std::getenv(kDebugFrameDirEnv);
      frame_dir != nullptr && std::string_view{frame_dir}.empty()) {
    throw std::invalid_argument(
        "IR_SEARCH_SKILL_DEBUG_FRAME_DIR must not be empty");
  }

  spdlog::set_pattern("%Y-%m-%dT%H:%M:%S.%e [%^%l%$] %v");
  spdlog::set_level(level);
  spdlog::flush_on(spdlog::level::warn);
}

std::filesystem::path debug_frame_directory() {
  if (const char *value = std::getenv(kDebugFrameDirEnv); value != nullptr) {
    if (std::string_view{value}.empty()) {
      throw std::invalid_argument(
          "IR_SEARCH_SKILL_DEBUG_FRAME_DIR must not be empty");
    }
    return std::filesystem::path{value};
  }
  return std::filesystem::path{kDefaultDebugFrameDir};
}

bool debug_logging_enabled() {
  return spdlog::default_logger_raw()->should_log(spdlog::level::debug);
}

bool trace_logging_enabled() {
  return spdlog::default_logger_raw()->should_log(spdlog::level::trace);
}

} // namespace irst
