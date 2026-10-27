#include "../scripts/owp_fixture.hpp"

#include <filesystem>
#include <future>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include <gtest/gtest.h>

namespace {

TEST(CaptureFileTest, EscapesSpecialCharacters) {
  EXPECT_EQ(irst::json_escape("hello\n\"world\"\\"),
            "hello\\n\\\"world\\\"\\\\");
}

TEST(CaptureFileLifetimeTest, PreservesCaptureFileAcrossEarlyScopeExit) {
  const auto temp_path =
      std::filesystem::temp_directory_path() / "test_capture_lifetime.jsonl";
  std::filesystem::remove(temp_path);

  std::weak_ptr<irst::CaptureFile> weak_capture;
  std::promise<void> scope_exited;
  std::future<void> scope_exited_future = scope_exited.get_future();
  std::promise<void> worker_ready;
  std::future<void> worker_ready_future = worker_ready.get_future();

  std::thread worker;

  // Simulate fixture accept loop scope
  {
    auto capture = std::make_shared<irst::CaptureFile>(temp_path.string());
    weak_capture = capture;

    // Worker session receives shared ownership by value
    worker = std::thread([capture, &worker_ready, &scope_exited_future]() {
      worker_ready.set_value();
      scope_exited_future.wait();
      // Outer scope has exited and destroyed its shared_ptr.
      // Worker's capture pointer must remain valid and operational.
      capture->append("session_frame_data");
    });

    worker_ready_future.wait();
    // Exiting this block destroys the fixture accept loop's shared_ptr
  }

  // Outer reference is released; worker still retains active reference
  EXPECT_EQ(weak_capture.use_count(), 1);

  // Unblock worker and wait for session completion
  scope_exited.set_value();
  worker.join();

  // All session threads completed; CaptureFile instance cleanly destroyed
  EXPECT_TRUE(weak_capture.expired());
  EXPECT_TRUE(std::filesystem::exists(temp_path));

  std::filesystem::remove(temp_path);
}

TEST(CaptureFileLifetimeTest,
     ConcurrentWorkersSafelyAppendAcrossOuterScopeTeardown) {
  const auto temp_path =
      std::filesystem::temp_directory_path() / "test_capture_concurrent.jsonl";
  std::filesystem::remove(temp_path);

  std::weak_ptr<irst::CaptureFile> weak_capture;
  std::promise<void> start_append;
  std::shared_future<void> start_future = start_append.get_future().share();

  constexpr std::size_t kWorkerCount = 4;
  std::vector<std::promise<void>> workers_ready(kWorkerCount);
  std::vector<std::thread> workers;
  workers.reserve(kWorkerCount);

  {
    auto capture = std::make_shared<irst::CaptureFile>(temp_path.string());
    weak_capture = capture;

    for (std::size_t i = 0; i < kWorkerCount; ++i) {
      workers.emplace_back(
          [capture, &ready = workers_ready[i], start_future, i]() {
            ready.set_value();
            start_future.wait();
            capture->append("frame_" + std::to_string(i));
          });
    }

    for (auto &ready : workers_ready) {
      ready.get_future().wait();
    }
    // Outer fixture scope terminates
  }

  EXPECT_EQ(weak_capture.use_count(), static_cast<long>(kWorkerCount));

  start_append.set_value();
  for (auto &worker : workers) {
    worker.join();
  }

  EXPECT_TRUE(weak_capture.expired());
  EXPECT_TRUE(std::filesystem::exists(temp_path));

  std::filesystem::remove(temp_path);
}

} // namespace
