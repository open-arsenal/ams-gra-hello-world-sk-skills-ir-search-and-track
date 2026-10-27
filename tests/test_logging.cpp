#include "Logging.hpp"

#include <cstdlib>
#include <filesystem>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

#include <gtest/gtest.h>
#include <spdlog/spdlog.h>

namespace {

class ScopedEnv {
public:
  ScopedEnv(const char *name, const char *value) : name_(name) {
    if (const char *current = std::getenv(name); current != nullptr) {
      had_value_ = true;
      old_value_ = current;
    }
    if (value == nullptr) {
      ::unsetenv(name);
    } else {
      ::setenv(name, value, 1);
    }
  }

  ~ScopedEnv() {
    if (had_value_) {
      ::setenv(name_.c_str(), old_value_.c_str(), 1);
    } else {
      ::unsetenv(name_.c_str());
    }
  }

  ScopedEnv(const ScopedEnv &) = delete;
  ScopedEnv &operator=(const ScopedEnv &) = delete;

private:
  std::string name_;
  bool had_value_ = false;
  std::string old_value_;
};

class LoggingTest : public ::testing::Test {
protected:
  void SetUp() override {
    env_.push_back(
        std::make_unique<ScopedEnv>("IR_SEARCH_SKILL_LOG_LEVEL", nullptr));
    env_.push_back(std::make_unique<ScopedEnv>(
        "IR_SEARCH_SKILL_DEBUG_FRAME_DIR", nullptr));
    spdlog::set_level(spdlog::level::info);
  }

  void TearDown() override { spdlog::set_level(spdlog::level::info); }

private:
  std::vector<std::unique_ptr<ScopedEnv>> env_;
};

} // namespace

TEST_F(LoggingTest, DefaultsToInfoAndDefaultDebugFrameDirectory) {
  irst::configure_logging_from_environment();

  EXPECT_FALSE(irst::debug_logging_enabled());
  EXPECT_FALSE(irst::trace_logging_enabled());
  EXPECT_EQ(irst::debug_frame_directory(),
            std::filesystem::path("/home/app/debug-data"));
}

TEST_F(LoggingTest, AppliesDebugAndTraceLogLevels) {
  const ScopedEnv debug_level("IR_SEARCH_SKILL_LOG_LEVEL", "debug");
  irst::configure_logging_from_environment();
  EXPECT_TRUE(irst::debug_logging_enabled());
  EXPECT_FALSE(irst::trace_logging_enabled());

  const ScopedEnv trace_level("IR_SEARCH_SKILL_LOG_LEVEL", "trace");
  irst::configure_logging_from_environment();
  EXPECT_TRUE(irst::debug_logging_enabled());
  EXPECT_TRUE(irst::trace_logging_enabled());
}

TEST_F(LoggingTest, RejectsInvalidLogEnvironmentValues) {
  const ScopedEnv empty_level("IR_SEARCH_SKILL_LOG_LEVEL", "");
  EXPECT_THROW(irst::configure_logging_from_environment(),
               std::invalid_argument);

  const ScopedEnv bad_level("IR_SEARCH_SKILL_LOG_LEVEL", "verbose");
  EXPECT_THROW(irst::configure_logging_from_environment(),
               std::invalid_argument);

  const ScopedEnv valid_level("IR_SEARCH_SKILL_LOG_LEVEL", "info");
  const ScopedEnv empty_dir("IR_SEARCH_SKILL_DEBUG_FRAME_DIR", "");
  EXPECT_THROW(irst::configure_logging_from_environment(),
               std::invalid_argument);
}

TEST_F(LoggingTest, AppliesDebugFrameDirectoryOverride) {
  const ScopedEnv frame_dir("IR_SEARCH_SKILL_DEBUG_FRAME_DIR",
                            "/tmp/irst-debug-frames");

  irst::configure_logging_from_environment();

  EXPECT_EQ(irst::debug_frame_directory(),
            std::filesystem::path("/tmp/irst-debug-frames"));
}

TEST_F(LoggingTest, SanitizeLogFieldLeavesCleanStringUnchanged) {
  EXPECT_EQ(irst::sanitize_log_field(""), "");
  EXPECT_EQ(irst::sanitize_log_field("simple error message"),
            "simple error message");
  EXPECT_EQ(irst::sanitize_log_field("status=OPERATE 1234"),
            "status=OPERATE 1234");
}

TEST_F(LoggingTest, SanitizeLogFieldEscapesLineBreaksAndControlCharacters) {
  EXPECT_EQ(
      irst::sanitize_log_field("error: connection lost\r\nstate=DEGRADED\n"),
      "error: connection lost\\r\\nstate=DEGRADED\\n");
  EXPECT_EQ(irst::sanitize_log_field("line1\nline2"), "line1\\nline2");
  EXPECT_EQ(irst::sanitize_log_field("line1\rline2"), "line1\\rline2");
  EXPECT_EQ(irst::sanitize_log_field("col1\tcol2"), "col1\\tcol2");

  const std::string_view input_with_controls{"pre\x1b[31mcolor\0null\x7fpost",
                                             23};
  const std::string expected = "pre\\x1b[31mcolor\\x00null\\x7fpost";
  EXPECT_EQ(irst::sanitize_log_field(input_with_controls), expected);

  // UTF-8 multibyte characters should remain intact without line breaks
  EXPECT_EQ(irst::sanitize_log_field("sensor: café temp=25°C"),
            "sensor: café temp=25°C");
}
