#include "Application.hpp"

#include "Logging.hpp"

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <limits>
#include <memory>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <utility>
#include <vector>

#include <boost/uuid/name_generator_sha1.hpp>
#include <boost/uuid/string_generator.hpp>
#include <boost/uuid/uuid.hpp>
#include <boost/uuid/uuid_io.hpp>
#include <spdlog/spdlog.h>

namespace irst {
namespace {

struct IrFrameStats {
  bool printed_first_frame = false;
  std::uint64_t total_frames = 0;
  std::uint64_t total_pixels = 0;
  std::uint64_t interval_frames = 0;
  std::uint64_t interval_pixels = 0;
  std::chrono::steady_clock::time_point last_log =
      std::chrono::steady_clock::now();
};

struct DebugFrameDumpState {
  bool wrote_first_frame = false;
  std::uint64_t frame_index = 0;
  std::chrono::steady_clock::time_point last_write =
      std::chrono::steady_clock::now();
};

struct DetectionStats {
  std::uint64_t total_frames = 0;
  std::uint64_t total_detections = 0;
  std::uint64_t total_published_detections = 0;
  std::uint64_t frames_with_detections = 0;
  std::uint64_t frames_without_position = 0;
  std::uint64_t interval_frames = 0;
  std::uint64_t interval_detections = 0;
  std::uint64_t interval_published_detections = 0;
  std::uint64_t interval_frames_with_detections = 0;
  std::uint64_t interval_frames_without_position = 0;
  std::chrono::steady_clock::time_point last_log =
      std::chrono::steady_clock::now();
};

IrFrameStats g_ir_frame_stats;
DebugFrameDumpState g_debug_frame_dump_state;
DetectionStats g_detection_stats;
constexpr auto kIrFrameStatsLogInterval = std::chrono::seconds{5};
constexpr auto kDebugFrameDumpInterval = std::chrono::seconds{5};
constexpr auto kDetectionStatsLogInterval = std::chrono::seconds{5};

void log_ir_frame_stats(std::uint32_t width, std::uint32_t height) {
  if (!debug_logging_enabled()) {
    return;
  }

  const std::uint64_t pixels =
      static_cast<std::uint64_t>(width) * static_cast<std::uint64_t>(height);
  ++g_ir_frame_stats.total_frames;
  ++g_ir_frame_stats.interval_frames;
  g_ir_frame_stats.total_pixels += pixels;
  g_ir_frame_stats.interval_pixels += pixels;

  if (!g_ir_frame_stats.printed_first_frame) {
    g_ir_frame_stats.printed_first_frame = true;
    spdlog::debug("IR image received: frame=1 pixels={} dimensions={}x{}",
                  pixels, width, height);
  }

  const auto now = std::chrono::steady_clock::now();
  const auto elapsed = now - g_ir_frame_stats.last_log;
  if (elapsed < kIrFrameStatsLogInterval) {
    return;
  }

  const double elapsed_seconds = std::chrono::duration<double>(elapsed).count();
  const double avg_frame_pixels =
      g_ir_frame_stats.interval_frames == 0U
          ? 0.0
          : static_cast<double>(g_ir_frame_stats.interval_pixels) /
                static_cast<double>(g_ir_frame_stats.interval_frames);
  const double pixel_rate =
      elapsed_seconds <= 0.0
          ? 0.0
          : static_cast<double>(g_ir_frame_stats.interval_pixels) /
                elapsed_seconds;

  spdlog::debug("IR images received: frames={} pixels={} avg_frame_pixels={} "
                "rate={} pixels/s",
                g_ir_frame_stats.total_frames, g_ir_frame_stats.total_pixels,
                avg_frame_pixels, pixel_rate);

  g_ir_frame_stats.interval_frames = 0;
  g_ir_frame_stats.interval_pixels = 0;
  g_ir_frame_stats.last_log = now;
}

void log_detection_stats(const std::vector<Target> &targets, bool had_position,
                         std::size_t published_detections) {
  if (!debug_logging_enabled()) {
    return;
  }

  ++g_detection_stats.total_frames;
  ++g_detection_stats.interval_frames;
  g_detection_stats.total_detections += targets.size();
  g_detection_stats.interval_detections += targets.size();
  g_detection_stats.total_published_detections += published_detections;
  g_detection_stats.interval_published_detections += published_detections;

  if (!targets.empty()) {
    ++g_detection_stats.frames_with_detections;
    ++g_detection_stats.interval_frames_with_detections;
  }
  if (!had_position && !targets.empty()) {
    ++g_detection_stats.frames_without_position;
    ++g_detection_stats.interval_frames_without_position;
  }

  const auto now = std::chrono::steady_clock::now();
  const auto elapsed = now - g_detection_stats.last_log;
  if (elapsed < kDetectionStatsLogInterval) {
    return;
  }

  spdlog::debug("IR detections: frames={} frames_with_detections={} "
                "detections={} published={} interval_detections={} "
                "interval_published={} frames_without_position={}",
                g_detection_stats.total_frames,
                g_detection_stats.frames_with_detections,
                g_detection_stats.total_detections,
                g_detection_stats.total_published_detections,
                g_detection_stats.interval_detections,
                g_detection_stats.interval_published_detections,
                g_detection_stats.frames_without_position);

  if (!targets.empty()) {
    const Target &first = targets.front();
    spdlog::debug("IR detection sample: count={} first_row={} first_col={} "
                  "first_area={} first_peak={}",
                  targets.size(), first.row, first.col, first.area,
                  static_cast<int>(first.peak));
  }

  g_detection_stats.interval_frames = 0;
  g_detection_stats.interval_detections = 0;
  g_detection_stats.interval_published_detections = 0;
  g_detection_stats.interval_frames_with_detections = 0;
  g_detection_stats.interval_frames_without_position = 0;
  g_detection_stats.last_log = now;
}

void maybe_write_debug_frame(const cv::Mat &frame) {
  if (!trace_logging_enabled()) {
    return;
  }

  const auto now = std::chrono::steady_clock::now();
  if (g_debug_frame_dump_state.wrote_first_frame &&
      now - g_debug_frame_dump_state.last_write < kDebugFrameDumpInterval) {
    return;
  }

  try {
    const std::filesystem::path frame_directory = debug_frame_directory();
    std::filesystem::create_directories(frame_directory);
    const std::filesystem::path output_path =
        frame_directory /
        ("ir-frame-" + std::to_string(++g_debug_frame_dump_state.frame_index) +
         ".pgm");

    std::ofstream output(output_path, std::ios::binary);
    if (!output) {
      spdlog::warn("failed to open debug IR frame: {}", output_path.string());
      return;
    }

    output << "P5\n" << frame.cols << ' ' << frame.rows << "\n255\n";
    for (int row = 0; row < frame.rows; ++row) {
      const auto *row_data = frame.ptr<std::uint8_t>(row);
      output.write(reinterpret_cast<const char *>(row_data), frame.cols);
    }
    if (!output) {
      spdlog::warn("failed to write debug IR frame: {}", output_path.string());
      return;
    }

    g_debug_frame_dump_state.wrote_first_frame = true;
    g_debug_frame_dump_state.last_write = now;
    spdlog::trace("Wrote debug IR frame: {}", output_path.string());
  } catch (const std::exception &error) {
    spdlog::warn("failed to write debug IR frame: {}",
                 sanitize_log_field(error.what()));
  }
}

[[nodiscard]] std::tm gmtime_utc(std::time_t value) {
  std::tm output{};
#if defined(_WIN32)
  if (gmtime_s(&output, &value) != 0) {
    throw std::runtime_error("failed to format UTC timestamp");
  }
#else
  if (gmtime_r(&value, &output) == nullptr) {
    throw std::runtime_error("failed to format UTC timestamp");
  }
#endif
  return output;
}

[[nodiscard]] std::uint64_t next_application_run_seed() noexcept {
  static std::atomic<std::uint64_t> instance_seq{1U};
  const std::uint64_t seq =
      instance_seq.fetch_add(1U, std::memory_order_relaxed);
  const auto sys_ns = static_cast<std::uint64_t>(
      std::chrono::duration_cast<std::chrono::nanoseconds>(
          std::chrono::system_clock::now().time_since_epoch())
          .count());
  const auto steady_ns = static_cast<std::uint64_t>(
      std::chrono::duration_cast<std::chrono::nanoseconds>(
          std::chrono::steady_clock::now().time_since_epoch())
          .count());
  std::uint64_t z = seq * 0x9E3779B97F4A7C15ULL + (sys_ns ^ steady_ns);
  z = (z ^ (z >> 30U)) * 0xBF58476D1CE4E5B9ULL;
  z = (z ^ (z >> 27U)) * 0x94D049BB133111EBULL;
  return (z ^ (z >> 31U)) ^ (seq << 32U);
}

} // namespace

Application::Application(
    Detector detector, AngleMapper angle_mapper, ImageFrameQueue &frame_queue,
    std::shared_ptr<DataC2Client> c2_client, std::string schema_version,
    std::string mission_uuid, std::string mission_label,
    std::string service_uuid,
    std::chrono::steady_clock::duration rate_summary_interval)
    : detector_(std::move(detector)), angle_mapper_(std::move(angle_mapper)),
      frame_queue_(frame_queue), c2_client_(std::move(c2_client)),
      schema_version_(std::move(schema_version)),
      mission_uuid_(std::move(mission_uuid)),
      mission_label_(std::move(mission_label)),
      service_uuid_(std::move(service_uuid)), uuid_generator_([this]() {
        boost::uuids::uuid ns_uuid = boost::uuids::ns::oid();
        try {
          boost::uuids::string_generator string_gen;
          ns_uuid = string_gen(service_uuid_);
        } catch (const std::exception &) {
        }
        return boost::uuids::name_generator_sha1{ns_uuid};
      }()),
      run_seed_(next_application_run_seed()),
      summary_interval_(rate_summary_interval),
      summary_window_start_(std::chrono::steady_clock::now()) {
  if (c2_client_ == nullptr) {
    throw std::invalid_argument("c2_client is required");
  }
  if (schema_version_.empty()) {
    throw std::invalid_argument("schema_version is required");
  }
  if (mission_uuid_.empty()) {
    throw std::invalid_argument("mission_uuid is required");
  }
  if (mission_label_.empty()) {
    throw std::invalid_argument("mission_label is required");
  }
  if (summary_interval_ <= std::chrono::steady_clock::duration::zero()) {
    throw std::invalid_argument("rate_summary_interval must be positive");
  }
}

std::size_t Application::process_one_frame() {
  return process_frame(frame_queue_.pop()).published_measurements;
}

std::optional<std::size_t>
Application::process_one_frame_for(std::chrono::milliseconds timeout) {
  std::optional<FrameProcessingResult> result =
      process_one_frame_result_for(timeout);
  if (!result.has_value()) {
    return std::nullopt;
  }
  return result->published_measurements;
}

std::optional<FrameProcessingResult>
Application::process_one_frame_result_for(std::chrono::milliseconds timeout) {
  std::optional<QueuedImage> image = frame_queue_.pop_for(timeout);
  if (!image.has_value()) {
    return std::nullopt;
  }
  return process_frame(std::move(*image));
}

FrameProcessingResult Application::process_frame(QueuedImage image) {
  ++summary_frames_received_;
  struct SummaryGuard {
    Application &app;
    ~SummaryGuard() { app.maybe_log_rate_summary(); }
  } summary_guard{*this};

  const ams::iface::irmel::FrameHeader &header = image.header();

  if (header.getFormat() != ams::iface::irmel::PixelFormat::Mono ||
      header.getBitsPerPixel() != 8) {
    spdlog::warn("skipped frame with unsupported format ({}) or bit depth "
                 "({}), expected Mono 8-bit",
                 static_cast<int>(header.getFormat()),
                 header.getBitsPerPixel());
    ++summary_invalid_frames_;
    return {.valid_frame = false, .published_measurements = 0U};
  }

  const std::uint32_t frame_width = header.getWidth();
  const std::uint32_t frame_height = header.getHeight();
  log_ir_frame_stats(frame_width, frame_height);
  if (frame_width < 2U || frame_height < 2U ||
      frame_width >
          static_cast<std::uint32_t>(std::numeric_limits<int>::max()) ||
      frame_height >
          static_cast<std::uint32_t>(std::numeric_limits<int>::max())) {
    spdlog::warn("skipped frame with invalid dimensions {}x{}", frame_width,
                 frame_height);
    ++summary_invalid_frames_;
    return {.valid_frame = false, .published_measurements = 0U};
  }

  if (image.buffer() == nullptr) {
    spdlog::warn("skipped frame with null IR MEL buffer");
    ++summary_invalid_frames_;
    return {.valid_frame = false, .published_measurements = 0U};
  }

  const std::uint64_t required_bytes =
      static_cast<std::uint64_t>(frame_width) * frame_height;
  const std::int64_t buffer_size = image.buffer()->getSize();
  if (buffer_size < 0 ||
      required_bytes > static_cast<std::uint64_t>(buffer_size)) {
    spdlog::warn(
        "skipped frame requiring {} bytes from IR MEL buffer sized {} bytes",
        required_bytes, buffer_size);
    ++summary_invalid_frames_;
    return {.valid_frame = false, .published_measurements = 0U};
  }

  void *image_address = image.buffer()->getImageAddress();
  if (image_address == nullptr) {
    spdlog::warn("skipped frame with null IR MEL image address");
    ++summary_invalid_frames_;
    return {.valid_frame = false, .published_measurements = 0U};
  }

  cv::Mat frame(static_cast<int>(frame_height), static_cast<int>(frame_width),
                CV_8UC1, image_address);
  maybe_write_debug_frame(frame);

  const std::vector<Target> targets = detector_.process(frame);
  if (targets.empty()) {
    log_detection_stats(targets, true, 0U);
    return {.valid_frame = true, .published_measurements = 0U};
  }

  summary_detections_ += static_cast<std::uint64_t>(targets.size());
  const std::string timestamp = current_uci_timestamp();

  const std::optional<nlohmann::json> position_report =
      c2_client_->latest_position_report();
  if (!position_report.has_value()) {
    log_detection_stats(targets, false, 0U);
    ++summary_reports_dropped_;
    return {.valid_frame = true, .published_measurements = 0U};
  }

  std::vector<LosMeasurement> measurements;
  measurements.reserve(targets.size());
  for (const Target &target : targets) {
    measurements.push_back(LosMeasurement{
        .measurement_uuid = next_uuid("Measurement", timestamp),
        .angles = angle_mapper_.map(
            PixelCoordinate{.row = target.row, .col = target.col},
            FrameSize{.width = static_cast<int>(frame_width),
                      .height = static_cast<int>(frame_height)}),
    });
  }

  const std::string report_uuid =
      next_uuid("ObservationMeasurementReport", timestamp);
  spdlog::trace("Publishing ObservationMeasurementReport mission_id={} "
                "mission_label={} report_id={} measurements={}",
                mission_uuid_, mission_label_, report_uuid,
                measurements.size());
  try {
    c2_client_->publish_observation_measurement_report(
        make_los_observation_measurement_report(
            mission_uuid_, mission_label_, report_uuid, timestamp,
            schema_version_, *position_report, measurements));
  } catch (...) {
    ++summary_reports_dropped_;
    throw;
  }
  log_detection_stats(targets, true, measurements.size());
  ++summary_reports_published_;
  return {.valid_frame = true, .published_measurements = measurements.size()};
}

void Application::maybe_log_rate_summary() {
  const auto now = std::chrono::steady_clock::now();
  const auto elapsed = now - summary_window_start_;
  if (elapsed < summary_interval_) {
    return;
  }

  const double interval_seconds =
      std::chrono::duration<double>(elapsed).count();
  spdlog::info("IR pipeline summary: frames_received={} invalid_frames={} "
               "detections={} reports_published={} reports_dropped={} "
               "interval_s={:.1f}",
               summary_frames_received_, summary_invalid_frames_,
               summary_detections_, summary_reports_published_,
               summary_reports_dropped_, interval_seconds);

  summary_frames_received_ = 0;
  summary_invalid_frames_ = 0;
  summary_detections_ = 0;
  summary_reports_published_ = 0;
  summary_reports_dropped_ = 0;
  summary_window_start_ = now;
}

std::string Application::next_uuid(std::string_view prefix,
                                   std::string_view timestamp) {
  const std::string name =
      std::string(prefix) + "." + std::to_string(run_seed_) + "." +
      std::string(timestamp) + "." + std::to_string(id_counter_++);
  return to_string(uuid_generator_(name));
}

std::string current_uci_timestamp() {
  const auto now = std::chrono::system_clock::now();
  const std::time_t now_time = std::chrono::system_clock::to_time_t(now);
  const std::tm utc = gmtime_utc(now_time);

  std::ostringstream output;
  output << std::put_time(&utc, "%Y-%m-%dT%H:%M:%SZ");
  return output.str();
}

} // namespace irst
