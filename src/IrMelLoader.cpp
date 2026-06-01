#include "IrMelLoader.hpp"

#include <dlfcn.h>

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <future>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <irmel/library/c2/ModeCmd.h>
#include <irmel/library/irmel-types/ChannelCapability.h>
#include <mel/library/MFA_Component.h>
#include <nlohmann/json.hpp>

namespace irst {
namespace {

struct DlCloser {
  void operator()(void *handle) const noexcept {
    if (handle != nullptr) {
      static_cast<void>(dlclose(handle));
    }
  }
};

using LibraryHandle = std::unique_ptr<void, DlCloser>;

struct LoadedIrMelChannels {
  LoadedIrMelChannels(LibraryHandle library_in,
                      std::shared_ptr<ams::iface::irmel::Control> control_in,
                      std::shared_ptr<ams::iface::irmel::C2Channel> c2_in,
                      std::shared_ptr<ams::iface::irmel::ImageChannel> image_in)
      : library(std::move(library_in)), control(std::move(control_in)),
        c2_channel(std::move(c2_in)), image_channel(std::move(image_in)) {}

  LibraryHandle library;
  std::shared_ptr<ams::iface::irmel::Control> control;
  std::shared_ptr<ams::iface::irmel::C2Channel> c2_channel;
  std::shared_ptr<ams::iface::irmel::ImageChannel> image_channel;
};

struct IrMelRegistryEntry {
  std::string library_path;
  std::string config_path;
};

[[nodiscard]] IrMelRegistryEntry
read_registry_entry(const std::filesystem::path &registry_path, int ir_mel_id) {
  std::ifstream registry_file(registry_path);
  if (!registry_file.is_open()) {
    throw IrMelFatalStartupError("failed to open IR MEL registry file: " +
                                 registry_path.string());
  }

  nlohmann::json registry;
  try {
    registry_file >> registry;
  } catch (const nlohmann::json::exception &error) {
    throw IrMelFatalStartupError(
        std::string("failed to parse IR MEL registry: ") + error.what());
  }

  const std::string id_str = std::to_string(ir_mel_id);
  if (!registry.contains(id_str)) {
    throw IrMelFatalStartupError(
        "IR MEL registry does not contain entry for ID " + id_str);
  }
  const nlohmann::json &entry = registry.at(id_str);
  if (!entry.is_object()) {
    throw IrMelFatalStartupError("IR MEL registry entry for ID " + id_str +
                                 " is not an object");
  }
  if (!entry.contains("library") || !entry.at("library").is_string()) {
    throw IrMelFatalStartupError("IR MEL registry entry for ID " + id_str +
                                 " is missing string 'library'");
  }
  if (!entry.contains("config") || !entry.at("config").is_string()) {
    throw IrMelFatalStartupError("IR MEL registry entry for ID " + id_str +
                                 " is missing string 'config'");
  }

  const std::string library_path = entry.at("library").get<std::string>();
  if (library_path.empty()) {
    throw IrMelFatalStartupError("IR MEL registry entry for ID " + id_str +
                                 " is an empty library path");
  }
  return IrMelRegistryEntry{.library_path = library_path,
                            .config_path =
                                entry.at("config").get<std::string>()};
}

[[nodiscard]] LibraryHandle open_library(const std::string &library_path) {
  void *library_handle = dlopen(library_path.c_str(), RTLD_NOW | RTLD_LOCAL);
  if (library_handle == nullptr) {
    const char *error_msg = dlerror();
    throw IrMelFatalStartupError(
        std::string("dlopen failed for IR MEL library: ") +
        (error_msg != nullptr ? error_msg : "unknown error"));
  }
  return LibraryHandle(library_handle);
}

[[nodiscard]] void *resolve_symbol(LibraryHandle &library,
                                   std::string_view symbol_name) {
  static_cast<void>(dlerror());
  void *symbol = dlsym(library.get(), std::string{symbol_name}.c_str());
  if (symbol == nullptr) {
    const char *error_msg = dlerror();
    throw IrMelFatalStartupError(
        "dlsym failed to find " + std::string{symbol_name} + ": " +
        (error_msg != nullptr ? error_msg : "unknown error"));
  }
  return symbol;
}

using fnGetControl = std::shared_ptr<ams::iface::irmel::Control> (*)(
    std::string_view, std::shared_ptr<::API_Manager>);

[[nodiscard]] fnGetControl load_get_control(LibraryHandle &library) {
  void *symbol = resolve_symbol(library, "getControl");
  fnGetControl get_control = nullptr;
  static_assert(sizeof(get_control) == sizeof(symbol));
  std::memcpy(&get_control, &symbol, sizeof(get_control));
  return get_control;
}

} // namespace

void release_started_ir_mel(StartedIrMel &resources) {
  resources.c2_channel.reset();
  resources.image_channel.reset();
  resources.control.reset();
  resources.buffers.clear();
}

IrMelChannels load_ir_mel_channels(const std::filesystem::path &registry_path,
                                   int ir_mel_id,
                                   ams::iface::irmel::Config &c2_config,
                                   ams::iface::irmel::Config &image_config) {
  const IrMelRegistryEntry entry =
      read_registry_entry(registry_path, ir_mel_id);
  LibraryHandle library = open_library(entry.library_path);
  const fnGetControl get_control = load_get_control(library);

  std::shared_ptr<ams::iface::irmel::Control> control =
      get_control(entry.config_path, nullptr);
  if (!control) {
    throw std::runtime_error("getControl returned null for IR MEL library: " +
                             entry.library_path);
  }

  if (control->init(entry.config_path) != ams::iface::irmel::Return::Success) {
    throw std::runtime_error("Control::init failed for IR MEL provider");
  }

  const std::vector<ams::iface::irmel::ChannelCapability> caps =
      control->getCapabilities();
  bool has_image = false;
  bool has_c2 = false;
  for (const auto &cap : caps) {
    for (const auto &type : cap.getChannelTypes()) {
      if (type == ams::iface::irmel::ChannelType::IRSTImage) {
        has_image = true;
      } else if (type == ams::iface::irmel::ChannelType::CommandAndControl) {
        has_c2 = true;
      }
    }
  }

  if (!has_image || !has_c2) {
    throw IrMelFatalStartupError(
        "IR MEL provider does not advertise required capabilities "
        "(IRSTImage and CommandAndControl)");
  }

  std::shared_ptr<ams::iface::irmel::Channel> raw_c2 =
      control->attachChannel(c2_config);
  if (!raw_c2) {
    throw std::runtime_error("attachChannel returned null for C2 config");
  }
  std::shared_ptr<ams::iface::irmel::C2Channel> c2_channel =
      std::dynamic_pointer_cast<ams::iface::irmel::C2Channel>(raw_c2);
  if (!c2_channel) {
    throw IrMelFatalStartupError(
        "attached C2 channel is not of type C2Channel");
  }

  std::shared_ptr<ams::iface::irmel::Channel> raw_image =
      control->attachChannel(image_config);
  if (!raw_image) {
    throw std::runtime_error("attachChannel returned null for Image config");
  }
  std::shared_ptr<ams::iface::irmel::ImageChannel> image_channel =
      std::dynamic_pointer_cast<ams::iface::irmel::ImageChannel>(raw_image);
  if (!image_channel) {
    throw IrMelFatalStartupError(
        "attached Image channel is not of type ImageChannel");
  }

  const ams::iface::irmel::ChannelCapability img_caps =
      image_channel->getCapabilities();
  if (img_caps.getFormat() != ams::iface::irmel::PixelFormat::Mono) {
    throw IrMelFatalStartupError("IR MEL image channel format is not Mono");
  }
  if (img_caps.getBitDepth() != 8) {
    throw IrMelFatalStartupError("IR MEL image channel bit depth is not 8");
  }

  auto owner = std::make_shared<LoadedIrMelChannels>(
      std::move(library), std::move(control), std::move(c2_channel),
      std::move(image_channel));
  auto *const ctl = owner->control.get();
  auto *const c2 = owner->c2_channel.get();
  auto *const image = owner->image_channel.get();
  return IrMelChannels{
      .control = std::shared_ptr<ams::iface::irmel::Control>(owner, ctl),
      .c2_channel = std::shared_ptr<ams::iface::irmel::C2Channel>(owner, c2),
      .image_channel = std::shared_ptr<ams::iface::irmel::ImageChannel>(
          std::move(owner), image)};
}

void command_ir_mel_operate(
    const std::shared_ptr<ams::iface::irmel::C2Channel> &c2_channel,
    std::chrono::steady_clock::duration timeout) {
  if (!c2_channel) {
    throw IrMelControlPathError("IR MEL C2 channel is unavailable");
  }

  if (c2_channel->enable() != ams::iface::irmel::Return::Success) {
    throw IrMelControlPathError("IR MEL C2 channel enable failed");
  }

  ams::iface::irmel::ModeCmd command;
  command.setState(ams::iface::mel::MFA_State::Operate);
  command.setMode(ams::iface::irmel::MFA_Mode::TaskSched);
  auto response = [&]() {
    try {
      return c2_channel->send(command);
    } catch (const std::exception &error) {
      throw IrMelControlPathError(
          std::string("IR MEL C2 operate mode command send failed: ") +
          error.what());
    } catch (...) {
      throw IrMelControlPathError(
          "IR MEL C2 operate mode command send failed: unknown error");
    }
  }();
  if (response.wait_for(timeout) != std::future_status::ready) {
    throw IrMelControlPathError("IR MEL C2 operate mode command timed out");
  }

  ams::iface::mel::ErrorOr<std::shared_ptr<ams::iface::irmel::MFA_Mode>>
      result = [&]() {
        try {
          return response.get();
        } catch (const std::exception &error) {
          throw IrMelControlPathError(
              std::string("IR MEL C2 operate mode command response failed: ") +
              error.what());
        } catch (...) {
          throw IrMelControlPathError(
              "IR MEL C2 operate mode command response failed: unknown error");
        }
      }();
  if (!result) {
    const ams::iface::mel::Error &error = result.getError();
    std::string detail = error.getDescription();
    if (detail.empty()) {
      detail =
          "error code " + std::to_string(static_cast<int>(error.getCode()));
    }
    throw IrMelCommandRejected("IR MEL C2 operate mode command rejected: " +
                               detail);
  }
  if (!result.get()) {
    throw IrMelControlPathError(
        "IR MEL C2 operate mode command returned null mode result");
  }
}

} // namespace irst