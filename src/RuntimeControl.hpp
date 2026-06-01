#pragma once

#include <chrono>
#include <stop_token>

namespace irst {

/// Waits for one status-publication period or until stop is requested.
///
/// Returns true when the full period elapsed. Returns false when cancellation
/// interrupted the wait before the period elapsed.
[[nodiscard]] bool wait_for_status_period(std::stop_token stop_token,
                                          std::chrono::duration<double> period);

} // namespace irst
