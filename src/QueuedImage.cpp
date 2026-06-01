#include "QueuedImage.hpp"

namespace irst {

QueuedImage::QueuedImage(ams::iface::irmel::FrameHeader header,
                         std::shared_ptr<ams::iface::irmel::Buffer> buffer)
    : header_(std::move(header)), buffer_(std::move(buffer)) {}

QueuedImage::~QueuedImage() {
  if (buffer_) {
    buffer_->release();
  }
}

QueuedImage::QueuedImage(QueuedImage &&other) noexcept
    : header_(std::move(other.header_)),
      buffer_(std::exchange(other.buffer_, nullptr)) {}

QueuedImage &QueuedImage::operator=(QueuedImage &&other) noexcept {
  if (this != &other) {
    if (buffer_) {
      buffer_->release();
    }
    header_ = std::move(other.header_);
    buffer_ = std::exchange(other.buffer_, nullptr);
  }
  return *this;
}

const ams::iface::irmel::FrameHeader &QueuedImage::header() const {
  return header_;
}

const ams::iface::irmel::Buffer *QueuedImage::buffer() const {
  return buffer_.get();
}

ams::iface::irmel::Buffer *QueuedImage::buffer() { return buffer_.get(); }

} // namespace irst
