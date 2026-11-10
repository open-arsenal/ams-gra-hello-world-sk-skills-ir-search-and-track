#pragma once

#include <cstdint>
#include <vector>

#include <opencv2/core.hpp>

namespace irst {

/// Width in pixels for default synthetic mono8 test frames.
inline constexpr int kFrameWidth = 320;

/// Height in pixels for default synthetic mono8 test frames.
inline constexpr int kFrameHeight = 200;

/// Number of bytes in one default 320x200 mono8 test frame.
inline constexpr std::size_t kFrameByteCount =
    static_cast<std::size_t>(kFrameWidth) *
    static_cast<std::size_t>(kFrameHeight);

/// Tunable detector parameters for bright target extraction.
struct DetectorConfig {
  /// Pixel values must be greater than this row-background-subtracted threshold
  /// to enter a target blob.
  std::uint8_t threshold = 100;

  /// Minimum connected-component area, in pixels, accepted as a target.
  int min_area = 2;

  /// Maximum connected-component area, in pixels, accepted as a target.
  int max_area = 1'024;

  /// Maximum number of target detections returned per frame (ordered by
  /// descending peak intensity prior to spatial ordering).
  std::size_t max_targets = 16;
};

/// Pixel-space target extracted from a mono8 IR frame.
struct Target {
  /// Weighted centroid row coordinate in pixel space.
  double row = 0.0;

  /// Weighted centroid column coordinate in pixel space.
  double col = 0.0;

  /// Connected-component area in pixels.
  int area = 0;

  /// Maximum background-subtracted intensity observed in the component.
  std::uint8_t peak = 0;
};

/// Detects bright point targets in mono8 IR frames.
class Detector {
public:
  /// Creates a detector using the supplied extraction parameters.
  explicit Detector(DetectorConfig config = {});

  /// Processes a CV_8UC1 frame and returns target detections.
  ///
  /// Returned targets are ordered by row, then column.
  /// Throws std::invalid_argument when the frame dimensions or type are
  /// unsupported.
  [[nodiscard]] std::vector<Target> process(const cv::Mat &frame) const;

private:
  [[nodiscard]] cv::Mat subtract_row_means(const cv::Mat &frame) const;
  [[nodiscard]] std::vector<Target>
  extract_targets(const cv::Mat &residual, const cv::Mat &binary) const;

  DetectorConfig config_;
};

} // namespace irst
