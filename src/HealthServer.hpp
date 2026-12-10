#pragma once

#include <atomic>
#include <chrono>
#include <cstdint>
#include <string>
#include <thread>

namespace irst {

/// Default operational HTTP health port for ir-search-and-track.
inline constexpr std::uint16_t kDefaultHealthPort = 21328;

/// Resolve the configured health listener port from IR_SEARCH_SKILL_HEALTH_PORT
/// or default.
[[nodiscard]] std::uint16_t resolve_health_port() noexcept;

/// Resolve the configured health listener IPv4 bind address from
/// IR_SEARCH_SKILL_HEALTH_ADDRESS or 127.0.0.1.
[[nodiscard]] std::string resolve_health_bind_address();

/// Execute a synchronous HTTP GET /health self-probe against 127.0.0.1:port.
[[nodiscard]] bool run_self_health_check(std::uint16_t port) noexcept;

/// Minimal operational HTTP server exposing /health, /ready, and /status.
class HealthServer {
public:
  /// Constructs a health HTTP server bound to `bind_address` and `port`.
  HealthServer(std::string bind_address, std::uint16_t port,
               std::string service_name = "ir-search-and-track-skill");
  /// Stops the background listener thread and closes the listening socket.
  ~HealthServer();

  HealthServer(const HealthServer &) = delete;
  HealthServer &operator=(const HealthServer &) = delete;

  /// Binds the TCP socket and starts serving health HTTP requests.
  void start();
  /// Stops serving requests and joins the listener thread.
  void stop() noexcept;
  /// Updates the readiness state reported by `/ready` and `/status`.
  void set_ready(bool ready) noexcept;
  /// Returns the actual bound TCP port (useful when started with port `0`).
  [[nodiscard]] std::uint16_t bound_port() const noexcept {
    return bound_port_;
  }

private:
  void serve_loop() noexcept;
  void handle_client(int client_fd) const noexcept;

  std::string bind_address_;
  std::uint16_t requested_port_;
  std::uint16_t bound_port_{0};
  std::string service_name_;
  std::chrono::steady_clock::time_point started_at_;
  int listen_fd_{-1};
  std::atomic<bool> ready_{false};
  std::atomic<bool> stop_requested_{false};
  std::thread worker_;
};

} // namespace irst
