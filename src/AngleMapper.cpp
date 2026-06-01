#include "AngleMapper.hpp"

#include <cmath>
#include <stdexcept>

namespace irst {

AngleMapper::AngleMapper(AngleMapperConfig config) : config_(config) {
  if (!std::isfinite(config_.horizontal_fov_rad) ||
      config_.horizontal_fov_rad <= 0.0) {
    throw std::invalid_argument(
        "horizontal field of view must be finite and positive");
  }
  if (!std::isfinite(config_.vertical_fov_rad) ||
      config_.vertical_fov_rad <= 0.0) {
    throw std::invalid_argument(
        "vertical field of view must be finite and positive");
  }
}

LineOfSightAngles AngleMapper::map(PixelCoordinate pixel,
                                   FrameSize frame) const {
  if (frame.width < 2) {
    throw std::invalid_argument("frame width must be at least 2 pixels");
  }
  if (frame.height < 2) {
    throw std::invalid_argument("frame height must be at least 2 pixels");
  }

  const double center_col = (static_cast<double>(frame.width) - 1.0) / 2.0;
  const double center_row = (static_cast<double>(frame.height) - 1.0) / 2.0;

  return LineOfSightAngles{
      .azimuth_rad = (pixel.col - center_col) * config_.horizontal_fov_rad /
                     (static_cast<double>(frame.width) - 1.0),
      .elevation_rad = (center_row - pixel.row) * config_.vertical_fov_rad /
                       (static_cast<double>(frame.height) - 1.0),
  };
}

} // namespace irst
