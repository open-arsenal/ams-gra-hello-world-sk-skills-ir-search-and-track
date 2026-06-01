#include "AngleMapper.hpp"

#include <numbers>
#include <stdexcept>

#include <gtest/gtest.h>

namespace {

constexpr double kTolerance = 1.0e-12;

} // namespace

TEST(AngleMapperTest, MapsBoresightMidpointToZeroAngles) {
  const irst::AngleMapper mapper(irst::AngleMapperConfig{
      .horizontal_fov_rad = std::numbers::pi,
      .vertical_fov_rad = std::numbers::pi / 2.0,
  });

  const irst::LineOfSightAngles angles =
      mapper.map(irst::PixelCoordinate{.row = 99.5, .col = 159.5},
                 irst::FrameSize{.width = 320, .height = 200});

  EXPECT_NEAR(angles.azimuth_rad, 0.0, kTolerance);
  EXPECT_NEAR(angles.elevation_rad, 0.0, kTolerance);
}

TEST(AngleMapperTest, MapsHorizontalEdgesToConfiguredFovBoundaries) {
  const irst::AngleMapper mapper(irst::AngleMapperConfig{
      .horizontal_fov_rad = std::numbers::pi,
      .vertical_fov_rad = std::numbers::pi / 2.0,
  });

  const irst::LineOfSightAngles left_edge =
      mapper.map(irst::PixelCoordinate{.row = 99.5, .col = 0.0},
                 irst::FrameSize{.width = 320, .height = 200});
  const irst::LineOfSightAngles right_edge =
      mapper.map(irst::PixelCoordinate{.row = 99.5, .col = 319.0},
                 irst::FrameSize{.width = 320, .height = 200});

  EXPECT_NEAR(left_edge.azimuth_rad, -std::numbers::pi / 2.0, kTolerance);
  EXPECT_NEAR(left_edge.elevation_rad, 0.0, kTolerance);
  EXPECT_NEAR(right_edge.azimuth_rad, std::numbers::pi / 2.0, kTolerance);
  EXPECT_NEAR(right_edge.elevation_rad, 0.0, kTolerance);
}

TEST(AngleMapperTest, MapsVerticalEdgesWithPositiveElevationUp) {
  const irst::AngleMapper mapper(irst::AngleMapperConfig{
      .horizontal_fov_rad = std::numbers::pi,
      .vertical_fov_rad = std::numbers::pi / 2.0,
  });

  const irst::LineOfSightAngles top_edge =
      mapper.map(irst::PixelCoordinate{.row = 0.0, .col = 159.5},
                 irst::FrameSize{.width = 320, .height = 200});
  const irst::LineOfSightAngles bottom_edge =
      mapper.map(irst::PixelCoordinate{.row = 199.0, .col = 159.5},
                 irst::FrameSize{.width = 320, .height = 200});

  EXPECT_NEAR(top_edge.azimuth_rad, 0.0, kTolerance);
  EXPECT_NEAR(top_edge.elevation_rad, std::numbers::pi / 4.0, kTolerance);
  EXPECT_NEAR(bottom_edge.azimuth_rad, 0.0, kTolerance);
  EXPECT_NEAR(bottom_edge.elevation_rad, -std::numbers::pi / 4.0, kTolerance);
}

TEST(AngleMapperTest, MapsCornersToBothFovBoundaries) {
  const irst::AngleMapper mapper(irst::AngleMapperConfig{
      .horizontal_fov_rad = std::numbers::pi,
      .vertical_fov_rad = std::numbers::pi / 2.0,
  });

  const irst::LineOfSightAngles top_left =
      mapper.map(irst::PixelCoordinate{.row = 0.0, .col = 0.0},
                 irst::FrameSize{.width = 320, .height = 200});
  const irst::LineOfSightAngles bottom_right =
      mapper.map(irst::PixelCoordinate{.row = 199.0, .col = 319.0},
                 irst::FrameSize{.width = 320, .height = 200});

  EXPECT_NEAR(top_left.azimuth_rad, -std::numbers::pi / 2.0, kTolerance);
  EXPECT_NEAR(top_left.elevation_rad, std::numbers::pi / 4.0, kTolerance);
  EXPECT_NEAR(bottom_right.azimuth_rad, std::numbers::pi / 2.0, kTolerance);
  EXPECT_NEAR(bottom_right.elevation_rad, -std::numbers::pi / 4.0, kTolerance);
}

TEST(AngleMapperTest, UsesFrameSizeSuppliedWithEachMappingCall) {
  const irst::AngleMapper mapper(irst::AngleMapperConfig{
      .horizontal_fov_rad = 2.0,
      .vertical_fov_rad = 1.0,
  });

  const irst::LineOfSightAngles upper_left =
      mapper.map(irst::PixelCoordinate{.row = 0.0, .col = 0.0},
                 irst::FrameSize{.width = 4, .height = 2});
  const irst::LineOfSightAngles lower_right =
      mapper.map(irst::PixelCoordinate{.row = 1.0, .col = 3.0},
                 irst::FrameSize{.width = 4, .height = 2});

  EXPECT_NEAR(upper_left.azimuth_rad, -1.0, kTolerance);
  EXPECT_NEAR(upper_left.elevation_rad, 0.5, kTolerance);
  EXPECT_NEAR(lower_right.azimuth_rad, 1.0, kTolerance);
  EXPECT_NEAR(lower_right.elevation_rad, -0.5, kTolerance);
}

TEST(AngleMapperTest, RejectsUnsupportedFrameDimensions) {
  const irst::AngleMapper mapper(irst::AngleMapperConfig{
      .horizontal_fov_rad = 1.0,
      .vertical_fov_rad = 1.0,
  });

  EXPECT_THROW(static_cast<void>(
                   mapper.map(irst::PixelCoordinate{.row = 0.0, .col = 0.0},
                              irst::FrameSize{.width = 1, .height = 2})),
               std::invalid_argument);
  EXPECT_THROW(static_cast<void>(
                   mapper.map(irst::PixelCoordinate{.row = 0.0, .col = 0.0},
                              irst::FrameSize{.width = 2, .height = 1})),
               std::invalid_argument);
}

TEST(AngleMapperTest, RejectsInvalidConfiguredFovValues) {
  EXPECT_THROW(irst::AngleMapper(irst::AngleMapperConfig{
                   .horizontal_fov_rad = 0.0, .vertical_fov_rad = 1.0}),
               std::invalid_argument);
  EXPECT_THROW(irst::AngleMapper(irst::AngleMapperConfig{
                   .horizontal_fov_rad = 1.0, .vertical_fov_rad = -1.0}),
               std::invalid_argument);
}
