#include "IrMelBufferPool.hpp"

#include <algorithm>
#include <limits>
#include <stdexcept>
#include <string>
#include <utility>

namespace irst {
namespace {

[[nodiscard]] const char *return_name(ams::iface::irmel::Return value) {
  switch (value) {
  case ams::iface::irmel::Return::Success:
    return "Success";
  case ams::iface::irmel::Return::BadPointer:
    return "BadPointer";
  case ams::iface::irmel::Return::Fail:
    return "Fail";
  case ams::iface::irmel::Return::NotSupported:
    return "NotSupported";
  case ams::iface::irmel::Return::NotImplemented:
    return "NotImplemented";
  }
  return "Unknown";
}

[[nodiscard]] std::int64_t checked_size(std::size_t size_bytes) {
  if (size_bytes == 0U) {
    throw std::invalid_argument(
        "ir_mel_max_frame_bytes must be greater than 0");
  }
  if (size_bytes >
      static_cast<std::size_t>(std::numeric_limits<std::int64_t>::max())) {
    throw std::invalid_argument(
        "ir_mel_max_frame_bytes exceeds IR MEL Buffer size range");
  }
  return static_cast<std::int64_t>(size_bytes);
}

} // namespace

LocalIrMelBuffer::LocalIrMelBuffer(std::size_t size_bytes, std::int64_t context)
    : storage_(static_cast<std::size_t>(checked_size(size_bytes))),
      context_(context) {}

ams::iface::irmel::Return LocalIrMelBuffer::init(void *addr, const size_t sz,
                                                 const int64_t ctx) {
  if (addr != storage_.data() || sz != storage_.size()) {
    return ams::iface::irmel::Return::BadPointer;
  }
  context_ = ctx;
  return ams::iface::irmel::Return::Success;
}

void *LocalIrMelBuffer::getBufferAddress() const {
  return const_cast<std::uint8_t *>(storage_.data());
}

void *LocalIrMelBuffer::getImageAddress() const {
  return const_cast<std::uint8_t *>(storage_.data());
}

int64_t LocalIrMelBuffer::getSize() const {
  return checked_size(storage_.size());
}

int64_t LocalIrMelBuffer::getContext() const { return context_; }

ams::iface::irmel::Return LocalIrMelBuffer::release() {
  ++release_count_;
  return ams::iface::irmel::Return::Success;
}

ams::iface::irmel::Return LocalIrMelBuffer::getFlags(
    std::vector<ams::iface::irmel::BufferFlag> &flags) const {
  flags = flags_;
  return ams::iface::irmel::Return::Success;
}

void LocalIrMelBuffer::addFlag(ams::iface::irmel::BufferFlag flag) {
  if (std::find(flags_.begin(), flags_.end(), flag) == flags_.end()) {
    flags_.push_back(flag);
  }
}

void LocalIrMelBuffer::setFlags(
    const std::vector<ams::iface::irmel::BufferFlag> &flags) {
  flags_ = flags;
}

std::uint64_t LocalIrMelBuffer::release_count() const { return release_count_; }

void start_ir_mel_image_channel(ams::iface::irmel::Channel &channel,
                                IrMelBufferPool &buffers,
                                std::size_t max_frame_bytes,
                                std::size_t buffer_pool_count) {
  static_cast<void>(checked_size(max_frame_bytes));
  if (!buffers.empty()) {
    throw std::invalid_argument("IR MEL buffer pool must start empty");
  }
  if (buffer_pool_count == 0U) {
    throw std::invalid_argument(
        "ir_mel_buffer_pool_count must be greater than 0");
  }
  if (buffer_pool_count >
      static_cast<std::size_t>(std::numeric_limits<std::int64_t>::max())) {
    throw std::invalid_argument(
        "ir_mel_buffer_pool_count exceeds IR MEL Buffer context range");
  }

  buffers.reserve(buffer_pool_count);
  for (std::size_t index = 0; index < buffer_pool_count; ++index) {
    auto buffer = std::make_shared<LocalIrMelBuffer>(
        max_frame_bytes, static_cast<std::int64_t>(index));
    const ams::iface::irmel::Return result = channel.registerBuffer(buffer);
    if (result != ams::iface::irmel::Return::Success) {
      throw std::runtime_error("IR MEL registerBuffer failed for buffer " +
                               std::to_string(index) + ": " +
                               return_name(result));
    }
    buffers.push_back(std::move(buffer));
  }

  const ams::iface::irmel::Return enable_result = channel.enable();
  if (enable_result != ams::iface::irmel::Return::Success) {
    throw std::runtime_error(std::string("IR MEL enable failed: ") +
                             return_name(enable_result));
  }
}

IrMelBufferPool start_ir_mel_image_channel(ams::iface::irmel::Channel &channel,
                                           std::size_t max_frame_bytes,
                                           std::size_t buffer_pool_count) {
  IrMelBufferPool buffers;
  start_ir_mel_image_channel(channel, buffers, max_frame_bytes,
                             buffer_pool_count);
  return buffers;
}

} // namespace irst
