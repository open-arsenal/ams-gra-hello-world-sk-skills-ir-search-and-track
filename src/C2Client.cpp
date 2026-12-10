#include "C2Client.hpp"
#include "RuntimeControl.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <stdexcept>
#include <utility>

#include <boost/asio/ip/address_v4.hpp>
#include <boost/asio/ip/tcp.hpp>
#include <boost/asio/steady_timer.hpp>
#include <boost/beast/core.hpp>
#include <boost/beast/core/tcp_stream.hpp>
#include <boost/beast/http.hpp>
#include <boost/beast/websocket.hpp>
#include <boost/system/error_code.hpp>

#include <spdlog/spdlog.h>

namespace irst {
namespace {

namespace beast = boost::beast;
namespace http = beast::http;
namespace net = boost::asio;
namespace websocket = beast::websocket;
using tcp = boost::asio::ip::tcp;
using WebSocketStream = websocket::stream<beast::tcp_stream>;

constexpr std::string_view kOwpSubprotocol = "owp";
constexpr std::string_view kPositionMessageName = "PositionReport";
constexpr std::string_view kObservationMessageName =
    "ObservationMeasurementReport";
constexpr std::string_view kServiceStatusMessageName = "ServiceStatus";

struct ParsedUri {
  boost::asio::ip::address_v4 address;
  std::uint16_t port = 0;
  std::string target;
};

[[nodiscard]] bool is_delim(char value) noexcept {
  return value == ' ' || value == '\t';
}

[[nodiscard]] bool is_ascii_alnum(unsigned char value) noexcept {
  return (value >= 'A' && value <= 'Z') || (value >= 'a' && value <= 'z') ||
         (value >= '0' && value <= '9');
}

[[nodiscard]] bool is_ascii_digit(unsigned char value) noexcept {
  return value >= '0' && value <= '9';
}

[[nodiscard]] std::uint16_t parse_uri_port(std::string_view port) {
  if (!std::ranges::all_of(port, is_ascii_digit)) {
    throw std::invalid_argument("Sleet URI port must be a decimal integer");
  }

  std::uint32_t value = 0;
  for (const unsigned char ch : port) {
    value = (value * 10U) + static_cast<std::uint32_t>(ch - '0');
    if (value > 65'535U) {
      throw std::invalid_argument(
          "Sleet URI port must satisfy 1 <= port <= 65535");
    }
  }
  if (value == 0U) {
    throw std::invalid_argument(
        "Sleet URI port must satisfy 1 <= port <= 65535");
  }
  return static_cast<std::uint16_t>(value);
}

[[nodiscard]] std::pair<std::string_view, std::string_view>
split_first_token(std::string_view input) {
  const auto begin = std::ranges::find_if_not(input, is_delim);
  if (begin == input.end()) {
    return {std::string_view{}, std::string_view{}};
  }

  const auto token_end = std::find_if(begin, input.end(), is_delim);
  const auto rest_begin = std::find_if_not(token_end, input.end(), is_delim);
  const auto token_offset = static_cast<std::size_t>(begin - input.begin());
  const auto token_size = static_cast<std::size_t>(token_end - begin);
  const auto rest_offset = static_cast<std::size_t>(rest_begin - input.begin());
  return {input.substr(token_offset, token_size), input.substr(rest_offset)};
}

[[nodiscard]] ParsedUri parse_ws_uri(const std::string &uri) {
  constexpr std::string_view scheme = "ws://";
  if (!uri.starts_with(scheme)) {
    throw std::invalid_argument("Sleet URI must use the ws:// scheme");
  }

  const auto authority_begin = scheme.size();
  const auto path_begin = uri.find('/', authority_begin);
  const auto authority =
      uri.substr(authority_begin, path_begin == std::string::npos
                                      ? std::string::npos
                                      : path_begin - authority_begin);
  const auto colon = authority.rfind(':');
  if (authority.empty() || colon == std::string::npos || colon == 0U ||
      colon + 1U == authority.size()) {
    throw std::invalid_argument("Sleet URI must include a host and port, such "
                                "as ws://127.0.0.1:<port>");
  }
  const std::string host = authority.substr(0U, colon);
  boost::system::error_code error;
  const auto address = boost::asio::ip::make_address_v4(host, error);
  if (error) {
    throw std::invalid_argument("Sleet URI host must be an IPv4 address");
  }

  return ParsedUri{
      .address = address,
      .port = parse_uri_port(authority.substr(colon + 1U)),
      .target = path_begin == std::string::npos ? "/" : uri.substr(path_begin),
  };
}

void ensure_ok_frame(const std::string &frame) {
  const auto parsed = parse_server_frame(frame);
  if (parsed.op == "+OK") {
    return;
  }
  if (parsed.op == "-ERR") {
    throw std::runtime_error("OWP server returned " + parsed.first + ": " +
                             parsed.second);
  }
  throw std::runtime_error("expected +OK, received " + parsed.op);
}

void ensure_observation_report_root(const nlohmann::json &report) {
  if (!report.is_object() || report.size() != 1U ||
      !report.contains(std::string{kObservationMessageName})) {
    throw std::invalid_argument(
        "payload root must be ObservationMeasurementReport");
  }
}

void ensure_service_status_root(const nlohmann::json &status) {
  if (!status.is_object() || status.size() != 1U ||
      !status.contains(std::string{kServiceStatusMessageName})) {
    throw std::invalid_argument("payload root must be ServiceStatus");
  }
}

[[nodiscard]] bool is_visible_ascii(std::string_view value,
                                    std::size_t max_size) noexcept {
  return !value.empty() && value.size() <= max_size &&
         std::ranges::all_of(value, [](unsigned char ch) {
           return ch >= 0x20U && ch <= 0x7EU;
         });
}

[[nodiscard]] bool is_visible_string_32(std::string_view value) noexcept {
  return is_visible_ascii(value, 32U);
}

[[nodiscard]] bool is_visible_string_256(std::string_view value) noexcept {
  return is_visible_ascii(value, 256U);
}

[[nodiscard]] bool is_supported_service_state(std::string_view value) noexcept {
  return value == "INITIALIZATION" || value == "OPERATE" || value == "DEGRADED";
}

[[nodiscard]] std::string_view
service_state_from_service_state(std::string_view service_state) noexcept {
  if (service_state == "INITIALIZATION") {
    return "INITIALIZING";
  }
  if (service_state == "OPERATE") {
    return "NORMAL";
  }
  return "DEGRADED";
}

[[nodiscard]] const nlohmann::json &
required_object(const nlohmann::json &object, const char *field_name) {
  if (!object.contains(field_name) || !object.at(field_name).is_object()) {
    throw std::runtime_error(std::string("missing required object field: ") +
                             field_name);
  }
  return object.at(field_name);
}

[[nodiscard]] const nlohmann::json &
required_position_report_data(const nlohmann::json &position_report) {
  const nlohmann::json &root =
      required_object(position_report, "PositionReport");
  return required_object(root, "MessageData");
}

[[nodiscard]] double required_angle(const nlohmann::json &object,
                                    const char *field_name, double minimum,
                                    double maximum) {
  if (!object.contains(field_name) || !object.at(field_name).is_number()) {
    throw std::runtime_error(
        std::string("PositionReport InertialState.Position.") + field_name +
        " must be a numeric angle");
  }

  const double value = object.at(field_name).get<double>();
  if (!std::isfinite(value) || value < minimum || value > maximum) {
    throw std::runtime_error(
        std::string("PositionReport InertialState.Position.") + field_name +
        " is outside the UCI angle range");
  }
  return value;
}

[[nodiscard]] std::string required_timestamp(const nlohmann::json &object) {
  if (!object.contains("Timestamp") || !object.at("Timestamp").is_string()) {
    throw std::runtime_error("PositionReport InertialState.Position.Timestamp "
                             "must be a string");
  }
  const std::string timestamp = object.at("Timestamp").get<std::string>();
  if (timestamp.empty()) {
    throw std::runtime_error("PositionReport InertialState.Position.Timestamp "
                             "must be a non-empty string");
  }
  if (!is_valid_uci_timestamp(timestamp)) {
    throw std::runtime_error("PositionReport InertialState.Position.Timestamp "
                             "must be a valid ISO-8601 UTC Zulu timestamp");
  }
  return timestamp;
}

[[nodiscard]] nlohmann::json
required_system_id(const nlohmann::json &message_data) {
  const nlohmann::json &system_id = required_object(message_data, "SystemID");
  if (!system_id.contains("UUID") || !system_id.at("UUID").is_string()) {
    throw std::runtime_error("PositionReport MessageData.SystemID.UUID "
                             "must be a string");
  }
  const std::string uuid_str = system_id.at("UUID").get<std::string>();
  if (!is_valid_uuid(uuid_str)) {
    throw std::runtime_error("PositionReport MessageData.SystemID.UUID "
                             "must be a valid 36-character hyphenated UUID");
  }

  nlohmann::json sanitized{{"UUID", uuid_str}};
  if (system_id.contains("DescriptiveLabel") &&
      system_id.at("DescriptiveLabel").is_string()) {
    sanitized["DescriptiveLabel"] =
        system_id.at("DescriptiveLabel").get<std::string>();
  }
  return sanitized;
}

[[nodiscard]] nlohmann::json
required_position(const nlohmann::json &position_report_data) {
  const nlohmann::json &inertial_state =
      required_object(position_report_data, "InertialState");
  const nlohmann::json &position = required_object(inertial_state, "Position");

  nlohmann::json fixed_point{
      {"Latitude", required_angle(position, "Latitude", -std::numbers::pi / 2.0,
                                  std::numbers::pi / 2.0)},
      {"Longitude", required_angle(position, "Longitude", -std::numbers::pi,
                                   std::numbers::pi)},
      {"Timestamp", required_timestamp(position)}};
  if (position.contains("Altitude")) {
    if (!position.at("Altitude").is_number()) {
      throw std::runtime_error("PositionReport InertialState.Position.Altitude "
                               "must be numeric when present");
    }
    const double altitude = position.at("Altitude").get<double>();
    if (!std::isfinite(altitude)) {
      throw std::runtime_error("PositionReport InertialState.Position.Altitude "
                               "must be finite when present");
    }
    fixed_point["Altitude"] = altitude;
  }
  if (position.contains("AltitudeReference")) {
    if (!position.at("AltitudeReference").is_string() ||
        position.at("AltitudeReference").get<std::string>().empty()) {
      throw std::runtime_error(
          "PositionReport InertialState.Position.AltitudeReference must be a "
          "non-empty string when present");
    }
    fixed_point["AltitudeReference"] =
        position.at("AltitudeReference").get<std::string>();
  }
  return fixed_point;
}

[[nodiscard]] nlohmann::json
make_reference_kinematics(const nlohmann::json &position) {
  nlohmann::json fixed_point = position;
  fixed_point.erase("Timestamp");

  return nlohmann::json{{"Kinematics",
                         {{"Timestamp", position.at("Timestamp")},
                          {"PlatformKinematics",
                           {{"Position", {{"FixedPoint", fixed_point}}}}}}}};
}

[[nodiscard]] nlohmann::json
make_los_measurement(std::string_view timestamp,
                     const nlohmann::json &reference_kinematics,
                     const LosMeasurement &measurement) {
  nlohmann::json los_az_el;
  los_az_el["Timestamp"] = timestamp;
  los_az_el["Reference"] = "BODY";
  los_az_el["MeasurementType"] =
      nlohmann::json::array({"AZIMUTH", "ELEVATION"});
  los_az_el["Measurement"]["LineOfSight"]["Azimuth"] =
      wrap_uci_azimuth(measurement.angles.azimuth_rad);
  los_az_el["Measurement"]["LineOfSight"]["Elevation"] =
      measurement.angles.elevation_rad;

  nlohmann::json output;
  output["MeasurementID"] = {{"UUID", measurement.measurement_uuid}};
  output["IndependentMeasurement"] = true;
  output["UncorrelatedMeasurement"] = "";
  output["Timestamp"] = timestamp;
  output["MeasurementKinematics"]["LOS_AzEl"] = std::move(los_az_el);
  output["ReferenceKinematics"] = reference_kinematics;
  return output;
}

} // namespace

struct SleetClient::Impl {
  net::io_context receive_ioc;
  WebSocketStream receive_ws;
  bool receive_connected = false;

  net::io_context publish_ioc;
  WebSocketStream publish_ws;
  bool publish_connected = false;

  std::uint64_t total_position_reports = 0;
  std::chrono::steady_clock::time_point last_position_log =
      std::chrono::steady_clock::now();

  Impl()
      : receive_ioc(1), receive_ws(receive_ioc), publish_ioc(1),
        publish_ws(publish_ioc) {}
};

void throw_transport_error(const boost::system::error_code &error,
                           std::string_view operation) {
  if (!error) {
    return;
  }
  if (error == beast::error::timeout) {
    throw std::runtime_error(std::string(operation) + " timed out");
  }
  throw std::runtime_error(std::string(operation) +
                           " failed: " + error.message());
}

template <typename StartOperation>
void run_timed_operation(net::io_context &ioc, WebSocketStream &ws,
                         const std::chrono::steady_clock::duration timeout,
                         std::string_view operation,
                         StartOperation start_operation) {
  ioc.restart();
  bool completed = false;
  bool timed_out = false;
  boost::system::error_code operation_error;
  net::steady_timer timer{ioc};

  timer.expires_after(timeout);
  timer.async_wait([&](const boost::system::error_code &timer_error) {
    if (!timer_error && !completed) {
      timed_out = true;
      beast::get_lowest_layer(ws).cancel();
      beast::get_lowest_layer(ws).close();
    }
  });

  auto complete = [&](const boost::system::error_code &error) {
    operation_error = error;
    completed = true;
    timer.cancel();
  };
  start_operation(complete);
  bool shutdown_cancelled = false;
  while (!completed) {
    if (!shutdown_cancelled && irst::shutdown_requested()) {
      shutdown_cancelled = true;
      boost::system::error_code ignored;
      beast::get_lowest_layer(ws).socket().cancel(ignored);
      beast::get_lowest_layer(ws).close();
    }
    if (ioc.run_one_for(std::chrono::milliseconds{100}) == 0U && !completed &&
        ioc.stopped()) {
      ioc.restart();
    }
  }

  timer.cancel();
  static_cast<void>(ioc.poll());

  if (timed_out) {
    throw std::runtime_error(std::string(operation) + " timed out");
  }
  throw_transport_error(operation_error, operation);
}

std::string read_text_frame(net::io_context &ioc, WebSocketStream &ws,
                            const std::chrono::steady_clock::duration timeout) {
  beast::flat_buffer buffer;
  run_timed_operation(ioc, ws, timeout, "OWP read", [&](auto complete) {
    ws.async_read(buffer,
                  [complete](const boost::system::error_code &read_error,
                             std::size_t) { complete(read_error); });
  });
  if (!ws.got_text()) {
    throw std::runtime_error("received non-text WebSocket frame from Sleet");
  }
  return beast::buffers_to_string(buffer.data());
}

void write_text_frame(net::io_context &ioc, WebSocketStream &ws,
                      const std::string &frame,
                      const std::chrono::steady_clock::duration timeout) {
  ws.text(true);
  run_timed_operation(ioc, ws, timeout, "OWP write", [&](auto complete) {
    ws.async_write(net::buffer(frame),
                   [complete](const boost::system::error_code &write_error,
                              std::size_t) { complete(write_error); });
  });
}

void open_websocket(net::io_context &ioc, WebSocketStream &ws,
                    const ParsedUri &uri,
                    const std::chrono::steady_clock::duration timeout) {
  const tcp::endpoint endpoint{uri.address, uri.port};
  run_timed_operation(
      ioc, ws, timeout, "Sleet TCP connect", [&](auto complete) {
        beast::get_lowest_layer(ws).async_connect(
            endpoint,
            [complete](const boost::system::error_code &connect_error) {
              complete(connect_error);
            });
      });

  websocket::stream_base::timeout timeout_options;
  timeout_options.handshake_timeout = timeout;
  timeout_options.idle_timeout = timeout;
  timeout_options.keep_alive_pings = false;
  ws.set_option(timeout_options);

  const auto host_header =
      uri.address.to_string() + ':' + std::to_string(uri.port);
  ws.set_option(
      websocket::stream_base::decorator([](websocket::request_type &request) {
        request.set(http::field::user_agent, "ir-search-and-track");
        request.set(http::field::sec_websocket_protocol,
                    std::string{kOwpSubprotocol});
      }));

  websocket::response_type response;
  run_timed_operation(
      ioc, ws, timeout, "Sleet WebSocket handshake", [&](auto complete) {
        ws.async_handshake(
            response, host_header, uri.target,
            [complete](const boost::system::error_code &handshake_error) {
              complete(handshake_error);
            });
      });
  const auto subprotocol = response[http::field::sec_websocket_protocol];
  if (subprotocol != kOwpSubprotocol) {
    throw std::runtime_error(
        "Sleet did not select the owp WebSocket subprotocol");
  }
}

void initialize_owp_session(net::io_context &ioc, WebSocketStream &ws,
                            const SleetClientConfig &config) {
  const auto init_payload = nlohmann::json{{"versions", config.owp_versions},
                                           {"schema", config.schema_version},
                                           {"verbose", true},
                                           {"service_id", config.service_id}};
  write_text_frame(ioc, ws, "INIT " + init_payload.dump(),
                   config.operation_timeout);
  ensure_ok_frame(read_text_frame(ioc, ws, config.operation_timeout));

  const auto info =
      parse_server_frame(read_text_frame(ioc, ws, config.operation_timeout));
  if (info.op != "INFO") {
    throw std::runtime_error("expected INFO after INIT acknowledgment");
  }
}

void request_websocket_interrupt(net::io_context &ioc,
                                 WebSocketStream &ws) noexcept {
  try {
    net::post(ioc, [&ws]() {
      beast::get_lowest_layer(ws).cancel();
      beast::get_lowest_layer(ws).close();
    });
  } catch (...) {
  }
}

void close_websocket(
    net::io_context &ioc, WebSocketStream &ws, bool &connected,
    const std::chrono::steady_clock::duration timeout) noexcept {
  if (!connected) {
    return;
  }

  static_cast<void>(ioc);
  static_cast<void>(timeout);
  beast::get_lowest_layer(ws).close();
  connected = false;
}

ServerFrame parse_server_frame(std::string_view frame) {
  const auto [op, rest] = split_first_token(frame);
  if (op.empty()) {
    throw std::runtime_error("empty OWP server frame");
  }

  if (op == "+OK") {
    if (!rest.empty()) {
      throw std::runtime_error("+OK frame contains unexpected fields");
    }
    return {.op = std::string{op}, .first = {}, .second = {}};
  }

  if (op == "-ERR") {
    const auto [error, details] = split_first_token(rest);
    if (error.empty()) {
      throw std::runtime_error("-ERR frame is missing an error code");
    }
    return {.op = std::string{op},
            .first = std::string{error},
            .second = std::string{details}};
  }

  if (op == "INFO") {
    if (rest.empty()) {
      throw std::runtime_error("INFO frame is missing a payload");
    }
    const nlohmann::json payload = nlohmann::json::parse(rest);
    static_cast<void>(payload);
    return {.op = std::string{op}, .first = std::string{rest}, .second = {}};
  }

  if (op == "MSG") {
    const auto [sid, payload] = split_first_token(rest);
    if (!is_owp_identifier(sid)) {
      throw std::runtime_error("MSG frame contains an invalid subscription id");
    }
    if (payload.empty()) {
      throw std::runtime_error("MSG frame is missing a payload");
    }
    return {.op = std::string{op},
            .first = std::string{sid},
            .second = std::string{payload}};
  }

  throw std::runtime_error("unknown OWP server frame: " + std::string{op});
}

bool is_owp_identifier(std::string_view value) noexcept {
  return !value.empty() && std::ranges::all_of(value, [](unsigned char ch) {
    return is_ascii_alnum(ch) || ch == '_' || ch == '-' || ch == '.';
  });
}

bool is_valid_uuid(std::string_view uuid_str) noexcept {
  if (uuid_str.length() != 36) {
    return false;
  }
  for (std::size_t i = 0; i < 36; ++i) {
    if (i == 8 || i == 13 || i == 18 || i == 23) {
      if (uuid_str[i] != '-') {
        return false;
      }
    } else {
      const char c = uuid_str[i];
      const bool is_hex = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') ||
                          (c >= 'A' && c <= 'F');
      if (!is_hex) {
        return false;
      }
    }
  }
  return true;
}

bool is_valid_uci_timestamp(std::string_view ts) noexcept {
  if (ts.length() < 20 || ts.back() != 'Z') {
    return false;
  }
  if (ts[4] != '-' || ts[7] != '-' || ts[10] != 'T' || ts[13] != ':' ||
      ts[16] != ':') {
    return false;
  }
  auto is_digit = [](char c) noexcept { return c >= '0' && c <= '9'; };
  for (std::size_t i = 0; i < 4; ++i) {
    if (!is_digit(ts[i])) {
      return false;
    }
  }
  if (!is_digit(ts[5]) || !is_digit(ts[6])) {
    return false;
  }
  const int month = (ts[5] - '0') * 10 + (ts[6] - '0');
  if (month < 1 || month > 12) {
    return false;
  }
  if (!is_digit(ts[8]) || !is_digit(ts[9])) {
    return false;
  }
  const int day = (ts[8] - '0') * 10 + (ts[9] - '0');
  if (day < 1 || day > 31) {
    return false;
  }
  if (!is_digit(ts[11]) || !is_digit(ts[12])) {
    return false;
  }
  const int hour = (ts[11] - '0') * 10 + (ts[12] - '0');
  if (hour < 0 || hour > 23) {
    return false;
  }
  if (!is_digit(ts[14]) || !is_digit(ts[15])) {
    return false;
  }
  const int minute = (ts[14] - '0') * 10 + (ts[15] - '0');
  if (minute < 0 || minute > 59) {
    return false;
  }
  if (!is_digit(ts[17]) || !is_digit(ts[18])) {
    return false;
  }
  const int second = (ts[17] - '0') * 10 + (ts[18] - '0');
  if (second < 0 || second > 60) {
    return false;
  }
  if (ts.length() > 20) {
    if (ts[19] != '.') {
      return false;
    }
    if (ts.length() == 21) {
      return false;
    }
    for (std::size_t i = 20; i < ts.length() - 1; ++i) {
      if (!is_digit(ts[i])) {
        return false;
      }
    }
  }
  return true;
}

nlohmann::json
normalize_position_report(const nlohmann::json &position_report) {
  const nlohmann::json &message_data =
      required_position_report_data(position_report);
  const nlohmann::json system_id = required_system_id(message_data);
  const nlohmann::json position = required_position(message_data);

  return nlohmann::json{{"PositionReport",
                         {{"MessageData",
                           {{"SystemID", system_id},
                            {"InertialState", {{"Position", position}}}}}}}};
}

void validate_sleet_client_config(const SleetClientConfig &config) {
  if (config.uri.empty()) {
    throw std::invalid_argument("Sleet URI is required");
  }
  static_cast<void>(parse_ws_uri(config.uri));
  if (!is_owp_identifier(config.service_id)) {
    throw std::invalid_argument("service_id is not a valid OWP identifier");
  }
  if (config.schema_version.empty()) {
    throw std::invalid_argument("schema_version is required");
  }
  if (config.owp_versions.empty()) {
    throw std::invalid_argument("at least one OWP version is required");
  }
  if (std::ranges::any_of(config.owp_versions, [](const std::string &version) {
        return version.empty();
      })) {
    throw std::invalid_argument("OWP versions must be non-empty");
  }
  if (!is_owp_identifier(config.position_subscription_id)) {
    throw std::invalid_argument(
        "position_subscription_id is not a valid OWP identifier");
  }
  if (!is_owp_identifier(config.position_topic)) {
    throw std::invalid_argument("position_topic is not a valid OWP identifier");
  }
  if (!is_owp_identifier(config.observation_topic)) {
    throw std::invalid_argument(
        "observation_topic is not a valid OWP identifier");
  }
  if (!is_owp_identifier(config.service_status_topic)) {
    throw std::invalid_argument(
        "service_status_topic is not a valid OWP identifier");
  }
  if (config.operation_timeout <= std::chrono::steady_clock::duration::zero()) {
    throw std::invalid_argument("operation_timeout must be positive");
  }
}

nlohmann::json make_minimal_observation_measurement_report(
    std::string_view mission_uuid, std::string_view mission_label,
    std::string_view system_uuid, std::string_view report_uuid,
    std::string_view measurement_uuid, std::string_view timestamp,
    std::string_view schema_version) {
  return nlohmann::json{
      {"ObservationMeasurementReport",
       {{"SecurityInformation",
         {{"Classification", "U"},
          {"OwnerProducer",
           nlohmann::json::array({{{"GovernmentIdentifier", "USA"}}})}}},
        {"MessageHeader",
         {{"MissionID",
           {{"UUID", mission_uuid}, {"DescriptiveLabel", mission_label}}},
          {"SystemID", {{"UUID", system_uuid}}},
          {"Timestamp", timestamp},
          {"SchemaVersion", schema_version},
          {"Mode", "LIVE"}}},
        {"MessageData",
         {{"ObservationMeasurementReportID", {{"UUID", report_uuid}}},
          {"ObservationMeasurement",
           nlohmann::json::array(
               {{{"Measurements",
                  nlohmann::json::array(
                      {{{"MeasurementID", {{"UUID", measurement_uuid}}},
                        {"IndependentMeasurement", true},
                        {"Timestamp", timestamp}}})}}})}}}}}};
}

double wrap_uci_azimuth(double azimuth_rad) {
  if (!std::isfinite(azimuth_rad)) {
    throw std::invalid_argument("azimuth must be finite");
  }

  const double two_pi = 2.0 * std::numbers::pi;
  double wrapped = std::fmod(azimuth_rad, two_pi);
  if (wrapped < 0.0) {
    wrapped += two_pi;
  }
  return wrapped;
}

nlohmann::json make_los_observation_measurement_report(
    std::string_view mission_uuid, std::string_view mission_label,
    std::string_view report_uuid, std::string_view timestamp,
    std::string_view schema_version, const nlohmann::json &position_report,
    const std::vector<LosMeasurement> &measurements) {
  if (mission_uuid.empty()) {
    throw std::invalid_argument("mission_uuid is required");
  }
  if (!is_visible_string_256(mission_label)) {
    throw std::invalid_argument(
        "mission_label must be 1 to 256 visible ASCII characters");
  }
  if (report_uuid.empty()) {
    throw std::invalid_argument("report_uuid is required");
  }
  if (timestamp.empty()) {
    throw std::invalid_argument("timestamp is required");
  }
  if (schema_version.empty()) {
    throw std::invalid_argument("schema_version is required");
  }
  if (measurements.empty()) {
    throw std::invalid_argument("at least one LOS measurement is required");
  }

  const nlohmann::json &message_data =
      required_position_report_data(position_report);
  const nlohmann::json system_id = required_system_id(message_data);
  const nlohmann::json position = required_position(message_data);
  const nlohmann::json reference_kinematics =
      make_reference_kinematics(position);

  nlohmann::json measurement_array = nlohmann::json::array();
  for (const LosMeasurement &measurement : measurements) {
    if (measurement.measurement_uuid.empty()) {
      throw std::invalid_argument("measurement_uuid is required");
    }
    if (!std::isfinite(measurement.angles.elevation_rad)) {
      throw std::invalid_argument("elevation must be finite");
    }
    measurement_array.push_back(
        make_los_measurement(timestamp, reference_kinematics, measurement));
  }

  return nlohmann::json{
      {"ObservationMeasurementReport",
       {{"SecurityInformation",
         {{"Classification", "U"},
          {"OwnerProducer",
           nlohmann::json::array({{{"GovernmentIdentifier", "USA"}}})}}},
        {"MessageHeader",
         {{"MissionID",
           {{"UUID", mission_uuid}, {"DescriptiveLabel", mission_label}}},
          {"SystemID", system_id},
          {"Timestamp", timestamp},
          {"SchemaVersion", schema_version},
          {"Mode", "LIVE"}}},
        {"MessageData",
         {{"ObservationMeasurementReportID", {{"UUID", report_uuid}}},
          {"ObservationMeasurement",
           nlohmann::json::array({{{"Measurements", measurement_array}}})}}}}}};
}

nlohmann::json make_service_status_report(
    std::string_view mission_uuid, std::string_view mission_label,
    std::string_view system_uuid, std::string_view service_uuid,
    std::string_view timestamp, std::string_view time_up,
    std::string_view schema_version, std::string_view service_state,
    std::string_view service_name) {
  if (mission_uuid.empty()) {
    throw std::invalid_argument("mission_uuid is required");
  }
  if (!is_visible_string_256(mission_label)) {
    throw std::invalid_argument(
        "mission_label must be 1 to 256 visible ASCII characters");
  }
  if (system_uuid.empty()) {
    throw std::invalid_argument("system_uuid is required");
  }
  if (service_uuid.empty()) {
    throw std::invalid_argument("service_uuid is required");
  }
  if (timestamp.empty()) {
    throw std::invalid_argument("timestamp is required");
  }
  if (time_up.empty()) {
    throw std::invalid_argument("time_up is required");
  }
  if (schema_version.empty()) {
    throw std::invalid_argument("schema_version is required");
  }
  if (!is_supported_service_state(service_state)) {
    throw std::invalid_argument(
        "service_state must be INITIALIZATION, OPERATE, or DEGRADED");
  }
  if (!is_visible_string_32(service_name)) {
    throw std::invalid_argument(
        "service_name must be 1 to 32 visible ASCII characters");
  }

  return nlohmann::json{
      {"ServiceStatus",
       {{"SecurityInformation",
         {{"Classification", "U"},
          {"OwnerProducer",
           nlohmann::json::array({{{"GovernmentIdentifier", "USA"}}})}}},
        {"MessageHeader",
         {{"MissionID",
           {{"UUID", mission_uuid}, {"DescriptiveLabel", mission_label}}},
          {"SystemID", {{"UUID", system_uuid}}},
          {"ServiceID",
           {{"UUID", service_uuid}, {"DescriptiveLabel", service_name}}},
          {"Timestamp", timestamp},
          {"SchemaVersion", schema_version},
          {"Mode", "LIVE"}}},
        {"MessageData",
         {{"ServiceID",
           {{"UUID", service_uuid}, {"DescriptiveLabel", service_name}}},
          {"TimeUp", time_up},
          {"ServiceState",
           service_state_from_service_state(service_state)}}}}}};
}

SleetClient::SleetClient(SleetClientConfig config)
    : config_(std::move(config)), impl_(std::make_unique<Impl>()) {
  validate_sleet_client_config(config_);
}

SleetClient::~SleetClient() { close(); }

void SleetClient::connect_and_subscribe() {
  std::scoped_lock lock{receive_mutex_, publish_mutex_};
  if (impl_->receive_connected || impl_->publish_connected) {
    throw std::runtime_error("Sleet client is already connected");
  }

  const auto uri = parse_ws_uri(config_.uri);
  try {
    open_websocket(impl_->receive_ioc, impl_->receive_ws, uri,
                   config_.operation_timeout);
    impl_->receive_connected = true;
    initialize_owp_session(impl_->receive_ioc, impl_->receive_ws, config_);

    const auto sub_frame = "SUB " + config_.position_subscription_id + " " +
                           std::string{kPositionMessageName} + " " +
                           config_.position_topic;
    write_text_frame(impl_->receive_ioc, impl_->receive_ws, sub_frame,
                     config_.operation_timeout);
    ensure_ok_frame(read_text_frame(impl_->receive_ioc, impl_->receive_ws,
                                    config_.operation_timeout));

    open_websocket(impl_->publish_ioc, impl_->publish_ws, uri,
                   config_.operation_timeout);
    impl_->publish_connected = true;
    initialize_owp_session(impl_->publish_ioc, impl_->publish_ws, config_);
  } catch (...) {
    close_websocket(impl_->receive_ioc, impl_->receive_ws,
                    impl_->receive_connected, config_.operation_timeout);
    close_websocket(impl_->publish_ioc, impl_->publish_ws,
                    impl_->publish_connected, config_.operation_timeout);
    throw;
  }
}

bool SleetClient::receive_once() {
  std::lock_guard receive_lock{receive_mutex_};
  if (!impl_->receive_connected) {
    throw std::runtime_error("Sleet client is not connected");
  }

  const auto parsed = parse_server_frame(read_text_frame(
      impl_->receive_ioc, impl_->receive_ws, config_.operation_timeout));
  if (parsed.op == "-ERR") {
    throw std::runtime_error("OWP server returned " + parsed.first + ": " +
                             parsed.second);
  }
  if (parsed.op != "MSG") {
    return false;
  }
  if (parsed.first != config_.position_subscription_id) {
    throw std::runtime_error(
        "MSG subscription id does not match PositionReport subscription");
  }

  auto payload = nlohmann::json::parse(parsed.second);
  if (!payload.is_object() || payload.size() != 1U ||
      !payload.contains(std::string{kPositionMessageName})) {
    throw std::runtime_error("MSG payload root is not PositionReport");
  }

  nlohmann::json normalized = normalize_position_report(payload);

  std::lock_guard position_lock{position_mutex_};
  latest_position_report_ = std::move(normalized);

  ++impl_->total_position_reports;
  const auto now = std::chrono::steady_clock::now();
  if (now - impl_->last_position_log >= std::chrono::seconds{5}) {
    spdlog::debug("Position reports received: total={}",
                  impl_->total_position_reports);
    impl_->last_position_log = now;
  }

  return true;
}

void SleetClient::publish_observation_measurement_report(
    const nlohmann::json &report) {
  ensure_observation_report_root(report);

  std::lock_guard publish_lock{publish_mutex_};
  if (!impl_->publish_connected) {
    throw std::runtime_error("Sleet client is not connected");
  }

  write_text_frame(impl_->publish_ioc, impl_->publish_ws,
                   "PUB " + config_.observation_topic + " " + report.dump(),
                   config_.operation_timeout);
  ensure_ok_frame(read_text_frame(impl_->publish_ioc, impl_->publish_ws,
                                  config_.operation_timeout));
}

void SleetClient::publish_service_status(const nlohmann::json &status) {
  ensure_service_status_root(status);

  std::lock_guard publish_lock{publish_mutex_};
  if (!impl_->publish_connected) {
    throw std::runtime_error("Sleet client is not connected");
  }

  write_text_frame(impl_->publish_ioc, impl_->publish_ws,
                   "PUB " + config_.service_status_topic + " " + status.dump(),
                   config_.operation_timeout);
  ensure_ok_frame(read_text_frame(impl_->publish_ioc, impl_->publish_ws,
                                  config_.operation_timeout));
}

std::optional<nlohmann::json> SleetClient::latest_position_report() const {
  std::lock_guard lock{position_mutex_};
  return latest_position_report_;
}

void SleetClient::close() {
  if (impl_ == nullptr) {
    return;
  }

  std::unique_lock receive_lock{receive_mutex_, std::try_to_lock};
  if (!receive_lock.owns_lock()) {
    request_websocket_interrupt(impl_->receive_ioc, impl_->receive_ws);
    receive_lock.lock();
  }

  std::unique_lock publish_lock{publish_mutex_, std::try_to_lock};
  if (!publish_lock.owns_lock()) {
    request_websocket_interrupt(impl_->publish_ioc, impl_->publish_ws);
    publish_lock.lock();
  }

  close_websocket(impl_->receive_ioc, impl_->receive_ws,
                  impl_->receive_connected, config_.operation_timeout);
  close_websocket(impl_->publish_ioc, impl_->publish_ws,
                  impl_->publish_connected, config_.operation_timeout);
}

} // namespace irst
