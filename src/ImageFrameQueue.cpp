#include "ImageFrameQueue.hpp"
#include "RuntimeControl.hpp"

#include <algorithm>
#include <utility>

namespace irst {

void ImageFrameQueue::onImage(
    const ams::iface::irmel::Channel & /*channel*/,
    const ams::iface::irmel::FrameHeader &header,
    std::shared_ptr<ams::iface::irmel::Buffer> buffer) {
  std::optional<QueuedImage> dropped;
  {
    std::lock_guard<std::mutex> lock(mutex_);

    // If queue is full, drop the oldest frame to avoid memory exhaustion.
    // Destruction releases the external IR MEL buffer, so defer it until after
    // the queue mutex is unlocked.
    if (queue_.size() >= kMaxCapacity) {
      dropped.emplace(std::move(queue_.front()));
      queue_.pop();
    }

    queue_.push(QueuedImage(header, std::move(buffer)));
    cv_.notify_one();
  }
}

QueuedImage ImageFrameQueue::pop() {
  std::unique_lock<std::mutex> lock(mutex_);
  cv_.wait(lock, [this]() { return !queue_.empty(); });

  QueuedImage image = std::move(queue_.front());
  queue_.pop();
  return image;
}

std::optional<QueuedImage>
ImageFrameQueue::pop_for(std::chrono::milliseconds timeout) {
  const auto deadline = std::chrono::steady_clock::now() + timeout;
  std::unique_lock<std::mutex> lock(mutex_);
  while (queue_.empty()) {
    if (shutdown_requested()) {
      return std::nullopt;
    }
    const auto now = std::chrono::steady_clock::now();
    if (now >= deadline) {
      return std::nullopt;
    }
    const auto slice = std::min(
        std::chrono::duration_cast<std::chrono::milliseconds>(deadline - now),
        std::chrono::milliseconds{100});
    static_cast<void>(
        cv_.wait_for(lock, std::max(slice, std::chrono::milliseconds{1}),
                     [this]() { return !queue_.empty(); }));
  }

  QueuedImage image = std::move(queue_.front());
  queue_.pop();
  return image;
}

void ImageFrameQueue::clear() {
  std::queue<QueuedImage> dropped;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    queue_.swap(dropped);
  }
}

} // namespace irst
