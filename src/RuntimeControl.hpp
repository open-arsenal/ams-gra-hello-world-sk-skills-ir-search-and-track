#pragma once

#include <chrono>
#include <csignal>
#include <stop_token>
#include <thread>

namespace irst {

/// Async-signal-safe flag set when SIGTERM or SIGINT is received.
inline volatile std::sig_atomic_t g_shutdown_requested = 0;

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

/// Installs SIGTERM, SIGINT, and SIGPIPE handlers for cooperative shutdown
/// (including when executing as container PID 1).
void configure_runtime_signal_handling();

/// Returns true when SIGTERM or SIGINT has requested process shutdown.
[[nodiscard]] inline bool shutdown_requested() noexcept {
  return g_shutdown_requested != 0;
}

/// Resets the shutdown flag (intended for isolated unit tests).
inline void reset_shutdown_for_test() noexcept { g_shutdown_requested = 0; }

/// Sleeps up to `delay`, returning false early when shutdown is requested.
[[nodiscard]] bool
wait_for_runtime_retry(std::chrono::milliseconds delay) noexcept;

} // namespace irst
