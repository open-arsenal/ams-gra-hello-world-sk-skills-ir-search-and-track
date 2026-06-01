#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <functional>
#include <future>
#include <memory>
#include <stdexcept>
#include <thread>
#include <vector>

#include "ImageFrameQueue.hpp"

// We need a dummy Channel subclass to pass to onImage.
class DummyChannel : public ams::iface::irmel::Channel {
public:
  ams::iface::mel::RequestFor<ams::iface::irmel::Return>
  sendKeepAliveRep() override {
    throw std::logic_error("not impl");
  }
  ams::iface::mel::RequestFor<ams::iface::irmel::ChannelCommsTestRep>
  send(ams::iface::irmel::ChannelCommsTestReq) override {
    throw std::logic_error("not impl");
  }
  ams::iface::irmel::Return
  registerBuffer(std::shared_ptr<ams::iface::irmel::Buffer>) override {
    return ams::iface::irmel::Return::Success;
  }
  ams::iface::irmel::Return
  unregisterBuffer(std::shared_ptr<ams::iface::irmel::Buffer>) override {
    return ams::iface::irmel::Return::Success;
  }
  ams::iface::irmel::Return enable() override {
    return ams::iface::irmel::Return::Success;
  }
  ams::iface::irmel::Return disable() override {
    return ams::iface::irmel::Return::Success;
  }
  ams::iface::irmel::ChannelCapability getCapabilities() const override {
    throw std::logic_error("not impl");
  }
  ams::iface::irmel::Return registerMetadataCallback(
      std::function<void(ams::iface::irmel::Channel &,
                         const ams::iface::irmel::ChannelCommsTestRep *const)>)
      override {
    return ams::iface::irmel::Return::Success;
  }
};

// Fake buffer used only to trace releases.
class MockBuffer : public ams::iface::irmel::Buffer {
public:
  explicit MockBuffer(std::function<void()> release_callback = {})
      : release_callback_(std::move(release_callback)) {}

  std::atomic<int> release_count{0};

  ams::iface::irmel::Return init(void *, const size_t, const int64_t) override {
    return ams::iface::irmel::Return::Success;
  }
  void *getBufferAddress() const override { return nullptr; }
  void *getImageAddress() const override { return nullptr; }
  int64_t getSize() const override { return 0; }
  int64_t getContext() const override { return 0; }

  ams::iface::irmel::Return release() override {
    release_count++;
    if (release_callback_) {
      release_callback_();
    }
    return ams::iface::irmel::Return::Success;
  }

  ams::iface::irmel::Return
  getFlags(std::vector<ams::iface::irmel::BufferFlag> &) const override {
    return ams::iface::irmel::Return::Success;
  }
  void addFlag(ams::iface::irmel::BufferFlag) override {}
  void setFlags(const std::vector<ams::iface::irmel::BufferFlag> &) override {}

private:
  std::function<void()> release_callback_;
};

TEST(ImageFrameQueueTest, PushAndPop) {
  irst::ImageFrameQueue queue;
  DummyChannel channel;
  ams::iface::irmel::FrameHeader header;
  header.setFrameID(1234);

  auto buffer = std::make_shared<MockBuffer>();
  queue.onImage(channel, header, buffer);

  irst::QueuedImage img = queue.pop();
  EXPECT_EQ(img.header().getFrameID(), 1234);
}

TEST(ImageFrameQueueTest, DropsOldestWhenCapacityReached) {
  irst::ImageFrameQueue queue;
  DummyChannel channel;

  std::vector<std::shared_ptr<MockBuffer>> buffers;

  // Push one more than capacity
  for (std::size_t i = 0; i < irst::ImageFrameQueue::kMaxCapacity + 1; i++) {
    ams::iface::irmel::FrameHeader header;
    header.setFrameID(static_cast<std::uint32_t>(i));

    auto buffer = std::make_shared<MockBuffer>();
    buffers.push_back(buffer);
    queue.onImage(channel, header, buffer);
  }

  // The very first frame pushed (ID 0) should have been dropped and released
  EXPECT_EQ(buffers[0]->release_count.load(), 1);

  // The remaining frames should be IDs 1 through 5
  for (std::size_t i = 1; i <= irst::ImageFrameQueue::kMaxCapacity; i++) {
    irst::QueuedImage img = queue.pop();
    EXPECT_EQ(img.header().getFrameID(), i);
  }
}

TEST(ImageFrameQueueTest, DroppedFrameReleaseCanReenterQueue) {
  auto queue = std::make_shared<irst::ImageFrameQueue>();
  DummyChannel channel;

  ams::iface::irmel::FrameHeader first_header;
  first_header.setFrameID(1);
  auto dropped_buffer = std::make_shared<MockBuffer>([queue]() {
    static_cast<void>(queue->pop_for(std::chrono::milliseconds(1)));
  });
  queue->onImage(channel, first_header, dropped_buffer);

  for (std::uint32_t frame_id = 2;
       frame_id <= irst::ImageFrameQueue::kMaxCapacity; ++frame_id) {
    ams::iface::irmel::FrameHeader header;
    header.setFrameID(frame_id);
    queue->onImage(channel, header, std::make_shared<MockBuffer>());
  }

  auto completed = std::make_shared<std::promise<void>>();
  std::future<void> done = completed->get_future();
  std::thread worker([queue, completed, &channel]() {
    ams::iface::irmel::FrameHeader overflow_header;
    overflow_header.setFrameID(99);
    queue->onImage(channel, overflow_header, std::make_shared<MockBuffer>());
    completed->set_value();
  });

  if (done.wait_for(std::chrono::milliseconds(250)) !=
      std::future_status::ready) {
    worker.detach();
    FAIL() << "onImage did not complete after a dropped buffer re-entered the "
              "queue during release";
  }
  worker.join();
  EXPECT_EQ(dropped_buffer->release_count.load(), 1);
}

TEST(ImageFrameQueueTest, ClearReleaseCanReenterQueue) {
  auto queue = std::make_shared<irst::ImageFrameQueue>();
  DummyChannel channel;

  ams::iface::irmel::FrameHeader header;
  header.setFrameID(1);
  auto buffer = std::make_shared<MockBuffer>([queue]() {
    static_cast<void>(queue->pop_for(std::chrono::milliseconds(1)));
  });
  queue->onImage(channel, header, buffer);

  auto completed = std::make_shared<std::promise<void>>();
  std::future<void> done = completed->get_future();
  std::thread worker([queue, completed]() {
    queue->clear();
    completed->set_value();
  });

  if (done.wait_for(std::chrono::milliseconds(250)) !=
      std::future_status::ready) {
    worker.detach();
    FAIL() << "clear did not complete after a dropped buffer re-entered the "
              "queue during release";
  }
  worker.join();
  EXPECT_EQ(buffer->release_count.load(), 1);
}

TEST(ImageFrameQueueTest, BlockingPopWaitsForPush) {
  irst::ImageFrameQueue queue;
  DummyChannel channel;

  auto future = std::async(std::launch::async, [&queue]() {
    // Will block until push
    return queue.pop();
  });

  // Sleep to give the future thread time to block
  std::this_thread::sleep_for(std::chrono::milliseconds(20));

  ams::iface::irmel::FrameHeader header;
  header.setFrameID(999);
  auto buffer = std::make_shared<MockBuffer>();
  queue.onImage(channel, header, buffer);

  irst::QueuedImage result = future.get();
  EXPECT_EQ(result.header().getFrameID(), 999);
}

TEST(ImageFrameQueueTest, TimedPopReturnsEmptyWhenNoFrameArrives) {
  irst::ImageFrameQueue queue;

  const auto result = queue.pop_for(std::chrono::milliseconds(1));

  EXPECT_FALSE(result.has_value());
}

TEST(ImageFrameQueueTest, ClearDropsQueuedFrames) {
  irst::ImageFrameQueue queue;
  DummyChannel channel;
  std::vector<std::shared_ptr<MockBuffer>> buffers;

  for (std::uint32_t frame_id = 1; frame_id <= 3; ++frame_id) {
    ams::iface::irmel::FrameHeader header;
    header.setFrameID(frame_id);
    auto buffer = std::make_shared<MockBuffer>();
    buffers.push_back(buffer);
    queue.onImage(channel, header, buffer);
  }

  queue.clear();

  for (const auto &buffer : buffers) {
    EXPECT_EQ(buffer->release_count.load(), 1);
  }
  EXPECT_FALSE(queue.pop_for(std::chrono::milliseconds(1)).has_value());
}
