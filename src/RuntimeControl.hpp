#pragma once

#include <chrono>
#include <stop_token>
#include <thread>

namespace irst {

/// Waits for one status-publication period or until stop is requested.
///
/// Returns true when the full period elapsed. Returns false when cancellation
/// interrupted the wait before the period elapsed.
[[nodiscard]] bool wait_for_status_period(std::stop_token stop_token,
                                          std::chrono::duration<double> period);

/// Requests cooperative stop on thread and blocks until execution completes.
///
/// Ensures that background workers finish active tasks and no subsequent
/// status heartbeats or messages can be published concurrently.
void stop_and_join(std::jthread &thread);

} // namespace irst
