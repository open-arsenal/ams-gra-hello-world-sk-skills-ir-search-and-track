#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

#include "AngleMapper.hpp"
#include "C2Client.hpp"
#include "Detector.hpp"
#include "ImageFrameQueue.hpp"

namespace irst {

/// Result from processing one received image frame.
struct FrameProcessingResult {
  /// True when the frame passed input validation and reached detector
  /// processing.
  bool valid_frame = false;

  /// Number of measurements published for the frame.
  std::size_t published_measurements = 0;
};

/// Coordinates frame ingestion, detection, angle mapping, and C2 publication.
class Application {
public:
  /// Creates an application pipeline using the supplied runtime components.
  Application(
      Detector detector, AngleMapper angle_mapper, ImageFrameQueue &frame_queue,
      std::shared_ptr<DataC2Client> c2_client, std::string schema_version,
      std::string mission_uuid = "00000000-0000-4000-8000-000000000999",
      std::string mission_label = "mission",
      std::string service_uuid = "00000000-0000-4000-8000-000000000998");

  /// Receives and processes one frame, timestamping any detections internally
  /// upon receipt.
  ///
  /// Returns the number of published measurements. Frames with no detections or
  /// no cached `PositionReport` do not publish a report and return zero.
  [[nodiscard]] std::size_t process_one_frame();

  /// Processes one frame if one arrives before the timeout.
  [[nodiscard]] std::optional<std::size_t>
  process_one_frame_for(std::chrono::milliseconds timeout);

  /// Processes one frame if one arrives before the timeout, returning whether
  /// the frame was valid in addition to publication count.
  [[nodiscard]] std::optional<FrameProcessingResult>
  process_one_frame_result_for(std::chrono::milliseconds timeout);

private:
  [[nodiscard]] FrameProcessingResult process_frame(QueuedImage image);
  [[nodiscard]] std::string next_uuid(std::string_view prefix,
                                      std::string_view timestamp);

  Detector detector_;
  AngleMapper angle_mapper_;
  ImageFrameQueue &frame_queue_;
  std::shared_ptr<DataC2Client> c2_client_;
  std::string schema_version_;
  std::string mission_uuid_;
  std::string mission_label_;
  std::string service_uuid_;
  std::uint64_t run_seed_ = 0;
  std::uint64_t id_counter_ = 1;
};

/// Returns the current UTC time formatted for UCI `DateTimeType` JSON fields.
[[nodiscard]] std::string current_uci_timestamp();

} // namespace irst
