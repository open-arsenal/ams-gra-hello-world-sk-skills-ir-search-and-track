#pragma once

#include <chrono>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <nlohmann/json.hpp>

#include "AngleMapper.hpp"

namespace irst {

/// Configuration required to establish a UCI/OWP WebSocket connection to Sleet.
struct SleetClientConfig {
  /// WebSocket URI such as `ws://127.0.0.1:<port>` or
  /// `ws://127.0.0.1:<port>/<path>`.
  std::string uri;

  /// OWP service identifier sent in the `INIT` frame.
  std::string service_id;

  /// UCI schema version requested in the `INIT` frame.
  std::string schema_version;

  /// OWP protocol versions accepted by this client.
  std::vector<std::string> owp_versions;

  /// Subscription identifier used for the `PositionReport` subscription.
  std::string position_subscription_id;

  /// OWP topic used for `PositionReport` messages.
  std::string position_topic;

  /// OWP topic used when publishing `ObservationMeasurementReport` messages.
  std::string observation_topic;

  /// OWP topic used when publishing `ServiceStatus` messages.
  std::string service_status_topic;

  /// Timeout applied to each blocking C2 transport operation.
  std::chrono::steady_clock::duration operation_timeout{
      std::chrono::seconds{30}};
};

/// Abstract Data/C2 interface used by the IR search-and-track runtime.
class DataC2Client {
public:
  virtual ~DataC2Client() = default;

  /// Connects to Sleet, performs OWP initialization, and subscribes to
  /// `PositionReport` messages.
  virtual void connect_and_subscribe() = 0;

  /// Receives one server operation and returns true when the latest
  /// `PositionReport` cache changed.
  [[nodiscard]] virtual bool receive_once() = 0;

  /// Publishes a UCI `ObservationMeasurementReport` JSON message to Sleet.
  virtual void
  publish_observation_measurement_report(const nlohmann::json &report) = 0;

  /// Publishes a UCI `ServiceStatus` JSON message to Sleet.
  virtual void publish_service_status(const nlohmann::json &status) = 0;

  /// Returns the most recently received `PositionReport`, if one has been
  /// received.
  [[nodiscard]] virtual std::optional<nlohmann::json>
  latest_position_report() const = 0;

  /// Closes the WebSocket connection when it is open.
  virtual void close() = 0;
};

/// Parsed representation of an OWP server operation frame (`+OK`, `-ERR`,
/// `INFO`, or `MSG`).
struct ServerFrame {
  /// Server operation token (`+OK`, `-ERR`, `INFO`, or `MSG`).
  std::string op;
  /// First operation argument (error code, `INFO` JSON payload, or `MSG`
  /// subscription identifier).
  std::string first;
  /// Second operation argument (error details or `MSG` JSON payload).
  std::string second;
};

/// Parses and validates an OWP server frame string.
///
/// Throws `std::runtime_error` or `nlohmann::json::exception` when the frame
/// is empty, malformed, or uses an unsupported operation token.
[[nodiscard]] ServerFrame parse_server_frame(std::string_view frame);

/// Returns true when a string matches the OWP identifier grammar.
[[nodiscard]] bool is_owp_identifier(std::string_view value) noexcept;

/// Returns true when a string matches the RFC 4122 36-character hyphenated UUID
/// representation.
[[nodiscard]] bool is_valid_uuid(std::string_view uuid_str) noexcept;

/// Returns true when a string matches the UCI Zulu xs:dateTime format
/// (YYYY-MM-DDTHH:MM:SS[.s+]Z).
[[nodiscard]] bool is_valid_uci_timestamp(std::string_view timestamp) noexcept;

/// Normalizes and extracts validated SystemID and Position kinematics from a
/// PositionReport, discarding unconsumed subtrees and fields.
[[nodiscard]] nlohmann::json
normalize_position_report(const nlohmann::json &position_report);

/// Validates Sleet client settings without opening a network connection.
void validate_sleet_client_config(const SleetClientConfig &config);

/// Builds a minimal UCI `ObservationMeasurementReport` structure accepted by
/// the UCI v2.5 schema subset.
[[nodiscard]] nlohmann::json make_minimal_observation_measurement_report(
    std::string_view mission_uuid, std::string_view mission_label,
    std::string_view system_uuid, std::string_view report_uuid,
    std::string_view measurement_uuid, std::string_view timestamp,
    std::string_view schema_version);

/// Angle-only measurement payload included in an
/// `ObservationMeasurementReport`.
struct LosMeasurement {
  /// UCI UUID assigned to this measurement.
  std::string measurement_uuid;

  /// Sensor-relative line-of-sight angles in radians.
  LineOfSightAngles angles;
};

/// Wraps a boresight-relative azimuth into the UCI non-negative azimuth range.
[[nodiscard]] double wrap_uci_azimuth(double azimuth_rad);

/// Builds a UCI `ObservationMeasurementReport` with `LOS_AzEl` kinematics for
/// detected targets.
[[nodiscard]] nlohmann::json make_los_observation_measurement_report(
    std::string_view mission_uuid, std::string_view mission_label,
    std::string_view report_uuid, std::string_view timestamp,
    std::string_view schema_version, const nlohmann::json &position_report,
    const std::vector<LosMeasurement> &measurements);

/// Builds a UCI `ServiceStatus` message for the IRST service state.
[[nodiscard]] nlohmann::json make_service_status_report(
    std::string_view mission_uuid, std::string_view mission_label,
    std::string_view system_uuid, std::string_view service_uuid,
    std::string_view timestamp, std::string_view time_up,
    std::string_view schema_version, std::string_view service_state,
    std::string_view service_name);

/// Synchronous Boost.Beast implementation of the Sleet UCI/OWP Data/C2
/// interface.
class SleetClient final : public DataC2Client {
public:
  /// Constructs a Sleet client from the required connection settings.
  explicit SleetClient(SleetClientConfig config);
  ~SleetClient() override;

  SleetClient(const SleetClient &) = delete;
  SleetClient &operator=(const SleetClient &) = delete;
  SleetClient(SleetClient &&) = delete;
  SleetClient &operator=(SleetClient &&) = delete;

  void connect_and_subscribe() override;
  [[nodiscard]] bool receive_once() override;
  void
  publish_observation_measurement_report(const nlohmann::json &report) override;
  void publish_service_status(const nlohmann::json &status) override;
  [[nodiscard]] std::optional<nlohmann::json>
  latest_position_report() const override;
  void close() override;

private:
  struct Impl;

  SleetClientConfig config_;
  mutable std::mutex position_mutex_;
  mutable std::mutex receive_mutex_;
  mutable std::mutex publish_mutex_;
  std::optional<nlohmann::json> latest_position_report_;
  std::unique_ptr<Impl> impl_;
};

} // namespace irst
