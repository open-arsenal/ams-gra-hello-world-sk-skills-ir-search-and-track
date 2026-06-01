#include "IrMelLoader.hpp"

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <stdexcept>
#include <string>
#include <vector>

#include <gtest/gtest.h>
#include <irmel/library/irmel-types/ChannelType.h>
#include <irmel/library/irmel-types/Config.h>
#include <nlohmann/json.hpp>

namespace {

std::filesystem::path write_registry_file(const std::string &name,
                                          const nlohmann::json &contents) {
  const std::filesystem::path path =
      std::filesystem::temp_directory_path() / name;
  std::ofstream output(path);
  if (!output) {
    throw std::runtime_error("failed to write test registry: " + path.string());
  }
  output << contents.dump();
  return path;
}

ams::iface::irmel::Config c2_channel_config() {
  ams::iface::irmel::Config config;
  config.setChannelType(ams::iface::irmel::ChannelType::CommandAndControl);
  return config;
}

ams::iface::irmel::Config image_channel_config() {
  ams::iface::irmel::Config config;
  config.setChannelType(ams::iface::irmel::ChannelType::IRSTImage);
  return config;
}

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

void expect_runtime_error_contains(const std::function<void()> &action,
                                   const std::string &expected_text) {
  try {
    action();
    FAIL() << "expected std::runtime_error containing: " << expected_text;
  } catch (const std::runtime_error &error) {
    EXPECT_NE(std::string(error.what()).find(expected_text), std::string::npos)
        << error.what();
  }
}

void expect_fatal_startup_error_contains(const std::function<void()> &action,
                                         const std::string &expected_text) {
  try {
    action();
    FAIL() << "expected IrMelFatalStartupError containing: " << expected_text;
  } catch (const irst::IrMelFatalStartupError &error) {
    EXPECT_NE(std::string(error.what()).find(expected_text), std::string::npos)
        << error.what();
  }
}

} // namespace

TEST(IrMelLoaderTest, StartedIrMelDestroysChannelsBeforeRegisteredBuffers) {
  std::vector<std::string> releases;

  {
    auto channel_owner =
        std::shared_ptr<void>(new int{1}, [&releases](void *value) {
          delete static_cast<int *>(value);
          releases.push_back("channels");
        });
    auto c2_channel = std::shared_ptr<ams::iface::irmel::C2Channel>(
        channel_owner, static_cast<ams::iface::irmel::C2Channel *>(nullptr));
    auto image_channel = std::shared_ptr<ams::iface::irmel::ImageChannel>(
        channel_owner, static_cast<ams::iface::irmel::ImageChannel *>(nullptr));
    channel_owner.reset();

    auto buffer_owner =
        std::shared_ptr<void>(new int{2}, [&releases](void *value) {
          delete static_cast<int *>(value);
          releases.push_back("buffer");
        });
    auto buffer = std::shared_ptr<ams::iface::irmel::Buffer>(
        buffer_owner, static_cast<ams::iface::irmel::Buffer *>(nullptr));
    buffer_owner.reset();

    irst::StartedIrMel resources{.buffers = {std::move(buffer)},
                                 .c2_channel = std::move(c2_channel),
                                 .image_channel = std::move(image_channel),
                                 .control = nullptr};
    static_cast<void>(resources);
  }

  EXPECT_EQ(releases, std::vector<std::string>({"channels", "buffer"}));
}

TEST(IrMelLoaderTest, StartedIrMelKeepsBuffersAliveAfterStartupFailure) {
  std::vector<std::string> releases;

  try {
    auto channel_owner =
        std::shared_ptr<void>(new int{1}, [&releases](void *value) {
          delete static_cast<int *>(value);
          releases.push_back("channels");
        });
    auto c2_channel = std::shared_ptr<ams::iface::irmel::C2Channel>(
        channel_owner, static_cast<ams::iface::irmel::C2Channel *>(nullptr));
    auto image_channel = std::shared_ptr<ams::iface::irmel::ImageChannel>(
        channel_owner, static_cast<ams::iface::irmel::ImageChannel *>(nullptr));
    channel_owner.reset();

    auto buffer_owner =
        std::shared_ptr<void>(new int{2}, [&releases](void *value) {
          delete static_cast<int *>(value);
          releases.push_back("buffer");
        });
    auto buffer = std::shared_ptr<ams::iface::irmel::Buffer>(
        buffer_owner, static_cast<ams::iface::irmel::Buffer *>(nullptr));
    buffer_owner.reset();

    irst::StartedIrMel resources{.buffers = {std::move(buffer)},
                                 .c2_channel = std::move(c2_channel),
                                 .image_channel = std::move(image_channel),
                                 .control = nullptr};
    throw irst::IrMelCommandRejected("operate rejected");
  } catch (const irst::IrMelCommandRejected &) {
  }

  EXPECT_EQ(releases, std::vector<std::string>({"channels", "buffer"}));
}

TEST(IrMelLoaderTest,
     StartedIrMelReleaseResetsChannelsBeforeRegisteredBuffers) {
  std::vector<std::string> releases;

  auto channel_owner =
      std::shared_ptr<void>(new int{1}, [&releases](void *value) {
        delete static_cast<int *>(value);
        releases.push_back("channels");
      });
  auto c2_channel = std::shared_ptr<ams::iface::irmel::C2Channel>(
      channel_owner, static_cast<ams::iface::irmel::C2Channel *>(nullptr));
  auto image_channel = std::shared_ptr<ams::iface::irmel::ImageChannel>(
      channel_owner, static_cast<ams::iface::irmel::ImageChannel *>(nullptr));
  channel_owner.reset();

  auto buffer_owner =
      std::shared_ptr<void>(new int{2}, [&releases](void *value) {
        delete static_cast<int *>(value);
        releases.push_back("buffer");
      });
  auto buffer = std::shared_ptr<ams::iface::irmel::Buffer>(
      buffer_owner, static_cast<ams::iface::irmel::Buffer *>(nullptr));
  buffer_owner.reset();

  irst::StartedIrMel resources{.buffers = {std::move(buffer)},
                               .c2_channel = std::move(c2_channel),
                               .image_channel = std::move(image_channel),
                               .control = nullptr};

  irst::release_started_ir_mel(resources);

  EXPECT_EQ(releases, std::vector<std::string>({"channels", "buffer"}));
  EXPECT_TRUE(resources.buffers.empty());
  EXPECT_EQ(resources.c2_channel, nullptr);
  EXPECT_EQ(resources.image_channel, nullptr);
}

TEST(IrMelLoaderTest, RejectsMissingRegistryFile) {
  const std::filesystem::path registry =
      std::filesystem::temp_directory_path() /
      "irst_ir_mel_registry_missing.json";
  std::filesystem::remove(registry);
  ams::iface::irmel::Config c2_config = c2_channel_config();
  ams::iface::irmel::Config image_config = image_channel_config();

  expect_runtime_error_contains(
      [&] {
        static_cast<void>(
            irst::load_ir_mel_channels(registry, 1, c2_config, image_config));
      },
      "failed to open IR MEL registry file");
}

TEST(IrMelLoaderTest, RejectsMalformedRegistryJson) {
  const std::filesystem::path registry =
      std::filesystem::temp_directory_path() /
      "irst_ir_mel_registry_malformed.json";
  std::ofstream output(registry);
  output << R"json({"1": )json";
  output.close();
  ams::iface::irmel::Config c2_config = c2_channel_config();
  ams::iface::irmel::Config image_config = image_channel_config();

  expect_runtime_error_contains(
      [&] {
        static_cast<void>(
            irst::load_ir_mel_channels(registry, 1, c2_config, image_config));
      },
      "failed to parse IR MEL registry");

  std::filesystem::remove(registry);
}

TEST(IrMelLoaderTest, RejectsMissingRegistryEntry) {
  const std::filesystem::path registry = write_registry_file(
      "irst_ir_mel_registry_missing_entry.json",
      nlohmann::json{{"2", TEST_IR_MEL_MISSING_SYMBOL_LIBRARY}});
  ams::iface::irmel::Config c2_config = c2_channel_config();
  ams::iface::irmel::Config image_config = image_channel_config();

  expect_runtime_error_contains(
      [&] {
        static_cast<void>(
            irst::load_ir_mel_channels(registry, 1, c2_config, image_config));
      },
      "IR MEL registry does not contain entry for ID 1");

  std::filesystem::remove(registry);
}

TEST(IrMelLoaderTest, RejectsNonStringRegistryEntry) {
  const std::filesystem::path registry = write_registry_file(
      "irst_ir_mel_registry_non_string.json", nlohmann::json{{"1", 42}});
  ams::iface::irmel::Config c2_config = c2_channel_config();
  ams::iface::irmel::Config image_config = image_channel_config();

  expect_runtime_error_contains(
      [&] {
        static_cast<void>(
            irst::load_ir_mel_channels(registry, 1, c2_config, image_config));
      },
      "IR MEL registry entry for ID 1 is not an object");

  std::filesystem::remove(registry);
}

TEST(IrMelLoaderTest, RejectsEmptyLibraryPath) {
  const std::filesystem::path registry = write_registry_file(
      "irst_ir_mel_registry_empty_path.json",
      nlohmann::json{{"1", {{"library", ""}, {"config", "/dummy.json"}}}});
  ams::iface::irmel::Config c2_config = c2_channel_config();
  ams::iface::irmel::Config image_config = image_channel_config();

  expect_runtime_error_contains(
      [&] {
        static_cast<void>(
            irst::load_ir_mel_channels(registry, 1, c2_config, image_config));
      },
      "IR MEL registry entry for ID 1 is an empty library path");

  std::filesystem::remove(registry);
}

TEST(IrMelLoaderTest, RejectsMissingLibrary) {
  const std::filesystem::path registry = write_registry_file(
      "irst_ir_mel_registry_missing_library.json",
      nlohmann::json{{"1",
                      {{"library", "/tmp/does-not-exist-ir-mel-provider.so"},
                       {"config", "/dummy.json"}}}});
  ams::iface::irmel::Config c2_config = c2_channel_config();
  ams::iface::irmel::Config image_config = image_channel_config();

  expect_runtime_error_contains(
      [&] {
        static_cast<void>(
            irst::load_ir_mel_channels(registry, 1, c2_config, image_config));
      },
      "dlopen failed for IR MEL library");

  std::filesystem::remove(registry);
}

TEST(IrMelLoaderTest, RejectsMissingFactorySymbol) {
  const std::filesystem::path registry = write_registry_file(
      "irst_ir_mel_registry_missing_symbol.json",
      nlohmann::json{{"1",
                      {{"library", TEST_IR_MEL_MISSING_SYMBOL_LIBRARY},
                       {"config", "/dummy.json"}}}});
  ams::iface::irmel::Config c2_config = c2_channel_config();
  ams::iface::irmel::Config image_config = image_channel_config();

  expect_runtime_error_contains(
      [&] {
        static_cast<void>(
            irst::load_ir_mel_channels(registry, 1, c2_config, image_config));
      },
      "dlsym failed to find getControl");

  std::filesystem::remove(registry);
}

TEST(IrMelLoaderTest, LoadsImageChannelFromFactorySymbol) {
  const std::filesystem::path registry = write_registry_file(
      "irst_ir_mel_registry_success.json",
      nlohmann::json{{"1",
                      {{"library", TEST_IR_MEL_SUCCESS_LIBRARY},
                       {"config", "/dummy.json"}}}});
  ams::iface::irmel::Config c2_config = c2_channel_config();
  ams::iface::irmel::Config image_config = image_channel_config();

  auto channels =
      irst::load_ir_mel_channels(registry, 1, c2_config, image_config);
  std::shared_ptr<ams::iface::irmel::ImageChannel> channel =
      channels.image_channel;

  ASSERT_NE(channel, nullptr);
  EXPECT_EQ(channel->enable(), ams::iface::irmel::Return::Success);

  std::filesystem::remove(registry);
}

TEST(IrMelLoaderTest, RejectsMissingC2FactorySymbolForChannelBundle) {
  const std::filesystem::path registry = write_registry_file(
      "irst_ir_mel_registry_missing_c2_symbol.json",
      nlohmann::json{{"1",
                      {{"library", TEST_IR_MEL_MISSING_SYMBOL_LIBRARY},
                       {"config", "/dummy.json"}}}});
  ams::iface::irmel::Config c2_config = c2_channel_config();
  ams::iface::irmel::Config image_config = image_channel_config();

  expect_fatal_startup_error_contains(
      [&] {
        static_cast<void>(
            irst::load_ir_mel_channels(registry, 1, c2_config, image_config));
      },
      "dlsym failed to find getControl");

  std::filesystem::remove(registry);
}

TEST(IrMelLoaderTest, RejectsNullC2FactoryResultForChannelBundle) {
  const std::filesystem::path registry = write_registry_file(
      "irst_ir_mel_registry_null_c2_factory.json",
      nlohmann::json{{"1",
                      {{"library", TEST_IR_MEL_NULL_C2_LIBRARY},
                       {"config", "/dummy.json"}}}});
  ams::iface::irmel::Config c2_config = c2_channel_config();
  ams::iface::irmel::Config image_config = image_channel_config();

  expect_runtime_error_contains(
      [&] {
        static_cast<void>(
            irst::load_ir_mel_channels(registry, 1, c2_config, image_config));
      },
      "attachChannel returned null for C2 config");

  std::filesystem::remove(registry);
}

TEST(IrMelLoaderTest, LoadsChannelsAndCommandsOperateState) {
  const std::filesystem::path registry = write_registry_file(
      "irst_ir_mel_registry_channels_success.json",
      nlohmann::json{{"1",
                      {{"library", TEST_IR_MEL_SUCCESS_LIBRARY},
                       {"config", "/dummy.json"}}}});
  ams::iface::irmel::Config c2_config = c2_channel_config();
  ams::iface::irmel::Config image_config = image_channel_config();

  irst::IrMelChannels channels =
      irst::load_ir_mel_channels(registry, 1, c2_config, image_config);

  ASSERT_NE(channels.c2_channel, nullptr);
  ASSERT_NE(channels.image_channel, nullptr);
  EXPECT_EQ(channels.image_channel->enable(),
            ams::iface::irmel::Return::Success);
  EXPECT_NO_THROW(irst::command_ir_mel_operate(channels.c2_channel));

  std::filesystem::remove(registry);
}

TEST(IrMelLoaderTest, DistinguishesProviderCommandRejection) {
  const std::filesystem::path registry = write_registry_file(
      "irst_ir_mel_registry_operate_reject.json",
      nlohmann::json{{"1",
                      {{"library", TEST_IR_MEL_OPERATE_REJECT_LIBRARY},
                       {"config", "/dummy.json"}}}});
  ams::iface::irmel::Config c2_config = c2_channel_config();
  ams::iface::irmel::Config image_config = image_channel_config();

  irst::IrMelChannels channels =
      irst::load_ir_mel_channels(registry, 1, c2_config, image_config);

  EXPECT_THROW(irst::command_ir_mel_operate(channels.c2_channel),
               irst::IrMelCommandRejected);

  std::filesystem::remove(registry);
}

TEST(IrMelLoaderTest, DistinguishesNullOperateModeResultAsControlPathError) {
  const std::filesystem::path registry = write_registry_file(
      "irst_ir_mel_registry_operate_null.json",
      nlohmann::json{{"1",
                      {{"library", TEST_IR_MEL_OPERATE_NULL_LIBRARY},
                       {"config", "/dummy.json"}}}});
  ams::iface::irmel::Config c2_config = c2_channel_config();
  ams::iface::irmel::Config image_config = image_channel_config();

  irst::IrMelChannels channels =
      irst::load_ir_mel_channels(registry, 1, c2_config, image_config);

  EXPECT_THROW(irst::command_ir_mel_operate(channels.c2_channel),
               irst::IrMelControlPathError);

  std::filesystem::remove(registry);
}

TEST(IrMelLoaderTest, DistinguishesOperateTimeoutAsControlPathError) {
  const std::filesystem::path registry = write_registry_file(
      "irst_ir_mel_registry_operate_timeout.json",
      nlohmann::json{{"1",
                      {{"library", TEST_IR_MEL_OPERATE_TIMEOUT_LIBRARY},
                       {"config", "/dummy.json"}}}});
  ams::iface::irmel::Config c2_config = c2_channel_config();
  ams::iface::irmel::Config image_config = image_channel_config();

  irst::IrMelChannels channels =
      irst::load_ir_mel_channels(registry, 1, c2_config, image_config);

  EXPECT_THROW(irst::command_ir_mel_operate(channels.c2_channel,
                                            std::chrono::milliseconds{1}),
               irst::IrMelControlPathError);

  std::filesystem::remove(registry);
}

TEST(IrMelLoaderTest, RejectsMissingC2ChannelWhenCommandingOperateState) {
  EXPECT_THROW(irst::command_ir_mel_operate(nullptr),
               irst::IrMelControlPathError);
}

TEST(IrMelLoaderTest, RejectsNullFactoryResult) {
  const std::filesystem::path registry = write_registry_file(
      "irst_ir_mel_registry_null_factory.json",
      nlohmann::json{{"1",
                      {{"library", TEST_IR_MEL_NULL_LIBRARY},
                       {"config", "/dummy.json"}}}});
  ams::iface::irmel::Config c2_config = c2_channel_config();
  ams::iface::irmel::Config image_config = image_channel_config();

  expect_runtime_error_contains(
      [&] {
        static_cast<void>(
            irst::load_ir_mel_channels(registry, 1, c2_config, image_config));
      },
      "getControl returned null");

  std::filesystem::remove(registry);
}

TEST(IrMelLoaderTest, RejectsInitFailure) {
  const std::filesystem::path registry = write_registry_file(
      "irst_ir_mel_registry_init_fail.json",
      nlohmann::json{{"1",
                      {{"library", TEST_IR_MEL_INIT_FAIL_LIBRARY},
                       {"config", "/dummy.json"}}}});
  ams::iface::irmel::Config c2_config = c2_channel_config();
  ams::iface::irmel::Config image_config = image_channel_config();

  expect_runtime_error_contains(
      [&] {
        static_cast<void>(
            irst::load_ir_mel_channels(registry, 1, c2_config, image_config));
      },
      "Control::init failed");

  std::filesystem::remove(registry);
}

TEST(IrMelLoaderTest, RejectsMissingCapabilities) {
  const std::filesystem::path registry = write_registry_file(
      "irst_ir_mel_registry_missing_caps.json",
      nlohmann::json{{"1",
                      {{"library", TEST_IR_MEL_MISSING_CAPS_LIBRARY},
                       {"config", "/dummy.json"}}}});
  ams::iface::irmel::Config c2_config = c2_channel_config();
  ams::iface::irmel::Config image_config = image_channel_config();

  expect_fatal_startup_error_contains(
      [&] {
        static_cast<void>(
            irst::load_ir_mel_channels(registry, 1, c2_config, image_config));
      },
      "IR MEL provider does not advertise required capabilities");

  std::filesystem::remove(registry);
}

TEST(IrMelLoaderTest, RejectsImageFormatNotMono) {
  const std::filesystem::path registry = write_registry_file(
      "irst_ir_mel_registry_not_mono.json",
      nlohmann::json{{"1",
                      {{"library", TEST_IR_MEL_NOT_MONO_LIBRARY},
                       {"config", "/dummy.json"}}}});
  ams::iface::irmel::Config c2_config = c2_channel_config();
  ams::iface::irmel::Config image_config = image_channel_config();

  expect_fatal_startup_error_contains(
      [&] {
        static_cast<void>(
            irst::load_ir_mel_channels(registry, 1, c2_config, image_config));
      },
      "IR MEL image channel format is not Mono");

  std::filesystem::remove(registry);
}

TEST(IrMelLoaderTest, RejectsImageDepthNot8Bit) {
  const std::filesystem::path registry = write_registry_file(
      "irst_ir_mel_registry_not_8bit.json",
      nlohmann::json{{"1",
                      {{"library", TEST_IR_MEL_NOT_8BIT_LIBRARY},
                       {"config", "/dummy.json"}}}});
  ams::iface::irmel::Config c2_config = c2_channel_config();
  ams::iface::irmel::Config image_config = image_channel_config();

  expect_fatal_startup_error_contains(
      [&] {
        static_cast<void>(
            irst::load_ir_mel_channels(registry, 1, c2_config, image_config));
      },
      "IR MEL image channel bit depth is not 8");

  std::filesystem::remove(registry);
}
