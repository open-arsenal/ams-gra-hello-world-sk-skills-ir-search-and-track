#pragma once

#include <memory>
#include <utility>

#include <irmel/library/irmel-types/Buffer.h>
#include <irmel/library/irmel-types/FrameHeader.h>

namespace irst {

/// Move-only RAII wrapper for an IR MEL Buffer and its FrameHeader.
/// Ensures Buffer::release() is called exactly once when the wrapper is
/// destroyed.
class QueuedImage {
public:
  /// Constructs a QueuedImage owning the provided buffer.
  QueuedImage(ams::iface::irmel::FrameHeader header,
              std::shared_ptr<ams::iface::irmel::Buffer> buffer);

  /// Destroys the QueuedImage, releasing the buffer if it is still owned.
  ~QueuedImage();

  /// Transfers ownership of the queued frame and buffer from `other`.
  QueuedImage(QueuedImage &&other) noexcept;
  /// Releases any owned buffer and transfers ownership from `other`.
  QueuedImage &operator=(QueuedImage &&other) noexcept;
  QueuedImage(const QueuedImage &) = delete;
  QueuedImage &operator=(const QueuedImage &) = delete;

  /// Returns the frame header.
  [[nodiscard]] const ams::iface::irmel::FrameHeader &header() const;

  /// Returns the underlying buffer.
  [[nodiscard]] const ams::iface::irmel::Buffer *buffer() const;

  /// Returns the underlying buffer.
  [[nodiscard]] ams::iface::irmel::Buffer *buffer();

private:
  ams::iface::irmel::FrameHeader header_;
  std::shared_ptr<ams::iface::irmel::Buffer> buffer_;
};

} // namespace irst
