#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

#include <irmel/library/irmel-types/Buffer.h>
#include <irmel/library/irmel-types/Channel.h>

namespace irst {

/// Local host-memory image buffer registered with an IR MEL image channel.
class LocalIrMelBuffer final : public ams::iface::irmel::Buffer {
public:
  /// Creates a buffer that owns `size_bytes` bytes and reports `context` to the
  /// IR MEL.
  LocalIrMelBuffer(std::size_t size_bytes, std::int64_t context);

  /// Reinitializes the buffer only when the supplied address and size match the
  /// owned storage.
  ams::iface::irmel::Return init(void *addr, const size_t sz,
                                 const int64_t ctx) override;

  /// Returns the start of the owned host-memory buffer.
  [[nodiscard]] void *getBufferAddress() const override;

  /// Returns the start of the image payload in the owned host-memory buffer.
  [[nodiscard]] void *getImageAddress() const override;

  /// Returns the owned buffer size in bytes.
  [[nodiscard]] int64_t getSize() const override;

  /// Returns the caller-supplied buffer context.
  [[nodiscard]] int64_t getContext() const override;

  /// Marks the buffer released for reuse by the IR MEL implementation.
  ams::iface::irmel::Return release() override;

  /// Writes the current buffer flags to `flags`.
  ams::iface::irmel::Return
  getFlags(std::vector<ams::iface::irmel::BufferFlag> &flags) const override;

  /// Adds a buffer flag.
  void addFlag(ams::iface::irmel::BufferFlag flag) override;

  /// Replaces the current buffer flags.
  void
  setFlags(const std::vector<ams::iface::irmel::BufferFlag> &flags) override;

  /// Returns the number of times `release()` has been called.
  [[nodiscard]] std::uint64_t release_count() const;

private:
  std::vector<std::uint8_t> storage_;
  std::int64_t context_ = 0;
  std::vector<ams::iface::irmel::BufferFlag> flags_{
      ams::iface::irmel::BufferFlag::Host};
  std::uint64_t release_count_ = 0;
};

using IrMelBufferPool = std::vector<std::shared_ptr<ams::iface::irmel::Buffer>>;

/// Creates local image buffers in `buffers`, registers them with `channel`, and
/// enables the channel.
///
/// The caller owns `buffers` before registration begins so registered buffers
/// can remain alive while provider channel handles are torn down on startup
/// failures.
void start_ir_mel_image_channel(ams::iface::irmel::Channel &channel,
                                IrMelBufferPool &buffers,
                                std::size_t max_frame_bytes,
                                std::size_t buffer_pool_count);

/// Creates local image buffers, registers them with `channel`, enables the
/// channel, and returns the retained pool.
[[nodiscard]] IrMelBufferPool
start_ir_mel_image_channel(ams::iface::irmel::Channel &channel,
                           std::size_t max_frame_bytes,
                           std::size_t buffer_pool_count);

} // namespace irst
