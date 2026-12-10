#include "Application.hpp"

#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <memory>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include "ImageFrameQueue.hpp"
#include "Logging.hpp"
#include <irmel/library/irmel-types/Buffer.h>
#include <spdlog/sinks/ostream_sink.h>
#include <spdlog/spdlog.h>

namespace {

constexpr std::string_view kPositionReport = R"json(
{
  "PositionReport": {
    "SecurityInformation": {
      "Classification": "U",
      "OwnerProducer": [
        {
          "GovernmentIdentifier": "USA"
        }
      ]
    },
    "MessageHeader": {
      "SystemID": {
        "UUID": "550e8400-e29b-41d4-a716-446655440000"
      },
      "Timestamp": "2026-01-01T00:00:00Z",
      "SchemaVersion": "002.5.0",
      "Mode": "LIVE"
    },
    "MessageData": {
      "SystemID": {
        "UUID": "550e8400-e29b-41d4-a716-446655440000"
      },
      "Source": "ACTUAL",
      "CurrentOperatingDomain": "AIR",
      "InertialState": {
        "Position": {
          "Latitude": 1.0,
          "Longitude": 2.0,
          "Altitude": 3000.0,
          "Timestamp": "2026-01-01T00:00:00Z"
        }
      }
    }
  }
}
)json";

class ScopedEnv {
public:
  ScopedEnv(const char *name, const char *value) : name_(name) {
    if (const char *current = std::getenv(name); current != nullptr) {
      had_value_ = true;
      old_value_ = current;
    }
    if (value == nullptr) {
      ::unsetenv(name);
    } else {
      ::setenv(name, value, 1);
    }
  }

  ~ScopedEnv() {
    if (had_value_) {
      ::setenv(name_.c_str(), old_value_.c_str(), 1);
    } else {
      ::unsetenv(name_.c_str());
    }
  }

  ScopedEnv(const ScopedEnv &) = delete;
  ScopedEnv &operator=(const ScopedEnv &) = delete;

private:
  std::string name_;
  bool had_value_ = false;
  std::string old_value_;
};

class RecordingC2Client final : public irst::DataC2Client {
public:
  void connect_and_subscribe() override {}

  [[nodiscard]] bool receive_once() override { return false; }

  void publish_observation_measurement_report(
      const nlohmann::json &report) override {
    published_reports.push_back(report);
  }

  void publish_service_status(const nlohmann::json &status) override {
    published_statuses.push_back(status);
  }

  [[nodiscard]] std::optional<nlohmann::json>
  latest_position_report() const override {
    return latest_position;
  }

  void close() override {}

  std::optional<nlohmann::json> latest_position;
  std::vector<nlohmann::json> published_reports;
  std::vector<nlohmann::json> published_statuses;
};

class DummyChannel : public ams::iface::irmel::Channel {
public:
  ams::iface::mel::RequestFor<ams::iface::irmel::Return>
  sendKeepAliveRep() override {
    throw std::logic_error("not impl");
  }
  ams::iface::mel::RequestFor<ams::iface::irmel::ChannelCommsTestRep>
  send(ams::iface::irmel::ChannelCommsTestReq) override {
    throw std::logic_error("not impl");
  }
  ams::iface::irmel::Return
  registerBuffer(std::shared_ptr<ams::iface::irmel::Buffer>) override {
    return ams::iface::irmel::Return::Success;
  }
  ams::iface::irmel::Return
  unregisterBuffer(std::shared_ptr<ams::iface::irmel::Buffer>) override {
    return ams::iface::irmel::Return::Success;
  }
  ams::iface::irmel::Return enable() override {
    return ams::iface::irmel::Return::Success;
  }
  ams::iface::irmel::Return disable() override {
    return ams::iface::irmel::Return::Success;
  }
  ams::iface::irmel::ChannelCapability getCapabilities() const override {
    throw std::logic_error("not impl");
  }
  ams::iface::irmel::Return registerMetadataCallback(
      std::function<void(ams::iface::irmel::Channel &,
                         const ams::iface::irmel::ChannelCommsTestRep *const)>)
      override {
    return ams::iface::irmel::Return::Success;
  }
};

class FakeBuffer : public ams::iface::irmel::Buffer {
public:
  FakeBuffer(std::vector<std::uint8_t> data,
             std::optional<std::int64_t> reported_size = std::nullopt,
             bool null_image_address = false)
      : payload_(std::move(data)),
        reported_size_(
            reported_size.value_or(static_cast<std::int64_t>(payload_.size()))),
        null_image_address_(null_image_address) {}

  ams::iface::irmel::Return init(void * /*addr*/, const size_t /*sz*/,
                                 const int64_t /*ctx*/) override {
    return ams::iface::irmel::Return::Success;
  }
  void *getBufferAddress() const override { return nullptr; }
  void *getImageAddress() const override {
    if (null_image_address_) {
      return nullptr;
    }
    return const_cast<void *>(static_cast<const void *>(payload_.data()));
  }
  int64_t getSize() const override { return reported_size_; }
  int64_t getContext() const override { return 0; }
  ams::iface::irmel::Return release() override {
    return ams::iface::irmel::Return::Success;
  }
  ams::iface::irmel::Return getFlags(
      std::vector<ams::iface::irmel::BufferFlag> & /*flags*/) const override {
    return ams::iface::irmel::Return::Success;
  }
  void addFlag(ams::iface::irmel::BufferFlag /*flag*/) override {}
  void setFlags(
      const std::vector<ams::iface::irmel::BufferFlag> & /*flags*/) override {}

private:
  std::vector<std::uint8_t> payload_;
  std::int64_t reported_size_ = 0;
  bool null_image_address_ = false;
};

void send_frame_with_buffer(irst::ImageFrameQueue &queue,
                            std::shared_ptr<ams::iface::irmel::Buffer> buffer,
                            std::uint32_t width = irst::kFrameWidth,
                            std::uint32_t height = irst::kFrameHeight,
                            ams::iface::irmel::PixelFormat format =
                                ams::iface::irmel::PixelFormat::Mono,
                            std::uint32_t bits_per_pixel = 8) {
  DummyChannel channel;
  ams::iface::irmel::FrameHeader header;
  header.setFormat(format);
  header.setBitsPerPixel(bits_per_pixel);
  header.setWidth(width);
  header.setHeight(height);
  queue.onImage(channel, header, std::move(buffer));
}

void send_frame(irst::ImageFrameQueue &queue,
                const std::vector<std::uint8_t> &payload,
                std::uint32_t width = irst::kFrameWidth,
                std::uint32_t height = irst::kFrameHeight,
                ams::iface::irmel::PixelFormat format =
                    ams::iface::irmel::PixelFormat::Mono,
                std::uint32_t bits_per_pixel = 8) {
  send_frame_with_buffer(queue, std::make_shared<FakeBuffer>(payload), width,
                         height, format, bits_per_pixel);
}

} // namespace

TEST(ApplicationTest,
     SkipsPublishingDetectedTargetsUntilPositionReportIsAvailable) {
  irst::ImageFrameQueue queue;
  auto c2_client = std::make_shared<RecordingC2Client>();
  irst::Application application(
      irst::Detector(
          irst::DetectorConfig{.threshold = 40, .min_area = 1, .max_area = 4}),
      irst::AngleMapper(irst::AngleMapperConfig{.horizontal_fov_rad = 2.0,
                                                .vertical_fov_rad = 1.0}),
      queue, c2_client, "002.5.0");

  std::vector<std::uint8_t> payload(irst::kFrameByteCount, 0U);
  payload[91U * static_cast<std::size_t>(irst::kFrameWidth) + 144U] = 220U;
  send_frame(queue, payload);

  EXPECT_EQ(application.process_one_frame(), 0U);
  EXPECT_TRUE(c2_client->published_reports.empty());
}

TEST(ApplicationTest, PublishesOneReportForAllDetectedTargetsInAFrame) {
  irst::ImageFrameQueue queue;
  auto c2_client = std::make_shared<RecordingC2Client>();
  c2_client->latest_position = nlohmann::json::parse(kPositionReport);
  irst::Application application(
      irst::Detector(
          irst::DetectorConfig{.threshold = 40, .min_area = 1, .max_area = 4}),
      irst::AngleMapper(irst::AngleMapperConfig{.horizontal_fov_rad = 2.0,
                                                .vertical_fov_rad = 1.0}),
      queue, c2_client, "002.5.0");

  std::vector<std::uint8_t> payload(irst::kFrameByteCount, 0U);
  payload[10U * static_cast<std::size_t>(irst::kFrameWidth) + 20U] = 220U;
  payload[110U * static_cast<std::size_t>(irst::kFrameWidth) + 220U] = 230U;
  send_frame(queue, payload);

  EXPECT_EQ(application.process_one_frame(), 2U);
  ASSERT_EQ(c2_client->published_reports.size(), 1U);

  const auto &measurements = c2_client->published_reports.front()
                                 .at("ObservationMeasurementReport")
                                 .at("MessageData")
                                 .at("ObservationMeasurement")
                                 .at(0)
                                 .at("Measurements");
  ASSERT_EQ(measurements.size(), 2U);
  // Since timestamp is now generated internally, just verify it exists and is a
  // string
  EXPECT_TRUE(measurements.at(0).at("Timestamp").is_string());
  EXPECT_FALSE(measurements.at(0).at("Timestamp").get<std::string>().empty());
  EXPECT_EQ(measurements.at(0)
                .at("MeasurementKinematics")
                .at("LOS_AzEl")
                .at("Reference"),
            "BODY");
  EXPECT_TRUE(measurements.at(0).contains("ReferenceKinematics"));
  EXPECT_EQ(measurements.at(0)
                .at("ReferenceKinematics")
                .at("Kinematics")
                .at("PlatformKinematics")
                .at("Position")
                .at("FixedPoint")
                .at("Latitude"),
            1.0);
}

TEST(ApplicationTest, SkipsUnsupportedFrameFormatWithoutPublishing) {
  irst::ImageFrameQueue queue;
  auto c2_client = std::make_shared<RecordingC2Client>();
  c2_client->latest_position = nlohmann::json::parse(kPositionReport);
  irst::Application application(
      irst::Detector(
          irst::DetectorConfig{.threshold = 40, .min_area = 1, .max_area = 4}),
      irst::AngleMapper(irst::AngleMapperConfig{.horizontal_fov_rad = 2.0,
                                                .vertical_fov_rad = 1.0}),
      queue, c2_client, "002.5.0");

  send_frame(queue, std::vector<std::uint8_t>{}, irst::kFrameWidth,
             irst::kFrameHeight, ams::iface::irmel::PixelFormat::RGB, 24);

  EXPECT_EQ(application.process_one_frame(), 0U);
  EXPECT_TRUE(c2_client->published_reports.empty());
}

TEST(ApplicationTest, ReportsUnsupportedFrameAsInvalidFrame) {
  irst::ImageFrameQueue queue;
  auto c2_client = std::make_shared<RecordingC2Client>();
  irst::Application application(
      irst::Detector(
          irst::DetectorConfig{.threshold = 40, .min_area = 1, .max_area = 4}),
      irst::AngleMapper(irst::AngleMapperConfig{.horizontal_fov_rad = 2.0,
                                                .vertical_fov_rad = 1.0}),
      queue, c2_client, "002.5.0");

  send_frame(queue, std::vector<std::uint8_t>{}, irst::kFrameWidth,
             irst::kFrameHeight, ams::iface::irmel::PixelFormat::RGB, 24);

  const std::optional<irst::FrameProcessingResult> result =
      application.process_one_frame_result_for(std::chrono::milliseconds{1});
  ASSERT_TRUE(result.has_value());
  EXPECT_FALSE(result->valid_frame);
  EXPECT_EQ(result->published_measurements, 0U);
}

TEST(ApplicationTest, ReportsNoDetectionMonoFrameAsValidFrame) {
  irst::ImageFrameQueue queue;
  auto c2_client = std::make_shared<RecordingC2Client>();
  irst::Application application(
      irst::Detector(
          irst::DetectorConfig{.threshold = 40, .min_area = 1, .max_area = 4}),
      irst::AngleMapper(irst::AngleMapperConfig{.horizontal_fov_rad = 2.0,
                                                .vertical_fov_rad = 1.0}),
      queue, c2_client, "002.5.0");

  send_frame(queue, std::vector<std::uint8_t>(irst::kFrameByteCount, 0U));

  const std::optional<irst::FrameProcessingResult> result =
      application.process_one_frame_result_for(std::chrono::milliseconds{1});
  ASSERT_TRUE(result.has_value());
  EXPECT_TRUE(result->valid_frame);
  EXPECT_EQ(result->published_measurements, 0U);
}

TEST(ApplicationTest, SkipsOversizedFrameWithoutPublishing) {
  irst::ImageFrameQueue queue;
  auto c2_client = std::make_shared<RecordingC2Client>();
  c2_client->latest_position = nlohmann::json::parse(kPositionReport);
  irst::Application application(
      irst::Detector(
          irst::DetectorConfig{.threshold = 40, .min_area = 1, .max_area = 4}),
      irst::AngleMapper(irst::AngleMapperConfig{.horizontal_fov_rad = 2.0,
                                                .vertical_fov_rad = 1.0}),
      queue, c2_client, "002.5.0");

  send_frame(queue, std::vector<std::uint8_t>(10U, 0U), irst::kFrameWidth,
             irst::kFrameHeight);

  EXPECT_EQ(application.process_one_frame(), 0U);
  EXPECT_TRUE(c2_client->published_reports.empty());
}

TEST(ApplicationTest, SkipsInvalidFrameDimensionsWithoutPublishing) {
  irst::ImageFrameQueue queue;
  auto c2_client = std::make_shared<RecordingC2Client>();
  c2_client->latest_position = nlohmann::json::parse(kPositionReport);
  irst::Application application(
      irst::Detector(
          irst::DetectorConfig{.threshold = 40, .min_area = 1, .max_area = 4}),
      irst::AngleMapper(irst::AngleMapperConfig{.horizontal_fov_rad = 2.0,
                                                .vertical_fov_rad = 1.0}),
      queue, c2_client, "002.5.0");

  send_frame(queue, std::vector<std::uint8_t>{}, 0U, irst::kFrameHeight);

  EXPECT_EQ(application.process_one_frame(), 0U);
  EXPECT_TRUE(c2_client->published_reports.empty());
}

TEST(ApplicationTest, SkipsSinglePixelWideFrameWithoutPublishing) {
  irst::ImageFrameQueue queue;
  auto c2_client = std::make_shared<RecordingC2Client>();
  c2_client->latest_position = nlohmann::json::parse(kPositionReport);
  irst::Application application(
      irst::Detector(
          irst::DetectorConfig{.threshold = 40, .min_area = 1, .max_area = 4}),
      irst::AngleMapper(irst::AngleMapperConfig{.horizontal_fov_rad = 2.0,
                                                .vertical_fov_rad = 1.0}),
      queue, c2_client, "002.5.0");

  send_frame(queue, std::vector<std::uint8_t>(irst::kFrameHeight, 220U), 1U,
             irst::kFrameHeight);

  EXPECT_EQ(application.process_one_frame(), 0U);
  EXPECT_TRUE(c2_client->published_reports.empty());
}

TEST(ApplicationTest, SkipsSinglePixelTallDetectedFrameWithoutThrowing) {
  irst::ImageFrameQueue queue;
  auto c2_client = std::make_shared<RecordingC2Client>();
  c2_client->latest_position = nlohmann::json::parse(kPositionReport);
  irst::Application application(
      irst::Detector(
          irst::DetectorConfig{.threshold = 40, .min_area = 1, .max_area = 4}),
      irst::AngleMapper(irst::AngleMapperConfig{.horizontal_fov_rad = 2.0,
                                                .vertical_fov_rad = 1.0}),
      queue, c2_client, "002.5.0");

  std::vector<std::uint8_t> payload(static_cast<std::size_t>(irst::kFrameWidth),
                                    0U);
  payload[10] = 220U;
  send_frame(queue, payload, irst::kFrameWidth, 1U);

  EXPECT_EQ(application.process_one_frame(), 0U);
  EXPECT_TRUE(c2_client->published_reports.empty());
}

TEST(ApplicationTest, SkipsNullFrameBufferWithoutPublishing) {
  irst::ImageFrameQueue queue;
  auto c2_client = std::make_shared<RecordingC2Client>();
  c2_client->latest_position = nlohmann::json::parse(kPositionReport);
  irst::Application application(
      irst::Detector(
          irst::DetectorConfig{.threshold = 40, .min_area = 1, .max_area = 4}),
      irst::AngleMapper(irst::AngleMapperConfig{.horizontal_fov_rad = 2.0,
                                                .vertical_fov_rad = 1.0}),
      queue, c2_client, "002.5.0");

  send_frame_with_buffer(queue, nullptr);

  EXPECT_EQ(application.process_one_frame(), 0U);
  EXPECT_TRUE(c2_client->published_reports.empty());
}

TEST(ApplicationTest, SkipsNegativeBufferSizeWithoutPublishing) {
  irst::ImageFrameQueue queue;
  auto c2_client = std::make_shared<RecordingC2Client>();
  c2_client->latest_position = nlohmann::json::parse(kPositionReport);
  irst::Application application(
      irst::Detector(
          irst::DetectorConfig{.threshold = 40, .min_area = 1, .max_area = 4}),
      irst::AngleMapper(irst::AngleMapperConfig{.horizontal_fov_rad = 2.0,
                                                .vertical_fov_rad = 1.0}),
      queue, c2_client, "002.5.0");

  send_frame_with_buffer(
      queue, std::make_shared<FakeBuffer>(
                 std::vector<std::uint8_t>(irst::kFrameByteCount, 0U), -1));

  EXPECT_EQ(application.process_one_frame(), 0U);
  EXPECT_TRUE(c2_client->published_reports.empty());
}

TEST(ApplicationTest, SkipsNullImageAddressWithoutPublishing) {
  irst::ImageFrameQueue queue;
  auto c2_client = std::make_shared<RecordingC2Client>();
  c2_client->latest_position = nlohmann::json::parse(kPositionReport);
  irst::Application application(
      irst::Detector(
          irst::DetectorConfig{.threshold = 40, .min_area = 1, .max_area = 4}),
      irst::AngleMapper(irst::AngleMapperConfig{.horizontal_fov_rad = 2.0,
                                                .vertical_fov_rad = 1.0}),
      queue, c2_client, "002.5.0");

  send_frame_with_buffer(
      queue, std::make_shared<FakeBuffer>(
                 std::vector<std::uint8_t>(irst::kFrameByteCount, 0U),
                 std::nullopt, true));

  EXPECT_EQ(application.process_one_frame(), 0U);
  EXPECT_TRUE(c2_client->published_reports.empty());
}

TEST(ApplicationTest, WritesTraceFrameDumpToConfiguredDirectory) {
  const std::filesystem::path frame_dir =
      std::filesystem::temp_directory_path() / "irst-trace-frame-dump-test";
  std::filesystem::remove_all(frame_dir);
  const ScopedEnv log_level("IR_SEARCH_SKILL_LOG_LEVEL", "trace");
  const ScopedEnv debug_dir("IR_SEARCH_SKILL_DEBUG_FRAME_DIR",
                            frame_dir.string().c_str());
  irst::configure_logging_from_environment();

  irst::ImageFrameQueue queue;
  auto c2_client = std::make_shared<RecordingC2Client>();
  irst::Application application(
      irst::Detector(
          irst::DetectorConfig{.threshold = 40, .min_area = 1, .max_area = 4}),
      irst::AngleMapper(irst::AngleMapperConfig{.horizontal_fov_rad = 2.0,
                                                .vertical_fov_rad = 1.0}),
      queue, c2_client, "002.5.0");

  send_frame(queue, std::vector<std::uint8_t>(irst::kFrameByteCount, 0U));

  EXPECT_EQ(application.process_one_frame(), 0U);
  const std::filesystem::path dump_path = frame_dir / "ir-frame-1.pgm";
  ASSERT_TRUE(std::filesystem::is_regular_file(dump_path));

  std::ifstream dump(dump_path, std::ios::binary);
  std::string magic;
  int width = 0;
  int height = 0;
  int max_value = 0;
  dump >> magic >> width >> height >> max_value;
  EXPECT_EQ(magic, "P5");
  EXPECT_EQ(width, irst::kFrameWidth);
  EXPECT_EQ(height, irst::kFrameHeight);
  EXPECT_EQ(max_value, 255);

  spdlog::set_level(spdlog::level::info);
  std::filesystem::remove_all(frame_dir);
}

TEST(ApplicationTest, KeepsC2ClientAliveForApplicationLifetime) {
  irst::ImageFrameQueue queue;
  auto c2_client = std::make_shared<RecordingC2Client>();
  c2_client->latest_position = nlohmann::json::parse(kPositionReport);
  std::weak_ptr<RecordingC2Client> weak_client = c2_client;

  irst::Application application(
      irst::Detector(
          irst::DetectorConfig{.threshold = 40, .min_area = 1, .max_area = 4}),
      irst::AngleMapper(irst::AngleMapperConfig{.horizontal_fov_rad = 2.0,
                                                .vertical_fov_rad = 1.0}),
      queue, c2_client, "002.5.0");
  c2_client.reset();

  std::vector<std::uint8_t> payload(irst::kFrameByteCount, 0U);
  payload[91U * static_cast<std::size_t>(irst::kFrameWidth) + 144U] = 220U;
  send_frame(queue, payload);

  EXPECT_EQ(application.process_one_frame(), 1U);
  const auto locked_client = weak_client.lock();
  ASSERT_NE(locked_client, nullptr);
  EXPECT_EQ(locked_client->published_reports.size(), 1U);
}

TEST(ApplicationTest,
     GeneratesDistinctReportAndMeasurementUuidsAcrossApplicationRestarts) {
  std::vector<std::uint8_t> payload(irst::kFrameByteCount, 0U);
  payload[91U * static_cast<std::size_t>(irst::kFrameWidth) + 144U] = 220U;
  payload[91U * static_cast<std::size_t>(irst::kFrameWidth) + 145U] = 220U;

  auto run_once = [&payload]() {
    irst::ImageFrameQueue queue;
    auto c2_client = std::make_shared<RecordingC2Client>();
    c2_client->latest_position = nlohmann::json::parse(kPositionReport);
    irst::Application application(
        irst::Detector{},
        irst::AngleMapper(irst::AngleMapperConfig{.horizontal_fov_rad = 2.0,
                                                  .vertical_fov_rad = 1.0}),
        queue, c2_client, "002.5.0");
    send_frame(queue, payload);
    EXPECT_EQ(application.process_one_frame(), 1U);
    return c2_client->published_reports.at(0);
  };

  const nlohmann::json report_run1 = run_once();
  const nlohmann::json report_run2 = run_once();

  const std::string report_id_1 = report_run1.at("ObservationMeasurementReport")
                                      .at("MessageData")
                                      .at("ObservationMeasurementReportID")
                                      .at("UUID")
                                      .get<std::string>();
  const std::string report_id_2 = report_run2.at("ObservationMeasurementReport")
                                      .at("MessageData")
                                      .at("ObservationMeasurementReportID")
                                      .at("UUID")
                                      .get<std::string>();
  const std::string meas_id_1 = report_run1.at("ObservationMeasurementReport")
                                    .at("MessageData")
                                    .at("ObservationMeasurement")
                                    .at(0)
                                    .at("Measurements")
                                    .at(0)
                                    .at("MeasurementID")
                                    .at("UUID")
                                    .get<std::string>();
  const std::string meas_id_2 = report_run2.at("ObservationMeasurementReport")
                                    .at("MessageData")
                                    .at("ObservationMeasurement")
                                    .at(0)
                                    .at("Measurements")
                                    .at(0)
                                    .at("MeasurementID")
                                    .at("UUID")
                                    .get<std::string>();

  EXPECT_TRUE(irst::is_valid_uuid(report_id_1));
  EXPECT_TRUE(irst::is_valid_uuid(report_id_2));
  EXPECT_TRUE(irst::is_valid_uuid(meas_id_1));
  EXPECT_TRUE(irst::is_valid_uuid(meas_id_2));
  EXPECT_NE(report_id_1, meas_id_1);
  EXPECT_NE(report_id_2, meas_id_2);
  EXPECT_NE(report_id_1, report_id_2);
  EXPECT_NE(meas_id_1, meas_id_2);
  EXPECT_NE(report_id_1, "00000000-0000-4000-8000-000000000002");
}

TEST(ApplicationTest,
     EmitsPeriodicInfoRateSummaryWithPublishedAndDroppedCounts) {
  std::ostringstream captured_logs;
  const auto previous_logger = spdlog::default_logger();
  auto sink = std::make_shared<spdlog::sinks::ostream_sink_mt>(captured_logs);
  auto test_logger = std::make_shared<spdlog::logger>("irst-test", sink);
  test_logger->set_level(spdlog::level::info);
  test_logger->set_pattern("[%l] %v");
  spdlog::set_default_logger(test_logger);

  struct LoggerGuard {
    std::shared_ptr<spdlog::logger> previous;
    ~LoggerGuard() { spdlog::set_default_logger(previous); }
  } guard{previous_logger};

  irst::ImageFrameQueue queue;
  auto c2_client = std::make_shared<RecordingC2Client>();
  irst::Application application(
      irst::Detector(
          irst::DetectorConfig{.threshold = 40, .min_area = 1, .max_area = 4}),
      irst::AngleMapper(irst::AngleMapperConfig{.horizontal_fov_rad = 2.0,
                                                .vertical_fov_rad = 1.0}),
      queue, c2_client, "002.5.0", "00000000-0000-4000-8000-000000000999",
      "mission", "00000000-0000-4000-8000-000000000998",
      std::chrono::milliseconds{10});

  // 1. Invalid frame format.
  send_frame(queue, std::vector<std::uint8_t>{}, irst::kFrameWidth,
             irst::kFrameHeight, ams::iface::irmel::PixelFormat::RGB, 24);
  EXPECT_EQ(application.process_one_frame(), 0U);

  // 2. Valid frame with one detection dropped because no PositionReport exists.
  std::vector<std::uint8_t> one_target(irst::kFrameByteCount, 0U);
  one_target[40U * static_cast<std::size_t>(irst::kFrameWidth) + 50U] = 220U;
  send_frame(queue, one_target);
  EXPECT_EQ(application.process_one_frame(), 0U);

  // 3. Valid frame with zero detections.
  send_frame(queue, std::vector<std::uint8_t>(irst::kFrameByteCount, 0U));
  EXPECT_EQ(application.process_one_frame(), 0U);

  // Wait past the 10ms summary interval before processing the 4th frame.
  std::this_thread::sleep_for(std::chrono::milliseconds{15});

  // 4. Valid frame with two detections published as one report.
  c2_client->latest_position = nlohmann::json::parse(kPositionReport);
  std::vector<std::uint8_t> two_targets(irst::kFrameByteCount, 0U);
  two_targets[10U * static_cast<std::size_t>(irst::kFrameWidth) + 20U] = 220U;
  two_targets[110U * static_cast<std::size_t>(irst::kFrameWidth) + 220U] = 230U;
  send_frame(queue, two_targets);
  EXPECT_EQ(application.process_one_frame(), 2U);

  const std::string output = captured_logs.str();
  EXPECT_NE(output.find("[info] IR pipeline summary:"), std::string::npos)
      << output;
  EXPECT_NE(output.find("frames_received=4"), std::string::npos) << output;
  EXPECT_NE(output.find("invalid_frames=1"), std::string::npos) << output;
  EXPECT_NE(output.find("detections=3"), std::string::npos) << output;
  EXPECT_NE(output.find("reports_published=1"), std::string::npos) << output;
  EXPECT_NE(output.find("reports_dropped=1"), std::string::npos) << output;
  EXPECT_NE(output.find("interval_s="), std::string::npos) << output;
}
