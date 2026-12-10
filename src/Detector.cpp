#include "Detector.hpp"

#include <algorithm>
#include <cstdint>
#include <stdexcept>

#include <opencv2/core.hpp>
#include <opencv2/imgproc.hpp>

namespace irst {

Detector::Detector(DetectorConfig config) : config_(config) {
  cv::setNumThreads(1);
}

std::vector<Target> Detector::process(const cv::Mat &frame) const {
  if (frame.type() != CV_8UC1) {
    throw std::invalid_argument("Detector requires CV_8UC1 mono8 input");
  }

  const cv::Mat residual = subtract_row_means(frame);

  cv::Mat binary;
  cv::threshold(residual, binary, static_cast<double>(config_.threshold), 255.0,
                cv::THRESH_BINARY);

  return extract_targets(residual, binary);
}

cv::Mat Detector::subtract_row_means(const cv::Mat &frame) const {
  cv::Mat residual(frame.rows, frame.cols, CV_8UC1, cv::Scalar(0));

  for (int row = 0; row < frame.rows; ++row) {
    const auto *input = frame.ptr<std::uint8_t>(row);
    auto *output = residual.ptr<std::uint8_t>(row);

    int row_sum = 0;
    for (int col = 0; col < frame.cols; ++col) {
      row_sum += input[col];
    }

    const int row_mean = row_sum / frame.cols;
    for (int col = 0; col < frame.cols; ++col) {
      output[col] = static_cast<std::uint8_t>(
          std::max(0, static_cast<int>(input[col]) - row_mean));
    }
  }

  return residual;
}

std::vector<Target> Detector::extract_targets(const cv::Mat &residual,
                                              const cv::Mat &binary) const {
  if (config_.max_targets == 0U) {
    return {};
  }

  cv::Mat labels;
  cv::Mat stats;
  cv::Mat centroids;
  const int label_count = cv::connectedComponentsWithStats(
      binary, labels, stats, centroids, 8, CV_32S);

  std::vector<Target> targets;
  for (int label = 1; label < label_count; ++label) {
    const int area = stats.at<int>(label, cv::CC_STAT_AREA);
    if (area < config_.min_area || area > config_.max_area) {
      continue;
    }

    const int left = stats.at<int>(label, cv::CC_STAT_LEFT);
    const int top = stats.at<int>(label, cv::CC_STAT_TOP);
    const int width = stats.at<int>(label, cv::CC_STAT_WIDTH);
    const int height = stats.at<int>(label, cv::CC_STAT_HEIGHT);

    double weighted_row = 0.0;
    double weighted_col = 0.0;
    double total_weight = 0.0;
    std::uint8_t peak = 0;

    for (int row = top; row < top + height; ++row) {
      const auto *label_row = labels.ptr<int>(row);
      const auto *residual_row = residual.ptr<std::uint8_t>(row);
      for (int col = left; col < left + width; ++col) {
        if (label_row[col] != label) {
          continue;
        }

        const double weight = static_cast<double>(residual_row[col]);
        total_weight += weight;
        weighted_row += static_cast<double>(row) * weight;
        weighted_col += static_cast<double>(col) * weight;
        peak = std::max(peak, residual_row[col]);
      }
    }

    if (total_weight <= 0.0) {
      continue;
    }

    targets.push_back(Target{
        .row = weighted_row / total_weight,
        .col = weighted_col / total_weight,
        .area = area,
        .peak = peak,
    });
  }

  if (targets.size() > config_.max_targets) {
    std::sort(targets.begin(), targets.end(),
              [](const Target &lhs, const Target &rhs) {
                if (lhs.peak != rhs.peak) {
                  return lhs.peak > rhs.peak;
                }
                if (lhs.area != rhs.area) {
                  return lhs.area > rhs.area;
                }
                if (lhs.row != rhs.row) {
                  return lhs.row < rhs.row;
                }
                return lhs.col < rhs.col;
              });
    targets.resize(config_.max_targets);
  }

  std::sort(targets.begin(), targets.end(),
            [](const Target &lhs, const Target &rhs) {
              if (lhs.row == rhs.row) {
                return lhs.col < rhs.col;
              }
              return lhs.row < rhs.row;
            });
  return targets;
}

} // namespace irst
