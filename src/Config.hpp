#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>

#include "AngleMapper.hpp"
#include "C2Client.hpp"

namespace irst {

/// Sensor physical location offset from navigational center and installation
/// mount.
struct SensorLocationConfig {
  /// Forward offset from navigational center in meters.
  double offset_x = 0.0;
  /// Right offset from navigational center in meters.
  double offset_y = 0.0;
  /// Down offset from navigational center in meters.
  double offset_z = 0.0;
  /// Logical mounting location identifier.
  std::string location_id;
};

/// Configuration details required to attach the IR MEL channel.
struct IrMelChannelConfig {
  /// Identifier of the aperture configuration attached to the channel.
  std::string aperture_config_id;
  /// UCI UUID identifying the IR MEL channel (16 bytes).
  std::array<std::uint8_t, 16> channel_id{};
  /// UCI UUID identifying the host platform (16 bytes).
  std::array<std::uint8_t, 16> platform_id{};
  /// Physical sensor offset and mount location.
  SensorLocationConfig sensor_location;
};
/// Runtime configuration loaded from the JSON config file.
struct AppConfig {
  /// Horizontal field of view in degrees.
  double horizontal_fov_deg = 0.0;

  /// Vertical field of view in degrees.
  double vertical_fov_deg = 0.0;

  /// Path to the IR MEL registry JSON file.
  std::string ir_mel_registry_path;

  /// ID of the IR MEL to load from the registry.
  int ir_mel_id = 0;

  /// IR MEL channel configuration details.
  IrMelChannelConfig ir_mel_channel;

  /// Maximum bytes allocated for each registered IR MEL image buffer.
  std::size_t ir_mel_max_frame_bytes = 0;

  /// Number of local IR MEL image buffers to register before enabling the
  /// channel.
  std::size_t ir_mel_buffer_pool_count = 0;

  /// Sleet UCI/OWP connection settings.
  SleetClientConfig c2;

  /// Generated or overridden UCI SystemID UUID (16 bytes).
  std::array<std::uint8_t, 16> system_uuid{};

  /// Generated UCI ServiceID UUID (16 bytes).
  std::array<std::uint8_t, 16> service_uuid{};

  /// Generated UCI MissionID UUID (16 bytes).
  std::array<std::uint8_t, 16> mission_uuid{};

  /// UCI MissionID descriptive label.
  std::string mission_name;

  /// UCI ServiceStatus ServiceID descriptive label value.
  std::string service_name;

  /// Rate at which ServiceStatus messages are published.
  double status_report_rate_hz = 0.0;

  /// OWP topic used when publishing ServiceStatus messages.
  std::string service_status_topic;

  /// Converts degree-based configuration values to angle mapper radians.
  [[nodiscard]] AngleMapperConfig angle_mapper_config() const;
};

/// Parses command-line arguments and returns the required JSON config path.
///
/// Expected usage is `ir-search-and-track --config <path>`.
/// Throws std::invalid_argument when the command-line arguments are invalid.
[[nodiscard]] std::filesystem::path parse_config_path(int argc,
                                                      const char *const argv[]);

/// Loads and validates the runtime configuration from a JSON file.
///
/// Throws std::runtime_error when the file cannot be read or parsed, and
/// std::invalid_argument when required fields are missing or invalid.
[[nodiscard]] AppConfig load_config(const std::filesystem::path &path);

/// Parses and validates a runtime configuration JSON string.
///
/// Throws std::invalid_argument when the JSON is malformed or required fields
/// are missing or invalid.
[[nodiscard]] AppConfig parse_config_json(std::string_view json_text);

} // namespace irst
