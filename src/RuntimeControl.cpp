#include "RuntimeControl.hpp"

#include <condition_variable>
#include <mutex>

namespace irst {

bool wait_for_status_period(std::stop_token stop_token,
                            std::chrono::duration<double> period) {
  if (stop_token.stop_requested()) {
    return false;
  }

  std::condition_variable_any cv;
  std::mutex mutex;
  std::unique_lock lock{mutex};
  static_cast<void>(
      cv.wait_for(lock, stop_token, period, [] { return false; }));
  return !stop_token.stop_requested();
}

} // namespace irst
