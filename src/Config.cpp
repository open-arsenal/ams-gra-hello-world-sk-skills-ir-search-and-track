#include "Config.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <limits>
#include <numbers>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include <boost/uuid/name_generator_sha1.hpp>
#include <boost/uuid/string_generator.hpp>
#include <boost/uuid/uuid.hpp>
#include <boost/uuid/uuid_io.hpp>
#include <nlohmann/json.hpp>
#include <spdlog/spdlog.h>

namespace irst {
namespace {

constexpr double kMaxFovDeg = 360.0;

[[nodiscard]] double degrees_to_radians(double degrees) {
  return degrees * std::numbers::pi / 180.0;
}

void validate_fov(const char *field_name, double value) {
  if (!std::isfinite(value) || value <= 0.0 || value > kMaxFovDeg) {
    throw std::invalid_argument(std::string(field_name) +
                                " must be finite and satisfy 0 < fov <= 360.0");
  }
}

[[nodiscard]] double required_fov_degrees(const nlohmann::json &document,
                                          const char *field_name) {
  if (!document.contains(field_name)) {
    throw std::invalid_argument(std::string("missing required config field: ") +
                                field_name);
  }
  const double value = document.at(field_name).get<double>();
  validate_fov(field_name, value);
  return value;
}

[[nodiscard]] std::string required_string(const nlohmann::json &document,
                                          const char *field_name) {
  if (!document.contains(field_name)) {
    throw std::invalid_argument(std::string("missing required config field: ") +
                                field_name);
  }
  if (!document.at(field_name).is_string()) {
    throw std::invalid_argument(std::string(field_name) + " must be a string");
  }

  const std::string value = document.at(field_name).get<std::string>();
  if (value.empty()) {
    throw std::invalid_argument(std::string(field_name) + " is required");
  }
  return value;
}

[[nodiscard]] int required_integer(const nlohmann::json &document,
                                   const char *field_name) {
  if (!document.contains(field_name)) {
    throw std::invalid_argument(std::string("missing required config field: ") +
                                field_name);
  }
  if (!document.at(field_name).is_number_integer()) {
    throw std::invalid_argument(std::string(field_name) +
                                " must be an integer");
  }
  return document.at(field_name).get<int>();
}

[[nodiscard]] std::size_t required_positive_size(const nlohmann::json &document,
                                                 const char *field_name) {
  if (!document.contains(field_name)) {
    throw std::invalid_argument(std::string("missing required config field: ") +
                                field_name);
  }

  const nlohmann::json &value_json = document.at(field_name);
  std::uint64_t value = 0;
  if (value_json.is_number_unsigned()) {
    value = value_json.get<std::uint64_t>();
  } else if (value_json.is_number_integer()) {
    const std::int64_t signed_value = value_json.get<std::int64_t>();
    if (signed_value <= 0) {
      throw std::invalid_argument(std::string(field_name) +
                                  " must be greater than 0");
    }
    value = static_cast<std::uint64_t>(signed_value);
  } else {
    throw std::invalid_argument(std::string(field_name) +
                                " must be an integer");
  }

  if (value == 0U) {
    throw std::invalid_argument(std::string(field_name) +
                                " must be greater than 0");
  }
  if (value >
      static_cast<std::uint64_t>(std::numeric_limits<std::size_t>::max())) {
    throw std::invalid_argument(std::string(field_name) +
                                " exceeds supported size range");
  }
  return static_cast<std::size_t>(value);
}

[[nodiscard]] double required_double(const nlohmann::json &document,
                                     const char *field_name) {
  if (!document.contains(field_name)) {
    throw std::invalid_argument(std::string("missing required config field: ") +
                                field_name);
  }
  if (!document.at(field_name).is_number()) {
    throw std::invalid_argument(std::string(field_name) + " must be a number");
  }
  const double value = document.at(field_name).get<double>();
  if (!std::isfinite(value)) {
    throw std::invalid_argument(std::string(field_name) +
                                " must be a finite number");
  }
  return value;
}

[[nodiscard]] double required_positive_double(const nlohmann::json &document,
                                              const char *field_name) {
  const double value = required_double(document, field_name);
  if (value <= 0.0) {
    throw std::invalid_argument(std::string(field_name) +
                                " must be greater than 0.0");
  }
  return value;
}

[[nodiscard]] boost::uuids::uuid parse_uuid(std::string_view field_name,
                                            const std::string &value_str) {
  if (value_str.length() != 36 || value_str[8] != '-' || value_str[13] != '-' ||
      value_str[18] != '-' || value_str[23] != '-') {
    throw std::invalid_argument(
        std::string(field_name) +
        " must be a valid 36-character hyphenated UUID string");
  }

  try {
    boost::uuids::string_generator gen;
    return gen(value_str);
  } catch (const std::exception &e) {
    throw std::invalid_argument(std::string(field_name) +
                                " must be a valid UUID: " + e.what());
  }
}

[[nodiscard]] std::array<std::uint8_t, 16>
required_uuid(const nlohmann::json &document, const char *field_name) {
  const boost::uuids::uuid u =
      parse_uuid(field_name, required_string(document, field_name));
  std::array<std::uint8_t, 16> result{};
  std::copy(u.begin(), u.end(), result.begin());
  return result;
}

[[nodiscard]] SensorLocationConfig
required_sensor_location(const nlohmann::json &document,
                         const char *field_name) {
  if (!document.contains(field_name)) {
    throw std::invalid_argument(std::string("missing required config field: ") +
                                field_name);
  }
  const nlohmann::json &location_doc = document.at(field_name);
  if (!location_doc.is_object()) {
    throw std::invalid_argument(std::string(field_name) + " must be an object");
  }
  return SensorLocationConfig{
      .offset_x = required_double(location_doc, "offset_x"),
      .offset_y = required_double(location_doc, "offset_y"),
      .offset_z = required_double(location_doc, "offset_z"),
      .location_id = required_string(location_doc, "location_id"),
  };
}

[[nodiscard]] IrMelChannelConfig
required_ir_mel_channel(const nlohmann::json &document,
                        const char *field_name) {
  if (!document.contains(field_name)) {
    throw std::invalid_argument(std::string("missing required config field: ") +
                                field_name);
  }
  const nlohmann::json &channel_doc = document.at(field_name);
  if (!channel_doc.is_object()) {
    throw std::invalid_argument(std::string(field_name) + " must be an object");
  }
  return IrMelChannelConfig{
      .aperture_config_id = required_string(channel_doc, "aperture_config_id"),
      .channel_id = required_uuid(channel_doc, "channel_id"),
      .platform_id = required_uuid(channel_doc, "platform_id"),
      .sensor_location =
          required_sensor_location(channel_doc, "sensor_location"),
  };
}

[[nodiscard]] std::string
required_owp_identifier(const nlohmann::json &document,
                        const char *field_name) {
  const std::string value = required_string(document, field_name);
  if (!is_owp_identifier(value)) {
    throw std::invalid_argument(std::string(field_name) +
                                " must be a valid OWP identifier");
  }
  return value;
}

[[nodiscard]] bool is_visible_ascii(std::string_view value,
                                    std::size_t max_size) noexcept {
  return !value.empty() && value.size() <= max_size &&
         std::ranges::all_of(value, [](unsigned char ch) {
           return ch >= 0x20U && ch <= 0x7EU;
         });
}

void validate_visible_string_256(std::string_view field_name,
                                 std::string_view value) {
  if (!is_visible_ascii(value, 256U)) {
    throw std::invalid_argument(std::string(field_name) +
                                " must be 1 to 256 visible ASCII characters");
  }
}

[[nodiscard]] std::string
required_visible_string_32(const nlohmann::json &document,
                           const char *field_name) {
  const std::string value = required_string(document, field_name);
  if (!is_visible_ascii(value, 32U)) {
    throw std::invalid_argument(std::string(field_name) +
                                " must be 1 to 32 visible ASCII characters");
  }
  return value;
}

[[nodiscard]] std::vector<std::string>
required_string_array(const nlohmann::json &document, const char *field_name) {
  if (!document.contains(field_name)) {
    throw std::invalid_argument(std::string("missing required config field: ") +
                                field_name);
  }
  if (!document.at(field_name).is_array()) {
    throw std::invalid_argument(std::string(field_name) +
                                " must be an array of strings");
  }

  std::vector<std::string> values;
  for (const nlohmann::json &element : document.at(field_name)) {
    if (!element.is_string() || element.get<std::string>().empty()) {
      throw std::invalid_argument(std::string(field_name) +
                                  " must contain only non-empty strings");
    }
    values.push_back(element.get<std::string>());
  }
  if (values.empty()) {
    throw std::invalid_argument(std::string(field_name) +
                                " must contain at least one value");
  }
  return values;
}

[[nodiscard]] std::uint16_t parse_port_value(std::string_view name,
                                             std::string_view value) {
  if (value.empty() || !std::ranges::all_of(value, [](unsigned char ch) {
        return std::isdigit(ch) != 0;
      })) {
    throw std::invalid_argument(std::string(name) +
                                " must be a decimal TCP port");
  }

  unsigned long parsed = 0;
  for (const unsigned char ch : value) {
    parsed = (parsed * 10UL) + static_cast<unsigned long>(ch - '0');
    if (parsed > 65535UL) {
      throw std::invalid_argument(std::string(name) +
                                  " must satisfy 1 <= port <= 65535");
    }
  }
  if (parsed == 0UL) {
    throw std::invalid_argument(std::string(name) +
                                " must satisfy 1 <= port <= 65535");
  }
  return static_cast<std::uint16_t>(parsed);
}

[[nodiscard]] std::optional<std::string>
environment_override(const char *name) {
  const char *value = std::getenv(name);
  if (value == nullptr) {
    return std::nullopt;
  }
  if (value[0] == '\0') {
    throw std::invalid_argument(std::string(name) + " must not be empty");
  }
  return std::string(value);
}

[[nodiscard]] std::string replace_uri_port(const std::string &uri,
                                           std::uint16_t port) {
  constexpr std::string_view prefix = "ws://";
  if (!uri.starts_with(prefix)) {
    return uri;
  }

  const auto authority_begin = prefix.size();
  const auto path_begin = uri.find('/', authority_begin);
  const auto authority_end =
      path_begin == std::string::npos ? uri.size() : path_begin;
  const auto colon = uri.rfind(':', authority_end);
  if (colon == std::string::npos || colon < authority_begin) {
    throw std::invalid_argument(
        "uri must include a host and port before "
        "IR_SEARCH_SKILL_SLEET_BIND_PORT can override it");
  }

  return uri.substr(0U, colon + 1U) + std::to_string(port) +
         (path_begin == std::string::npos ? std::string{}
                                          : uri.substr(path_begin));
}

void apply_environment_overrides(SleetClientConfig &config) {
  if (const std::optional<std::string> port =
          environment_override("IR_SEARCH_SKILL_SLEET_BIND_PORT")) {
    config.uri = replace_uri_port(
        config.uri, parse_port_value("IR_SEARCH_SKILL_SLEET_BIND_PORT", *port));
  }
}

[[nodiscard]] SleetClientConfig
required_sleet_config(const nlohmann::json &document) {
  SleetClientConfig config{
      .uri = required_string(document, "owp_uri"),
      .service_id = required_owp_identifier(document, "owp_service_id"),
      .schema_version = required_string(document, "owp_schema_version"),
      .owp_versions = required_string_array(document, "owp_versions"),
      .position_subscription_id =
          required_owp_identifier(document, "position_subscription_id"),
      .position_topic = required_owp_identifier(document, "position_topic"),
      .observation_topic =
          required_owp_identifier(document, "observation_topic"),
      .service_status_topic =
          required_owp_identifier(document, "service_status_topic"),
  };
  apply_environment_overrides(config);
  validate_sleet_client_config(config);
  return config;
}

} // namespace

AngleMapperConfig AppConfig::angle_mapper_config() const {
  return AngleMapperConfig{
      .horizontal_fov_rad = degrees_to_radians(horizontal_fov_deg),
      .vertical_fov_rad = degrees_to_radians(vertical_fov_deg),
  };
}

std::filesystem::path parse_config_path(int argc, const char *const argv[]) {
  if (argc != 3 || std::string(argv[1]) != "--config" ||
      std::string(argv[2]).empty()) {
    throw std::invalid_argument("usage: ir-search-and-track --config <path>");
  }
  return std::filesystem::path(argv[2]);
}

AppConfig parse_config_json(std::string_view json_text) {
  try {
    const nlohmann::json document = nlohmann::json::parse(json_text);
    if (!document.is_object()) {
      throw std::invalid_argument("config root must be a JSON object");
    }

    // Resolve identity values. These fields are required in the config file;
    // environment overrides may replace only the documented fields.
    std::string namespace_uuid_str =
        required_string(document, "namespace_uuid");
    if (const std::optional<std::string> env_ns =
            environment_override("IR_SEARCH_SKILL_NAMESPACE_UUID")) {
      namespace_uuid_str = *env_ns;
    }
    const boost::uuids::uuid ns_uuid =
        parse_uuid("namespace_uuid", namespace_uuid_str);

    const std::string system_name = required_string(document, "system_name");

    std::string mission_name = required_string(document, "mission_name");
    if (const std::optional<std::string> env_mission =
            environment_override("IR_SEARCH_SKILL_MISSION_NAME")) {
      mission_name = *env_mission;
    }
    validate_visible_string_256("mission_name", mission_name);

    const std::string service_name =
        required_visible_string_32(document, "service_name");

    // Generate UUIDv5 identities.
    boost::uuids::name_generator_sha1 uuid_v5_gen(ns_uuid);
    const boost::uuids::uuid generated_system_uuid = uuid_v5_gen(system_name);
    const boost::uuids::uuid generated_service_uuid =
        uuid_v5_gen(system_name + ".service." + service_name);
    const boost::uuids::uuid mission_uuid = uuid_v5_gen(mission_name);

    std::array<std::uint8_t, 16> service_uuid_bytes{};
    std::copy(generated_service_uuid.begin(), generated_service_uuid.end(),
              service_uuid_bytes.begin());

    std::array<std::uint8_t, 16> system_uuid_bytes{};
    std::copy(generated_system_uuid.begin(), generated_system_uuid.end(),
              system_uuid_bytes.begin());
    boost::uuids::uuid resolved_system_uuid = generated_system_uuid;

    if (document.contains("system_uuid")) {
      system_uuid_bytes = required_uuid(document, "system_uuid");
      std::copy(system_uuid_bytes.begin(), system_uuid_bytes.end(),
                resolved_system_uuid.begin());
    }

    std::array<std::uint8_t, 16> mission_uuid_bytes{};
    std::copy(mission_uuid.begin(), mission_uuid.end(),
              mission_uuid_bytes.begin());

    spdlog::info("Resolved MissionID: {} ({})", to_string(mission_uuid),
                 mission_name);
    spdlog::info("Resolved SystemID: {}", to_string(resolved_system_uuid));
    spdlog::info("Resolved ServiceID: {}", to_string(generated_service_uuid));

    SleetClientConfig c2_config = required_sleet_config(document);

    return AppConfig{
        .horizontal_fov_deg =
            required_fov_degrees(document, "horizontal_fov_deg"),
        .vertical_fov_deg = required_fov_degrees(document, "vertical_fov_deg"),
        .ir_mel_registry_path =
            required_string(document, "ir_mel_registry_path"),
        .ir_mel_id = required_integer(document, "ir_mel_id"),
        .ir_mel_channel = required_ir_mel_channel(document, "ir_mel_channel"),
        .ir_mel_max_frame_bytes =
            required_positive_size(document, "ir_mel_max_frame_bytes"),
        .ir_mel_buffer_pool_count =
            required_positive_size(document, "ir_mel_buffer_pool_count"),
        .c2 = c2_config,
        .system_uuid = system_uuid_bytes,
        .service_uuid = service_uuid_bytes,
        .mission_uuid = mission_uuid_bytes,
        .mission_name = mission_name,
        .service_name = service_name,
        .status_report_rate_hz =
            required_positive_double(document, "status_report_rate_hz"),
        .service_status_topic = c2_config.service_status_topic,
    };
  } catch (const nlohmann::json::exception &error) {
    throw std::invalid_argument("failed to parse config file: " +
                                std::string(error.what()));
  }
}

AppConfig load_config(const std::filesystem::path &path) {
  std::ifstream input(path);
  if (!input) {
    throw std::runtime_error("failed to open config file: " + path.string());
  }

  const std::string contents((std::istreambuf_iterator<char>(input)),
                             std::istreambuf_iterator<char>());
  return parse_config_json(contents);
}

} // namespace irst
