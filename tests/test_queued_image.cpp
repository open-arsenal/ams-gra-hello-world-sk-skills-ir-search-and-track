#include <gtest/gtest.h>

#include <memory>
#include <vector>

#include "QueuedImage.hpp"
#include <irmel/library/irmel-types/Buffer.h>

class FakeBuffer : public ams::iface::irmel::Buffer {
public:
  int release_count = 0;

  ams::iface::irmel::Return init(void * /*addr*/, const size_t /*sz*/,
                                 const int64_t /*ctx*/) override {
    return ams::iface::irmel::Return::Success;
  }
  void *getBufferAddress() const override { return nullptr; }
  void *getImageAddress() const override { return nullptr; }
  int64_t getSize() const override { return 0; }
  int64_t getContext() const override { return 0; }

  ams::iface::irmel::Return release() override {
    release_count++;
    return ams::iface::irmel::Return::Success;
  }

  ams::iface::irmel::Return getFlags(
      std::vector<ams::iface::irmel::BufferFlag> & /*flags*/) const override {
    return ams::iface::irmel::Return::Success;
  }
  void addFlag(ams::iface::irmel::BufferFlag /*flag*/) override {}
  void setFlags(
      const std::vector<ams::iface::irmel::BufferFlag> & /*flags*/) override {}
};

TEST(QueuedImageTest, ReleasesBufferOnDestruction) {
  auto buffer = std::make_shared<FakeBuffer>();
  {
    irst::QueuedImage image(ams::iface::irmel::FrameHeader{}, buffer);
    EXPECT_EQ(buffer->release_count, 0);
  }
  EXPECT_EQ(buffer->release_count, 1);
}

TEST(QueuedImageTest, MoveConstructorTransfersOwnership) {
  auto buffer = std::make_shared<FakeBuffer>();
  {
    irst::QueuedImage img1(ams::iface::irmel::FrameHeader{}, buffer);
    irst::QueuedImage img2(std::move(img1));

    // Neither destruction has happened yet, and move shouldn't trigger release
    EXPECT_EQ(buffer->release_count, 0);
  }
  // After both go out of scope, release should be called exactly once
  EXPECT_EQ(buffer->release_count, 1);
}

TEST(QueuedImageTest, MoveAssignmentReleasesPreviousAndTransfersOwnership) {
  auto buffer1 = std::make_shared<FakeBuffer>();
  auto buffer2 = std::make_shared<FakeBuffer>();
  {
    irst::QueuedImage img1(ams::iface::irmel::FrameHeader{}, buffer1);
    irst::QueuedImage img2(ams::iface::irmel::FrameHeader{}, buffer2);

    // img1 is overwritten by img2. img1 must release its own buffer.
    img1 = std::move(img2);

    EXPECT_EQ(buffer1->release_count, 1);
    EXPECT_EQ(buffer2->release_count, 0);
  }
  // After scope exits, img1 (which holds buffer2) is destroyed, releasing it.
  EXPECT_EQ(buffer1->release_count, 1);
  EXPECT_EQ(buffer2->release_count, 1);
}
