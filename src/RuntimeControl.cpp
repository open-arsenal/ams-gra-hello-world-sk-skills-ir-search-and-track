#include "RuntimeControl.hpp"

#include <algorithm>
#include <condition_variable>
#include <csignal>
#include <mutex>
#include <stdexcept>
#include <thread>

namespace irst {
namespace {

extern "C" void handle_shutdown_signal(int /*signum*/) noexcept {
  g_shutdown_requested = 1;
}

} // namespace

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

void stop_and_join(std::jthread &thread) {
  thread.request_stop();
  if (thread.joinable()) {
    thread.join();
  }
}

void configure_runtime_signal_handling() {
  if (std::signal(SIGPIPE, SIG_IGN) == SIG_ERR) {
    throw std::runtime_error("failed to ignore SIGPIPE");
  }
  struct sigaction action{};
  action.sa_handler = handle_shutdown_signal;
  sigemptyset(&action.sa_mask);
  action.sa_flags = 0;
  if (sigaction(SIGTERM, &action, nullptr) != 0) {
    throw std::runtime_error("failed to install SIGTERM handler");
  }
  if (sigaction(SIGINT, &action, nullptr) != 0) {
    throw std::runtime_error("failed to install SIGINT handler");
  }
}

bool wait_for_runtime_retry(const std::chrono::milliseconds delay) noexcept {
  const auto deadline = std::chrono::steady_clock::now() + delay;
  while (!shutdown_requested()) {
    const auto now = std::chrono::steady_clock::now();
    if (now >= deadline) {
      return true;
    }
    const auto remaining =
        std::chrono::duration_cast<std::chrono::milliseconds>(deadline - now);
    std::this_thread::sleep_for(
        std::min(remaining, std::chrono::milliseconds{50}));
  }
  return false;
}

} // namespace irst
