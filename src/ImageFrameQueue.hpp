#pragma once

#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <memory>
#include <mutex>
#include <optional>
#include <queue>

#include <irmel/library/irmel-types/Buffer.h>
#include <irmel/library/irmel-types/Channel.h>
#include <irmel/library/irmel-types/FrameHeader.h>
#include <irmel/library/irmel-types/ImageListener.h>

#include "QueuedImage.hpp"

namespace irst {

/// A thread-safe queue that receives images from the IR MEL and buffers them
/// for the application pipeline.
class ImageFrameQueue : public ams::iface::irmel::ImageListener {
public:
  /// The maximum number of frames to buffer before dropping the oldest.
  static constexpr std::size_t kMaxCapacity = 5;

  ImageFrameQueue() = default;
  ~ImageFrameQueue() override = default;

  // Non-copyable, non-movable
  ImageFrameQueue(const ImageFrameQueue &) = delete;
  ImageFrameQueue &operator=(const ImageFrameQueue &) = delete;
  ImageFrameQueue(ImageFrameQueue &&) = delete;
  ImageFrameQueue &operator=(ImageFrameQueue &&) = delete;

  /// Called by the IR MEL on its producer thread when a new image is available.
  void onImage(const ams::iface::irmel::Channel &channel,
               const ams::iface::irmel::FrameHeader &header,
               std::shared_ptr<ams::iface::irmel::Buffer> buffer) override;

  /// Blocks until an image is available, then returns it.
  [[nodiscard]] QueuedImage pop();

  /// Blocks until an image is available or the timeout expires.
  [[nodiscard]] std::optional<QueuedImage>
  pop_for(std::chrono::milliseconds timeout);

  /// Drops any queued frames.
  void clear();

private:
  std::mutex mutex_;
  std::condition_variable cv_;
  std::queue<QueuedImage> queue_;
};

} // namespace irst
