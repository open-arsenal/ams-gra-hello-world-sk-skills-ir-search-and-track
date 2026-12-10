#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <cstdint>
#include <exception>
#include <iostream>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>

#include "AngleMapper.hpp"
#include "Application.hpp"
#include "C2Client.hpp"
#include "Config.hpp"
#include "Detector.hpp"
#include "HealthServer.hpp"
#include "ImageFrameQueue.hpp"
#include "IrMelBufferPool.hpp"
#include "IrMelLoader.hpp"
#include "Logging.hpp"
#include "RuntimeControl.hpp"

#include <boost/uuid/uuid.hpp>
#include <boost/uuid/uuid_io.hpp>
#include <irmel/library/irmel-types/Config.h>
#include <mel/library/UCI_ID.h>
#include <spdlog/spdlog.h>

namespace {

constexpr auto kRuntimeRetryDelay = std::chrono::seconds{2};
constexpr auto kRuntimeHealthTimeout = std::chrono::seconds{5};

[[nodiscard]] std::string
uuid_string(const std::array<std::uint8_t, 16> &bytes) {
  boost::uuids::uuid uuid{};
  std::copy(bytes.begin(), bytes.end(), uuid.begin());
  return to_string(uuid);
}

[[nodiscard]] std::string
service_time_up(std::chrono::steady_clock::time_point runtime_started_at) {
  const auto elapsed = std::chrono::steady_clock::now() - runtime_started_at;
  const auto elapsed_seconds = std::chrono::duration_cast<std::chrono::seconds>(
      std::max(elapsed, std::chrono::steady_clock::duration::zero()));
  return "PT" + std::to_string(elapsed_seconds.count()) + "S";
}

class RuntimeFailure {
public:
  void record(std::exception_ptr error) {
    std::lock_guard lock(mutex_);
    if (error_ == nullptr) {
      error_ = error;
    }
  }

  [[nodiscard]] bool has_error() const {
    std::lock_guard lock(mutex_);
    return error_ != nullptr;
  }

  void rethrow_if_set() const {
    std::exception_ptr error;
    {
      std::lock_guard lock(mutex_);
      error = error_;
    }
    if (error != nullptr) {
      std::rethrow_exception(error);
    }
  }

private:
  mutable std::mutex mutex_;
  std::exception_ptr error_;
};

[[nodiscard]] ams::iface::irmel::Config
make_ir_mel_config(const irst::AppConfig &config,
                   std::shared_ptr<irst::ImageFrameQueue> frame_queue,
                   ams::iface::irmel::ChannelType channel_type) {
  ams::iface::irmel::Config mel_config;
  mel_config.setChanID(
      ams::iface::mel::UCI_ID(config.ir_mel_channel.channel_id, "channel"));
  mel_config.setPlatform(
      ams::iface::mel::UCI_ID(config.ir_mel_channel.platform_id, "platform"));

  ams::iface::mel::ForeignKey location_key(
      config.ir_mel_channel.sensor_location.location_id, "local");
  mel_config.setSensorLocation(ams::iface::mel::ComponentLocation(
      config.ir_mel_channel.sensor_location.offset_x,
      config.ir_mel_channel.sensor_location.offset_y,
      config.ir_mel_channel.sensor_location.offset_z, location_key));

  mel_config.setImgLstnr(std::move(frame_queue));
  mel_config.setChannelType(channel_type);
  return mel_config;
}

[[nodiscard]] irst::StartedIrMel
start_ir_mel_image_channel(const irst::AppConfig &config,
                           ams::iface::irmel::Config &c2_config,
                           ams::iface::irmel::Config &image_config) {
  auto channels = irst::load_ir_mel_channels(
      config.ir_mel_registry_path, config.ir_mel_id, c2_config, image_config);
  irst::StartedIrMel resources{.buffers = {},
                               .c2_channel = std::move(channels.c2_channel),
                               .image_channel =
                                   std::move(channels.image_channel),
                               .control = std::move(channels.control)};
  irst::start_ir_mel_image_channel(*resources.image_channel, resources.buffers,
                                   config.ir_mel_max_frame_bytes,
                                   config.ir_mel_buffer_pool_count);
  irst::command_ir_mel_operate(resources.c2_channel);
  spdlog::info("Commanded IR MEL Operate state");
  return resources;
}

void receive_position_reports(std::stop_token stop_token,
                              std::shared_ptr<irst::DataC2Client> c2_client,
                              RuntimeFailure &failure) {
  try {
    while (!stop_token.stop_requested()) {
      static_cast<void>(c2_client->receive_once());
    }
  } catch (...) {
    failure.record(std::current_exception());
  }
}

void publish_status(std::shared_ptr<irst::DataC2Client> c2_client,
                    const std::string &mission_uuid,
                    const std::string &mission_label,
                    const std::string &system_uuid,
                    const std::string &service_uuid,
                    const std::string &schema_version,
                    const std::string &service_name,
                    std::chrono::steady_clock::time_point runtime_started_at,
                    std::string_view state) {
  c2_client->publish_service_status(irst::make_service_status_report(
      mission_uuid, mission_label, system_uuid, service_uuid,
      irst::current_uci_timestamp(), service_time_up(runtime_started_at),
      schema_version, state, service_name));
}

void try_publish_degraded_status(
    std::shared_ptr<irst::DataC2Client> c2_client,
    const std::string &mission_uuid, const std::string &mission_label,
    const std::string &system_uuid, const std::string &service_uuid,
    const std::string &schema_version, const std::string &service_name,
    std::chrono::steady_clock::time_point runtime_started_at,
    std::string_view reason) noexcept {
  try {
    spdlog::warn("Publishing ServiceStatus state=DEGRADED reason={}",
                 irst::sanitize_log_field(reason));
    publish_status(c2_client, mission_uuid, mission_label, system_uuid,
                   service_uuid, schema_version, service_name,
                   runtime_started_at, "DEGRADED");
  } catch (const std::exception &error) {
    spdlog::warn("failed to publish degraded ServiceStatus: {}",
                 irst::sanitize_log_field(error.what()));
  }
}

void publish_operating_status(
    std::stop_token stop_token, std::shared_ptr<irst::DataC2Client> c2_client,
    std::string mission_uuid, std::string mission_label,
    std::string system_uuid, std::string service_uuid,
    std::string schema_version, std::string service_name, double rate_hz,
    std::chrono::steady_clock::time_point runtime_started_at,
    RuntimeFailure &failure) {
  try {
    const auto period = std::chrono::duration<double>(1.0 / rate_hz);
    while (!stop_token.stop_requested()) {
      if (!irst::wait_for_status_period(stop_token, period)) {
        break;
      }
      publish_status(c2_client, mission_uuid, mission_label, system_uuid,
                     service_uuid, schema_version, service_name,
                     runtime_started_at, "OPERATE");
    }
  } catch (...) {
    failure.record(std::current_exception());
  }
}

void run_runtime_once(const irst::AppConfig &config,
                      irst::HealthServer &health_server) {
  health_server.set_ready(false);
  const auto runtime_started_at = std::chrono::steady_clock::now();
  auto frame_queue = std::make_shared<irst::ImageFrameQueue>();
  ams::iface::irmel::Config c2_config = make_ir_mel_config(
      config, nullptr, ams::iface::irmel::ChannelType::CommandAndControl);
  ams::iface::irmel::Config image_config = make_ir_mel_config(
      config, frame_queue, ams::iface::irmel::ChannelType::IRSTImage);

  auto c2_client = std::make_shared<irst::SleetClient>(config.c2);
  c2_client->connect_and_subscribe();

  const std::string mission_uuid = uuid_string(config.mission_uuid);
  const std::string system_uuid = uuid_string(config.system_uuid);
  const std::string service_uuid = uuid_string(config.service_uuid);
  try {
    publish_status(c2_client, mission_uuid, config.mission_name, system_uuid,
                   service_uuid, config.c2.schema_version, config.service_name,
                   runtime_started_at, "INITIALIZATION");
  } catch (const std::exception &error) {
    try_publish_degraded_status(c2_client, mission_uuid, config.mission_name,
                                system_uuid, service_uuid,
                                config.c2.schema_version, config.service_name,
                                runtime_started_at, error.what());
    c2_client->close();
    throw;
  }

  irst::StartedIrMel ir_mel;
  try {
    ir_mel = start_ir_mel_image_channel(config, c2_config, image_config);
  } catch (const std::exception &error) {
    try_publish_degraded_status(c2_client, mission_uuid, config.mission_name,
                                system_uuid, service_uuid,
                                config.c2.schema_version, config.service_name,
                                runtime_started_at, error.what());
    c2_client->close();
    throw;
  }

  RuntimeFailure runtime_failure;
  std::jthread status_thread(publish_operating_status, c2_client, mission_uuid,
                             config.mission_name, system_uuid, service_uuid,
                             config.c2.schema_version, config.service_name,
                             config.status_report_rate_hz, runtime_started_at,
                             std::ref(runtime_failure));
  std::jthread receive_thread(receive_position_reports, c2_client,
                              std::ref(runtime_failure));

  irst::Application application(
      irst::Detector{}, irst::AngleMapper(config.angle_mapper_config()),
      *frame_queue, c2_client, config.c2.schema_version, mission_uuid,
      config.mission_name, service_uuid);

  spdlog::info("ir-search-and-track running");
  health_server.set_ready(true);
  auto last_valid_frame_at = std::chrono::steady_clock::now();
  try {
    while (!runtime_failure.has_error() && !irst::shutdown_requested()) {
      std::optional<irst::FrameProcessingResult> processed =
          application.process_one_frame_result_for(
              std::chrono::duration_cast<std::chrono::milliseconds>(
                  kRuntimeHealthTimeout));
      if (irst::shutdown_requested()) {
        break;
      }
      runtime_failure.rethrow_if_set();
      if (!processed.has_value()) {
        throw std::runtime_error("no IR image frames received within " +
                                 std::to_string(kRuntimeHealthTimeout.count()) +
                                 "s");
      }
      if (processed->valid_frame) {
        last_valid_frame_at = std::chrono::steady_clock::now();
      } else if (std::chrono::steady_clock::now() - last_valid_frame_at >=
                 kRuntimeHealthTimeout) {
        throw std::runtime_error("no valid IR image frames received within " +
                                 std::to_string(kRuntimeHealthTimeout.count()) +
                                 "s");
      }
    }
    if (irst::shutdown_requested()) {
      c2_client->close();
      irst::stop_and_join(status_thread);
      irst::stop_and_join(receive_thread);
      frame_queue->clear();
      irst::release_started_ir_mel(ir_mel);
      return;
    }
    runtime_failure.rethrow_if_set();
  } catch (const std::exception &error) {
    health_server.set_ready(false);
    irst::stop_and_join(status_thread);
    irst::stop_and_join(receive_thread);
    try_publish_degraded_status(c2_client, mission_uuid, config.mission_name,
                                system_uuid, service_uuid,
                                config.c2.schema_version, config.service_name,
                                runtime_started_at, error.what());
    c2_client->close();
    frame_queue->clear();
    irst::release_started_ir_mel(ir_mel);
    throw;
  } catch (...) {
    health_server.set_ready(false);
    irst::stop_and_join(status_thread);
    irst::stop_and_join(receive_thread);
    try_publish_degraded_status(c2_client, mission_uuid, config.mission_name,
                                system_uuid, service_uuid,
                                config.c2.schema_version, config.service_name,
                                runtime_started_at, "unknown runtime failure");
    c2_client->close();
    frame_queue->clear();
    irst::release_started_ir_mel(ir_mel);
    throw;
  }
}

[[nodiscard]] bool parse_health_check_args(int argc, const char *const argv[],
                                           std::uint16_t &port) {
  bool is_health_check = false;
  port = irst::resolve_health_port();
  for (int i = 1; i < argc; ++i) {
    const std::string_view arg(argv[i]);
    if (arg == "--health-check") {
      is_health_check = true;
    } else if (arg == "--health-check-port") {
      if (i + 1 >= argc) {
        throw std::invalid_argument("--health-check-port requires a port");
      }
      const std::string_view raw_port(argv[++i]);
      std::uint16_t parsed = 0;
      const auto *begin = raw_port.data();
      const auto *end = begin + raw_port.size();
      const auto [ptr, ec] = std::from_chars(begin, end, parsed);
      if (ec != std::errc{} || ptr != end || parsed == 0) {
        throw std::invalid_argument("--health-check-port must be in 1..=65535");
      }
      port = parsed;
    }
  }
  return is_health_check;
}

} // namespace

int main(int argc, const char *const argv[]) {
  try {
    std::uint16_t hc_port = 0;
    if (parse_health_check_args(argc, argv, hc_port)) {
      return irst::run_self_health_check(hc_port) ? 0 : 1;
    }

    irst::configure_logging_from_environment();
    irst::configure_runtime_signal_handling();
    const std::filesystem::path config_path =
        irst::parse_config_path(argc, argv);
    const irst::AppConfig config = irst::load_config(config_path);

    irst::HealthServer health_server(irst::resolve_health_bind_address(),
                                     irst::resolve_health_port(),
                                     config.c2.service_id);
    health_server.start();

    for (;;) {
      if (irst::shutdown_requested()) {
        spdlog::info("Shutdown signal received; exiting cleanly");
        return 0;
      }
      try {
        run_runtime_once(config, health_server);
      } catch (const irst::IrMelFatalStartupError &error) {
        spdlog::error("fatal IR MEL startup error: {}",
                      irst::sanitize_log_field(error.what()));
        throw;
      } catch (const irst::IrMelControlPathError &error) {
        spdlog::error("fatal IR MEL control-path error: {}",
                      irst::sanitize_log_field(error.what()));
        throw;
      } catch (const std::exception &error) {
        if (!irst::shutdown_requested()) {
          spdlog::warn("runtime error: {}; retrying in {}s",
                       irst::sanitize_log_field(error.what()),
                       kRuntimeRetryDelay.count());
          static_cast<void>(irst::wait_for_runtime_retry(
              std::chrono::duration_cast<std::chrono::milliseconds>(
                  kRuntimeRetryDelay)));
        }
      } catch (...) {
        if (!irst::shutdown_requested()) {
          spdlog::warn("runtime error: unknown failure; retrying in {}s",
                       kRuntimeRetryDelay.count());
          static_cast<void>(irst::wait_for_runtime_retry(
              std::chrono::duration_cast<std::chrono::milliseconds>(
                  kRuntimeRetryDelay)));
        }
      }
      if (irst::shutdown_requested()) {
        spdlog::info("Shutdown signal received; exiting cleanly");
        return 0;
      }
    }
  } catch (const std::invalid_argument &error) {
    spdlog::error("{}", irst::sanitize_log_field(error.what()));
    return 2;
  } catch (const std::exception &error) {
    spdlog::error("startup error: {}", irst::sanitize_log_field(error.what()));
    return 1;
  }
}
