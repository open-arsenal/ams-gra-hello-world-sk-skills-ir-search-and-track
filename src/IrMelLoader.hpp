#pragma once

#include <chrono>
#include <filesystem>
#include <memory>
#include <stdexcept>

#include <irmel/library/c2/C2Channel.h>
#include <irmel/library/image/ImageChannel.h>
#include <irmel/library/irmel-types/Config.h>
#include <irmel/library/irmel-types/Control.h>

#include "Config.hpp"
#include "IrMelBufferPool.hpp"

namespace irst {

/// Raised when IR MEL registry, dynamic-library, or factory-symbol setup is
/// structurally invalid and cannot be recovered by retrying.
class IrMelFatalStartupError : public std::runtime_error {
public:
  using std::runtime_error::runtime_error;
};

/// Raised when the IR MEL provider rejects an otherwise well-formed control
/// command.
class IrMelCommandRejected : public std::runtime_error {
public:
  using std::runtime_error::runtime_error;
};

/// Raised when the IR MEL control path is structurally unavailable or returns
/// an invalid response.
class IrMelControlPathError : public std::runtime_error {
public:
  using std::runtime_error::runtime_error;
};

/// Loaded IR MEL channels required by the runtime.
struct IrMelChannels {
  /// MEL Control interface.
  std::shared_ptr<ams::iface::irmel::Control> control;

  /// C2 channel used to command the optical MFA into operate state.
  std::shared_ptr<ams::iface::irmel::C2Channel> c2_channel;

  /// Image channel used to receive Mono8 IR frames.
  std::shared_ptr<ams::iface::irmel::ImageChannel> image_channel;
};

/// Runtime-owned IR MEL resources.
///
/// The buffer pool is declared before the channels so C++ destroys channel
/// handles before releasing buffers registered with the image channel.
struct StartedIrMel {
  /// Local buffers registered with the image channel.
  IrMelBufferPool buffers;

  /// C2 channel used to command the optical MFA into operate state.
  std::shared_ptr<ams::iface::irmel::C2Channel> c2_channel;

  /// Image channel used to receive Mono8 IR frames.
  std::shared_ptr<ams::iface::irmel::ImageChannel> image_channel;

  /// MEL Control interface.
  std::shared_ptr<ams::iface::irmel::Control> control;
};

/// Releases runtime-owned IR MEL resources before retrying.
///
/// Channels are reset before the registered buffers so provider-owned channel
/// state is torn down while the buffers remain valid.
void release_started_ir_mel(StartedIrMel &resources);

/// Loads IR MEL C2 and image channels dynamically through configured factory
/// symbols.
///
/// Parses the JSON registry at `registry_path` to find the shared library path
/// for `ir_mel_id`, loads the library using `dlopen`, resolves
/// `getControl`, and invokes the factory to get the `Control` instance. The
/// returned shared pointers keep the loaded library open until both channels
/// and the `Control` object are destroyed.
///
/// Throws `std::runtime_error` on registry parse failure, missing ID, invalid
/// registry entry, `dlopen` failure, missing factory symbol, or null factory
/// result.
[[nodiscard]] IrMelChannels
load_ir_mel_channels(const std::filesystem::path &registry_path, int ir_mel_id,
                     ams::iface::irmel::Config &c2_config,
                     ams::iface::irmel::Config &image_config);

/// Commands the IR MEL C2 channel into `MFA_State::Operate`.
///
/// Throws `IrMelControlPathError` when the channel is unavailable, the command
/// times out, or the provider returns a structurally invalid response. Throws
/// `IrMelCommandRejected` when the MEL provider rejects the request.
void command_ir_mel_operate(
    const std::shared_ptr<ams::iface::irmel::C2Channel> &c2_channel,
    std::chrono::steady_clock::duration timeout = std::chrono::seconds{5});

} // namespace irst
