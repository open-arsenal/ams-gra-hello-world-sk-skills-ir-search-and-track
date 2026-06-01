#include "Detector.hpp"

#include <algorithm>
#include <cstdint>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <vector>

#include <gtest/gtest.h>
#include <opencv2/core.hpp>

namespace {

cv::Mat background_frame() {
  cv::Mat frame(irst::kFrameHeight, irst::kFrameWidth, CV_8UC1);
  for (int row = 0; row < frame.rows; ++row) {
    auto *pixels = frame.ptr<std::uint8_t>(row);
    const auto value = static_cast<std::uint8_t>(20 + (row % 40));
    for (int col = 0; col < frame.cols; ++col) {
      pixels[col] = value;
    }
  }
  return frame;
}

void draw_hot_spot(cv::Mat &frame, int center_row, int center_col) {
  const std::vector<std::vector<std::uint8_t>> kernel{
      {80, 120, 80},
      {120, 220, 120},
      {80, 120, 80},
  };

  for (int kernel_row = 0; kernel_row < 3; ++kernel_row) {
    for (int kernel_col = 0; kernel_col < 3; ++kernel_col) {
      const int row = center_row + kernel_row - 1;
      const int col = center_col + kernel_col - 1;
      frame.at<std::uint8_t>(row, col) = kernel[kernel_row][kernel_col];
    }
  }
}

cv::Mat load_mono8_fixture(const std::string &filename) {
  const std::string path = std::string(TEST_FIXTURE_DIR) + "/" + filename;
  std::ifstream input(path, std::ios::binary);
  if (!input) {
    throw std::runtime_error("failed to open fixture: " + path);
  }

  const std::vector<std::uint8_t> data((std::istreambuf_iterator<char>(input)),
                                       std::istreambuf_iterator<char>());
  if (data.size() !=
      static_cast<std::size_t>(irst::kFrameWidth * irst::kFrameHeight)) {
    throw std::runtime_error("fixture has unexpected byte count: " + path);
  }

  cv::Mat frame(irst::kFrameHeight, irst::kFrameWidth, CV_8UC1);
  std::copy(data.begin(), data.end(), frame.data);
  return frame;
}

struct ExpectedTarget {
  std::string filename;
  double row;
  double col;
  int area;
  std::uint8_t peak;
};

void expect_target_near(const irst::Target &target,
                        const ExpectedTarget &expected) {
  EXPECT_NEAR(target.row, expected.row, 0.0001);
  EXPECT_NEAR(target.col, expected.col, 0.0001);
  EXPECT_EQ(target.area, expected.area);
  EXPECT_EQ(target.peak, expected.peak);
}

} // namespace

TEST(DetectorTest, DetectsSingleHotTargetInMono8Frame) {
  cv::Mat frame = background_frame();
  draw_hot_spot(frame, 81, 142);

  const irst::Detector detector(
      irst::DetectorConfig{.threshold = 40, .min_area = 1, .max_area = 25});
  const std::vector<irst::Target> targets = detector.process(frame);

  ASSERT_EQ(targets.size(), 1U);
  EXPECT_NEAR(targets.front().row, 81.0, 0.05);
  EXPECT_NEAR(targets.front().col, 142.0, 0.05);
  EXPECT_EQ(targets.front().area, 9);
  EXPECT_GT(targets.front().peak, 150);
}

TEST(DetectorTest, DetectsMultipleSeparatedHotTargets) {
  cv::Mat frame(irst::kFrameHeight, irst::kFrameWidth, CV_8UC1, cv::Scalar(0));
  draw_hot_spot(frame, 40, 50);
  draw_hot_spot(frame, 160, 250);

  const irst::Detector detector(
      irst::DetectorConfig{.threshold = 40, .min_area = 1, .max_area = 25});
  const std::vector<irst::Target> targets = detector.process(frame);

  ASSERT_EQ(targets.size(), 2U);
  EXPECT_NEAR(targets[0].row, 40.0, 0.05);
  EXPECT_NEAR(targets[0].col, 50.0, 0.05);
  EXPECT_EQ(targets[0].area, 9);
  EXPECT_GT(targets[0].peak, 200);

  EXPECT_NEAR(targets[1].row, 160.0, 0.05);
  EXPECT_NEAR(targets[1].col, 250.0, 0.05);
  EXPECT_EQ(targets[1].area, 9);
  EXPECT_GT(targets[1].peak, 200);
}

TEST(DetectorTest, ReturnsTargetsInRowThenColumnOrder) {
  cv::Mat frame(irst::kFrameHeight, irst::kFrameWidth, CV_8UC1, cv::Scalar(0));
  draw_hot_spot(frame, 100, 200);
  draw_hot_spot(frame, 50, 150);
  draw_hot_spot(frame, 100, 50);

  const irst::Detector detector(
      irst::DetectorConfig{.threshold = 40, .min_area = 1, .max_area = 25});
  const std::vector<irst::Target> targets = detector.process(frame);

  ASSERT_EQ(targets.size(), 3U);
  EXPECT_NEAR(targets[0].row, 50.0, 0.05);
  EXPECT_NEAR(targets[0].col, 150.0, 0.05);
  EXPECT_NEAR(targets[1].row, 100.0, 0.05);
  EXPECT_NEAR(targets[1].col, 50.0, 0.05);
  EXPECT_NEAR(targets[2].row, 100.0, 0.05);
  EXPECT_NEAR(targets[2].col, 200.0, 0.05);
}

TEST(DetectorTest, ReturnsNoTargetsForRowOnlyBackground) {
  const cv::Mat frame = background_frame();

  const irst::Detector detector(
      irst::DetectorConfig{.threshold = 40, .min_area = 1, .max_area = 25});
  const std::vector<irst::Target> targets = detector.process(frame);

  EXPECT_TRUE(targets.empty());
}

TEST(DetectorTest,
     DefaultThresholdRequiresResidualIntensityGreaterThanOneHundred) {
  cv::Mat frame(irst::kFrameHeight, irst::kFrameWidth, CV_8UC1, cv::Scalar(0));
  frame.at<std::uint8_t>(42, 17) = 100;

  const irst::Detector detector;
  EXPECT_TRUE(detector.process(frame).empty());

  frame.at<std::uint8_t>(42, 17) = 101;
  const std::vector<irst::Target> targets = detector.process(frame);

  ASSERT_EQ(targets.size(), 1U);
  EXPECT_DOUBLE_EQ(targets.front().row, 42.0);
  EXPECT_DOUBLE_EQ(targets.front().col, 17.0);
  EXPECT_EQ(targets.front().peak, 101);
}

TEST(DetectorTest, AppliesConfiguredAreaLimits) {
  cv::Mat frame(irst::kFrameHeight, irst::kFrameWidth, CV_8UC1, cv::Scalar(0));
  frame.at<std::uint8_t>(10, 10) = 200;
  frame.at<std::uint8_t>(10, 11) = 200;
  frame.at<std::uint8_t>(11, 10) = 200;
  frame.at<std::uint8_t>(11, 11) = 200;

  const irst::Detector below_minimum(
      irst::DetectorConfig{.threshold = 40, .min_area = 5, .max_area = 25});
  EXPECT_TRUE(below_minimum.process(frame).empty());

  const irst::Detector above_maximum(
      irst::DetectorConfig{.threshold = 40, .min_area = 1, .max_area = 3});
  EXPECT_TRUE(above_maximum.process(frame).empty());

  const irst::Detector accepted(
      irst::DetectorConfig{.threshold = 40, .min_area = 4, .max_area = 4});
  const std::vector<irst::Target> targets = accepted.process(frame);

  ASSERT_EQ(targets.size(), 1U);
  EXPECT_EQ(targets.front().area, 4);
}

TEST(DetectorTest, ComputesIntensityWeightedCentroid) {
  cv::Mat frame(irst::kFrameHeight, irst::kFrameWidth, CV_8UC1, cv::Scalar(0));
  frame.at<std::uint8_t>(10, 20) = 100;
  frame.at<std::uint8_t>(10, 21) = 200;

  const irst::Detector detector(
      irst::DetectorConfig{.threshold = 40, .min_area = 1, .max_area = 25});
  const std::vector<irst::Target> targets = detector.process(frame);

  ASSERT_EQ(targets.size(), 1U);
  EXPECT_DOUBLE_EQ(targets.front().row, 10.0);
  EXPECT_NEAR(targets.front().col, 20.6667, 0.0001);
  EXPECT_EQ(targets.front().area, 2);
  EXPECT_EQ(targets.front().peak, 200);
}

TEST(DetectorTest, DetectsOnlyVisuallyConfirmedTargetsInMono8Fixtures) {
  const irst::Detector detector(
      irst::DetectorConfig{.threshold = 40, .min_area = 25, .max_area = 100});

  EXPECT_TRUE(
      detector.process(load_mono8_fixture("frame_000_320x200.mono8")).empty());

  const std::vector<ExpectedTarget> expected_targets{
      ExpectedTarget{"frame_001_320x200.mono8", 110.6749, 143.3594, 50, 176},
      ExpectedTarget{"frame_002_320x200.mono8", 94.8142, 156.4231, 45, 233},
      ExpectedTarget{"frame_003_320x200.mono8", 108.3109, 150.6142, 45, 172},
      ExpectedTarget{"frame_004_320x200.mono8", 100.6194, 130.6026, 51, 173},
  };

  for (const ExpectedTarget &expected : expected_targets) {
    const std::vector<irst::Target> targets =
        detector.process(load_mono8_fixture(expected.filename));

    ASSERT_EQ(targets.size(), 1U) << expected.filename;
    expect_target_near(targets.front(), expected);
  }
}

TEST(DetectorTest, ProcessesDifferentFrameDimensions) {
  cv::Mat frame(480, 640, CV_8UC1, cv::Scalar(0));
  draw_hot_spot(frame, 240, 320);

  const irst::Detector detector(
      irst::DetectorConfig{.threshold = 40, .min_area = 1, .max_area = 25});
  const std::vector<irst::Target> targets = detector.process(frame);

  ASSERT_EQ(targets.size(), 1U);
  EXPECT_NEAR(targets.front().row, 240.0, 0.05);
  EXPECT_NEAR(targets.front().col, 320.0, 0.05);
  EXPECT_EQ(targets.front().area, 9);
  EXPECT_GT(targets.front().peak, 200);
}

TEST(DetectorTest, RejectsUnsupportedPixelType) {
  const cv::Mat frame(irst::kFrameHeight, irst::kFrameWidth, CV_8UC3,
                      cv::Scalar(0, 0, 0));
  const irst::Detector detector;

  EXPECT_THROW(static_cast<void>(detector.process(frame)),
               std::invalid_argument);
}
