#pragma once

namespace irst {

/// Fixed field-of-view parameters used to project pixel coordinates to
/// line-of-sight angles.
struct AngleMapperConfig {
  /// Horizontal field of view in radians.
  double horizontal_fov_rad = 0.0;

  /// Vertical field of view in radians.
  double vertical_fov_rad = 0.0;
};

/// Width and height for the frame containing a pixel coordinate.
struct FrameSize {
  /// Frame width in pixels.
  int width = 0;

  /// Frame height in pixels.
  int height = 0;
};

/// Pixel coordinate in row/column image space.
struct PixelCoordinate {
  /// Pixel row coordinate. Row values increase downward.
  double row = 0.0;

  /// Pixel column coordinate. Column values increase to the right.
  double col = 0.0;
};

/// Line-of-sight angles relative to sensor boresight.
struct LineOfSightAngles {
  /// Azimuth angle in radians. Positive values point right of boresight.
  double azimuth_rad = 0.0;

  /// Elevation angle in radians. Positive values point above boresight.
  double elevation_rad = 0.0;
};

/// Projects pixel coordinates to angle-only line-of-sight measurements.
class AngleMapper {
public:
  /// Creates a mapper for the supplied fixed field of view.
  ///
  /// Throws std::invalid_argument when either field of view is not finite or is
  /// not positive.
  explicit AngleMapper(AngleMapperConfig config);

  /// Maps a pixel coordinate to azimuth/elevation angles for the supplied frame
  /// size.
  ///
  /// The boresight is derived from the frame size as `((width - 1) / 2, (height
  /// - 1) / 2)`. Throws std::invalid_argument when the frame width or height is
  /// less than 2 pixels.
  [[nodiscard]] LineOfSightAngles map(PixelCoordinate pixel,
                                      FrameSize frame) const;

private:
  AngleMapperConfig config_;
};

} // namespace irst
