#include "IrMelBufferPool.hpp"

#include <cstdint>
#include <functional>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

#include <gtest/gtest.h>

namespace {

class RecordingChannel final : public ams::iface::irmel::Channel {
public:
  ams::iface::irmel::Return register_result =
      ams::iface::irmel::Return::Success;
  ams::iface::irmel::Return enable_result = ams::iface::irmel::Return::Success;
  std::size_t fail_register_at = static_cast<std::size_t>(-1);
  std::vector<std::shared_ptr<ams::iface::irmel::Buffer>> registered_buffers;
  bool enable_called = false;
  std::size_t registered_count_at_enable = 0;

  ams::iface::mel::RequestFor<ams::iface::irmel::Return>
  sendKeepAliveRep() override {
    throw std::logic_error("not implemented");
  }

  ams::iface::mel::RequestFor<ams::iface::irmel::ChannelCommsTestRep>
  send(ams::iface::irmel::ChannelCommsTestReq) override {
    throw std::logic_error("not implemented");
  }

  ams::iface::irmel::Return
  registerBuffer(std::shared_ptr<ams::iface::irmel::Buffer> buffer) override {
    if (registered_buffers.size() == fail_register_at) {
      return register_result;
    }
    registered_buffers.push_back(std::move(buffer));
    return ams::iface::irmel::Return::Success;
  }

  ams::iface::irmel::Return
  unregisterBuffer(std::shared_ptr<ams::iface::irmel::Buffer>) override {
    return ams::iface::irmel::Return::Success;
  }

  ams::iface::irmel::Return enable() override {
    enable_called = true;
    registered_count_at_enable = registered_buffers.size();
    return enable_result;
  }

  ams::iface::irmel::Return disable() override {
    return ams::iface::irmel::Return::Success;
  }

  ams::iface::irmel::ChannelCapability getCapabilities() const override {
    throw std::logic_error("not implemented");
  }

  ams::iface::irmel::Return registerMetadataCallback(
      std::function<void(ams::iface::irmel::Channel &,
                         const ams::iface::irmel::ChannelCommsTestRep *const)>)
      override {
    return ams::iface::irmel::Return::NotSupported;
  }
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

} // namespace

TEST(IrMelBufferPoolTest, LocalBufferReportsOwnedStorageAndHostFlag) {
  irst::LocalIrMelBuffer buffer(64U, 7);

  EXPECT_NE(buffer.getBufferAddress(), nullptr);
  EXPECT_EQ(buffer.getImageAddress(), buffer.getBufferAddress());
  EXPECT_EQ(buffer.getSize(), 64);
  EXPECT_EQ(buffer.getContext(), 7);

  std::vector<ams::iface::irmel::BufferFlag> flags;
  EXPECT_EQ(buffer.getFlags(flags), ams::iface::irmel::Return::Success);
  ASSERT_EQ(flags.size(), 1U);
  EXPECT_EQ(flags.front(), ams::iface::irmel::BufferFlag::Host);

  EXPECT_EQ(buffer.release_count(), 0U);
  EXPECT_EQ(buffer.release(), ams::iface::irmel::Return::Success);
  EXPECT_EQ(buffer.release_count(), 1U);
}

TEST(IrMelBufferPoolTest, LocalBufferInitAcceptsOwnedStorageOnly) {
  irst::LocalIrMelBuffer buffer(64U, 7);

  EXPECT_EQ(buffer.init(buffer.getBufferAddress(), 64U, 11),
            ams::iface::irmel::Return::Success);
  EXPECT_EQ(buffer.getContext(), 11);
  EXPECT_EQ(buffer.init(nullptr, 64U, 12),
            ams::iface::irmel::Return::BadPointer);
  EXPECT_EQ(buffer.init(buffer.getBufferAddress(), 63U, 12),
            ams::iface::irmel::Return::BadPointer);
}

TEST(IrMelBufferPoolTest, RegistersAllBuffersBeforeEnablingChannel) {
  RecordingChannel channel;

  irst::IrMelBufferPool pool =
      irst::start_ir_mel_image_channel(channel, 128U, 3U);

  EXPECT_EQ(pool.size(), 3U);
  EXPECT_EQ(channel.registered_buffers.size(), 3U);
  EXPECT_TRUE(channel.enable_called);
  EXPECT_EQ(channel.registered_count_at_enable, 3U);
  for (std::size_t index = 0; index < pool.size(); ++index) {
    EXPECT_EQ(pool[index], channel.registered_buffers[index]);
    EXPECT_EQ(pool[index]->getSize(), 128);
    EXPECT_EQ(pool[index]->getContext(), static_cast<std::int64_t>(index));
  }
}

TEST(IrMelBufferPoolTest, FailsClearlyWhenBufferRegistrationFails) {
  RecordingChannel channel;
  channel.fail_register_at = 1U;
  channel.register_result = ams::iface::irmel::Return::Fail;

  expect_runtime_error_contains(
      [&] {
        static_cast<void>(irst::start_ir_mel_image_channel(channel, 128U, 3U));
      },
      "IR MEL registerBuffer failed for buffer 1: Fail");
  EXPECT_FALSE(channel.enable_called);
}

TEST(IrMelBufferPoolTest,
     LeavesRegisteredBuffersInCallerOwnedPoolWhenRegistrationFails) {
  RecordingChannel channel;
  channel.fail_register_at = 1U;
  channel.register_result = ams::iface::irmel::Return::Fail;
  irst::IrMelBufferPool pool;

  expect_runtime_error_contains(
      [&] { irst::start_ir_mel_image_channel(channel, pool, 128U, 3U); },
      "IR MEL registerBuffer failed for buffer 1: Fail");

  ASSERT_EQ(pool.size(), 1U);
  ASSERT_EQ(channel.registered_buffers.size(), 1U);
  EXPECT_EQ(pool.front(), channel.registered_buffers.front());
  EXPECT_FALSE(channel.enable_called);
}

TEST(IrMelBufferPoolTest, FailsClearlyWhenEnableFails) {
  RecordingChannel channel;
  channel.enable_result = ams::iface::irmel::Return::NotSupported;

  expect_runtime_error_contains(
      [&] {
        static_cast<void>(irst::start_ir_mel_image_channel(channel, 128U, 3U));
      },
      "IR MEL enable failed: NotSupported");
  EXPECT_TRUE(channel.enable_called);
  EXPECT_EQ(channel.registered_buffers.size(), 3U);
}

TEST(IrMelBufferPoolTest,
     LeavesRegisteredBuffersInCallerOwnedPoolWhenEnableFails) {
  RecordingChannel channel;
  channel.enable_result = ams::iface::irmel::Return::NotSupported;
  irst::IrMelBufferPool pool;

  expect_runtime_error_contains(
      [&] { irst::start_ir_mel_image_channel(channel, pool, 128U, 3U); },
      "IR MEL enable failed: NotSupported");

  EXPECT_TRUE(channel.enable_called);
  ASSERT_EQ(pool.size(), 3U);
  ASSERT_EQ(channel.registered_buffers.size(), 3U);
  for (std::size_t index = 0; index < pool.size(); ++index) {
    EXPECT_EQ(pool[index], channel.registered_buffers[index]);
  }
}

TEST(IrMelBufferPoolTest, RejectsEmptyPoolOrZeroSizedBuffers) {
  RecordingChannel channel;

  EXPECT_THROW(
      static_cast<void>(irst::start_ir_mel_image_channel(channel, 0U, 3U)),
      std::invalid_argument);
  EXPECT_THROW(
      static_cast<void>(irst::start_ir_mel_image_channel(channel, 128U, 0U)),
      std::invalid_argument);
}
