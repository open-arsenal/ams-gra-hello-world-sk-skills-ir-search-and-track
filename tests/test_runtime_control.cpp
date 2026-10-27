#include "RuntimeControl.hpp"

#include <chrono>
#include <future>
#include <thread>

#include <gtest/gtest.h>

TEST(RuntimeControlTest, StatusPeriodWaitReturnsTrueAfterElapsedPeriod) {
  const auto start = std::chrono::steady_clock::now();

  const bool elapsed = irst::wait_for_status_period(
      std::stop_token{}, std::chrono::milliseconds{1});

  EXPECT_TRUE(elapsed);
  EXPECT_GE(std::chrono::steady_clock::now() - start,
            std::chrono::milliseconds{1});
}

TEST(RuntimeControlTest, StatusPeriodWaitReturnsPromptlyWhenStopped) {
  std::promise<bool> result_promise;
  std::future<bool> result = result_promise.get_future();

  std::jthread worker([&](std::stop_token stop_token) {
    result_promise.set_value(
        irst::wait_for_status_period(stop_token, std::chrono::seconds{30}));
  });

  std::this_thread::sleep_for(std::chrono::milliseconds{20});
  const auto stop_started = std::chrono::steady_clock::now();
  worker.request_stop();
  worker.join();

  EXPECT_FALSE(result.get());
  EXPECT_LT(std::chrono::steady_clock::now() - stop_started,
            std::chrono::milliseconds{250});
}

TEST(RuntimeControlTest, StatusPeriodWaitHandlesStopNearPeriodExpiry) {
  for (int iteration = 0; iteration < 100; ++iteration) {
    std::promise<bool> result_promise;
    std::future<bool> result = result_promise.get_future();

    std::jthread worker([&](std::stop_token stop_token) {
      result_promise.set_value(irst::wait_for_status_period(
          stop_token, std::chrono::milliseconds{1}));
    });

    std::this_thread::sleep_for(std::chrono::milliseconds{1});
    worker.request_stop();
    worker.join();

    ASSERT_EQ(result.wait_for(std::chrono::milliseconds{1}),
              std::future_status::ready);
  }
}

TEST(RuntimeControlTest, StopAndJoinTerminatesAndIsIdempotent) {
  std::jthread worker([](std::stop_token stop_token) {
    while (!stop_token.stop_requested()) {
      std::this_thread::yield();
    }
  });

  EXPECT_TRUE(worker.joinable());
  EXPECT_NO_THROW(irst::stop_and_join(worker));
  EXPECT_FALSE(worker.joinable());

  // Verify non-joinable idempotency (prevents std::system_error in catch
  // blocks)
  EXPECT_NO_THROW(irst::stop_and_join(worker));
}
