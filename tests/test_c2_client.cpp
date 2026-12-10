#include "C2Client.hpp"

#include "Application.hpp"
#include "ImageFrameQueue.hpp"
#include <irmel/library/irmel-types/Buffer.h>

#include <chrono>
#include <cstdint>
#include <exception>
#include <functional>
#include <future>
#include <memory>
#include <mutex>
#include <numbers>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include <boost/asio/ip/tcp.hpp>
#include <boost/beast/core.hpp>
#include <boost/beast/http.hpp>
#include <boost/beast/websocket.hpp>
#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

namespace {

namespace beast = boost::beast;
namespace http = beast::http;
namespace net = boost::asio;
namespace websocket = beast::websocket;
using tcp = boost::asio::ip::tcp;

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
          "Longitude": 1.0,
          "Altitude": 1.0,
          "Timestamp": "2026-01-01T00:00:00Z"
        }
      }
    }
  }
}
)json";

irst::SleetClientConfig config_for_port(unsigned short port) {
  return irst::SleetClientConfig{.uri =
                                     "ws://127.0.0.1:" + std::to_string(port),
                                 .service_id = "c2-client-test-service",
                                 .schema_version = "002.5.0",
                                 .owp_versions = {"1.0"},
                                 .position_subscription_id = "pos1",
                                 .position_topic = "position.report",
                                 .observation_topic = "observation.report",
                                 .service_status_topic = "status.report"};
}

std::string read_text(websocket::stream<tcp::socket> &ws) {
  beast::flat_buffer buffer;
  ws.read(buffer);
  if (!ws.got_text()) {
    throw std::runtime_error("expected text frame");
  }
  return beast::buffers_to_string(buffer.data());
}

void write_text(websocket::stream<tcp::socket> &ws, std::string_view frame) {
  ws.text(true);
  ws.write(net::buffer(frame));
}

void write_binary(websocket::stream<tcp::socket> &ws, std::string_view frame) {
  ws.binary(true);
  ws.write(net::buffer(frame));
}

class FakeBuffer : public ams::iface::irmel::Buffer {
public:
  FakeBuffer(std::vector<std::uint8_t> data) : payload_(std::move(data)) {}

  ams::iface::irmel::Return init(void *, const size_t, const int64_t) override {
    return ams::iface::irmel::Return::Success;
  }
  void *getBufferAddress() const override { return nullptr; }
  void *getImageAddress() const override {
    return const_cast<void *>(static_cast<const void *>(payload_.data()));
  }
  int64_t getSize() const override { return payload_.size(); }
  int64_t getContext() const override { return 0; }
  ams::iface::irmel::Return release() override {
    return ams::iface::irmel::Return::Success;
  }
  ams::iface::irmel::Return
  getFlags(std::vector<ams::iface::irmel::BufferFlag> &) const override {
    return ams::iface::irmel::Return::Success;
  }
  void addFlag(ams::iface::irmel::BufferFlag) override {}
  void setFlags(const std::vector<ams::iface::irmel::BufferFlag> &) override {}

private:
  std::vector<std::uint8_t> payload_;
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

void send_frame(irst::ImageFrameQueue &queue,
                const std::vector<std::uint8_t> &payload) {
  DummyChannel channel;
  ams::iface::irmel::FrameHeader header;
  header.setFormat(ams::iface::irmel::PixelFormat::Mono);
  header.setBitsPerPixel(8);
  header.setWidth(irst::kFrameWidth);
  header.setHeight(irst::kFrameHeight);

  auto buffer = std::make_shared<FakeBuffer>(payload);
  queue.onImage(channel, header, buffer);
}

class MockOwpServer {
public:
  using Handler = std::function<void(websocket::stream<tcp::socket> &,
                                     const http::request<http::string_body> &,
                                     std::size_t)>;

  explicit MockOwpServer(Handler handler, std::size_t connection_count) {
    std::promise<unsigned short> port_ready;
    auto port_future = port_ready.get_future();
    thread_ = std::thread([this, handler = std::move(handler), connection_count,
                           port_ready = std::move(port_ready)]() mutable {
      std::vector<std::thread> sessions;
      try {
        auto ioc = std::make_shared<net::io_context>(1);
        tcp::acceptor acceptor{*ioc, {net::ip::make_address("127.0.0.1"), 0}};
        port_ready.set_value(acceptor.local_endpoint().port());

        for (std::size_t idx = 0; idx < connection_count; ++idx) {
          tcp::socket socket{*ioc};
          acceptor.accept(socket);
          sessions.emplace_back(
              [this, handler, idx, ioc, socket = std::move(socket)]() mutable {
                static_cast<void>(ioc);
                run_session(handler, std::move(socket), idx);
              });
        }
      } catch (...) {
        set_failure(std::current_exception());
      }

      for (auto &session : sessions) {
        if (session.joinable()) {
          session.join();
        }
      }
    });
    port_ = port_future.get();
  }

  ~MockOwpServer() {
    if (thread_.joinable()) {
      thread_.join();
    }
  }

  [[nodiscard]] unsigned short port() const noexcept { return port_; }

  void rethrow_if_failed() const {
    if (failure_) {
      std::rethrow_exception(failure_);
    }
  }

private:
  void set_failure(std::exception_ptr failure) {
    std::lock_guard lock{failure_mutex_};
    if (!failure_) {
      failure_ = failure;
    }
  }

  void run_session(const Handler &handler, tcp::socket socket,
                   std::size_t idx) {
    try {
      beast::flat_buffer buffer;
      http::request<http::string_body> request;
      http::read(socket, buffer, request);
      if (!websocket::is_upgrade(request)) {
        throw std::runtime_error("request was not a WebSocket upgrade");
      }

      websocket::stream<tcp::socket> ws{std::move(socket)};
      ws.set_option(websocket::stream_base::decorator(
          [](websocket::response_type &response) {
            response.set(http::field::sec_websocket_protocol, "owp");
          }));
      ws.accept(request);
      handler(ws, request, idx);

      boost::system::error_code ignored;
      ws.close(websocket::close_code::normal, ignored);
    } catch (...) {
      set_failure(std::current_exception());
    }
  }

  unsigned short port_ = 0;
  std::thread thread_;
  std::exception_ptr failure_;
  std::mutex failure_mutex_;
};

class StallingTcpServer {
public:
  explicit StallingTcpServer(std::chrono::milliseconds stall_duration) {
    std::promise<unsigned short> port_ready;
    auto port_future = port_ready.get_future();
    thread_ = std::thread(
        [this, stall_duration, port_ready = std::move(port_ready)]() mutable {
          try {
            net::io_context io_context;
            tcp::acceptor acceptor{io_context,
                                   {net::ip::make_address("127.0.0.1"), 0}};
            port_ready.set_value(acceptor.local_endpoint().port());
            tcp::socket socket{io_context};
            acceptor.accept(socket);
            std::this_thread::sleep_for(stall_duration);
          } catch (...) {
            set_failure(std::current_exception());
          }
        });
    port_ = port_future.get();
  }

  ~StallingTcpServer() {
    if (thread_.joinable()) {
      thread_.join();
    }
  }

  [[nodiscard]] unsigned short port() const noexcept { return port_; }

  void rethrow_if_failed() const {
    if (failure_) {
      std::rethrow_exception(failure_);
    }
  }

private:
  void set_failure(std::exception_ptr failure) {
    std::lock_guard lock{failure_mutex_};
    if (!failure_) {
      failure_ = failure;
    }
  }

  unsigned short port_ = 0;
  std::thread thread_;
  std::exception_ptr failure_;
  std::mutex failure_mutex_;
};

void complete_init(websocket::stream<tcp::socket> &ws) {
  const auto init_frame = read_text(ws);
  ASSERT_TRUE(init_frame.starts_with("INIT "));
  const auto init = nlohmann::json::parse(init_frame.substr(5U));
  EXPECT_EQ(init.at("versions"), nlohmann::json::array({"1.0"}));
  EXPECT_EQ(init.at("schema"), "002.5.0");
  EXPECT_EQ(init.at("verbose"), true);
  EXPECT_EQ(init.at("service_id"), "c2-client-test-service");
  write_text(ws, "+OK");
  write_text(
      ws,
      R"json(INFO {"version":"1.0","server_id":"mock","uuids":{"system":"550e8400-e29b-41d4-a716-446655440000","service":"550e8400-e29b-41d4-a716-446655440001"},"system_label":"mock"})json");
}

void complete_init_and_subscription(websocket::stream<tcp::socket> &ws) {
  complete_init(ws);

  const auto sub_frame = read_text(ws);
  EXPECT_EQ(sub_frame, "SUB pos1 PositionReport position.report");
  write_text(ws, "+OK");
}

} // namespace

TEST(C2IdentifierTest, ValidatesOwpIdentifierGrammar) {
  EXPECT_TRUE(irst::is_owp_identifier("abc-DEF_123.topic"));
  EXPECT_FALSE(irst::is_owp_identifier(""));
  EXPECT_FALSE(irst::is_owp_identifier("bad topic"));
  EXPECT_FALSE(irst::is_owp_identifier("bad/topic"));
  EXPECT_FALSE(irst::is_owp_identifier(std::string{"caf\xC3\xA9"}));
}

TEST(C2ValidationTest, ValidatesUuidGrammar) {
  EXPECT_TRUE(irst::is_valid_uuid("550e8400-e29b-41d4-a716-446655440000"));
  EXPECT_TRUE(irst::is_valid_uuid("00000000-0000-0000-0000-000000000000"));
  EXPECT_TRUE(irst::is_valid_uuid("FFFFFFFF-FFFF-FFFF-FFFF-FFFFFFFFFFFF"));
  EXPECT_TRUE(irst::is_valid_uuid("12345678-9abc-def0-1234-56789abcdef0"));

  EXPECT_FALSE(irst::is_valid_uuid(""));
  EXPECT_FALSE(irst::is_valid_uuid("not-a-uuid"));
  EXPECT_FALSE(irst::is_valid_uuid("550e8400-e29b-41d4-a716-44665544000"));
  EXPECT_FALSE(irst::is_valid_uuid("550e8400-e29b-41d4-a716-4466554400000"));
  EXPECT_FALSE(irst::is_valid_uuid("550e8400_e29b_41d4_a716_446655440000"));
  EXPECT_FALSE(irst::is_valid_uuid("550e8400-e29b-41d4-a716-44665544000g"));
  EXPECT_FALSE(irst::is_valid_uuid("550e8400-e29b-41d4-a716-44665544000z"));
}

TEST(C2ValidationTest, ValidatesUciTimestampGrammar) {
  EXPECT_TRUE(irst::is_valid_uci_timestamp("2026-01-01T00:00:00Z"));
  EXPECT_TRUE(irst::is_valid_uci_timestamp("2026-12-31T23:59:59Z"));
  EXPECT_TRUE(irst::is_valid_uci_timestamp("2026-06-15T12:30:45.123Z"));
  EXPECT_TRUE(irst::is_valid_uci_timestamp("2026-06-15T12:30:45.123456Z"));

  EXPECT_FALSE(irst::is_valid_uci_timestamp(""));
  EXPECT_FALSE(irst::is_valid_uci_timestamp("nonsenseZ"));
  EXPECT_FALSE(irst::is_valid_uci_timestamp("2026-01-01T00:00:00"));
  EXPECT_FALSE(irst::is_valid_uci_timestamp("2026-01-01T00:00:00+05:00"));
  EXPECT_FALSE(irst::is_valid_uci_timestamp("2026-01-01 00:00:00Z"));
  EXPECT_FALSE(irst::is_valid_uci_timestamp("2026/01/01T00:00:00Z"));
  EXPECT_FALSE(irst::is_valid_uci_timestamp("2026-13-01T00:00:00Z"));
  EXPECT_FALSE(irst::is_valid_uci_timestamp("2026-00-01T00:00:00Z"));
  EXPECT_FALSE(irst::is_valid_uci_timestamp("2026-01-32T00:00:00Z"));
  EXPECT_FALSE(irst::is_valid_uci_timestamp("2026-01-00T00:00:00Z"));
  EXPECT_FALSE(irst::is_valid_uci_timestamp("2026-01-01T24:00:00Z"));
  EXPECT_FALSE(irst::is_valid_uci_timestamp("2026-01-01T00:60:00Z"));
  EXPECT_FALSE(irst::is_valid_uci_timestamp("2026-01-01T00:00:61Z"));
  EXPECT_FALSE(irst::is_valid_uci_timestamp("2026-01-01T00:00:00.Z"));
  EXPECT_FALSE(irst::is_valid_uci_timestamp("2026-01-01T00:00:00.abcZ"));
}

TEST(C2ValidationTest, NormalizesAndStripsExcessSubtreesFromPositionReport) {
  const auto raw = nlohmann::json::parse(kPositionReport);
  const nlohmann::json normalized = irst::normalize_position_report(raw);

  const auto &report = normalized.at("PositionReport");
  EXPECT_FALSE(report.contains("SecurityInformation"));
  EXPECT_FALSE(report.contains("MessageHeader"));
  EXPECT_FALSE(report.at("MessageData").contains("Source"));
  EXPECT_EQ(
      report.at("MessageData").at("SystemID").at("UUID").get<std::string>(),
      "550e8400-e29b-41d4-a716-446655440000");
  EXPECT_EQ(report.at("MessageData")
                .at("InertialState")
                .at("Position")
                .at("Latitude")
                .get<double>(),
            1.0);
}

TEST(ObservationMeasurementReportBuilderTest,
     BuildsMinimalUciObservationMeasurementReport) {
  const auto report = irst::make_minimal_observation_measurement_report(
      "11111111-2222-3333-4444-555555555555", "mission",
      "550e8400-e29b-41d4-a716-446655440000",
      "550e8400-e29b-41d4-a716-446655440010",
      "550e8400-e29b-41d4-a716-446655440020", "2026-01-01T00:00:00Z",
      "002.5.0");

  ASSERT_TRUE(report.contains("ObservationMeasurementReport"));
  const auto &root = report.at("ObservationMeasurementReport");
  const auto &header = root.at("MessageHeader");
  EXPECT_EQ(header.at("SchemaVersion").get<std::string>(), "002.5.0");
  EXPECT_EQ(header.at("MissionID").at("UUID").get<std::string>(),
            "11111111-2222-3333-4444-555555555555");
  EXPECT_EQ(header.at("MissionID").at("DescriptiveLabel").get<std::string>(),
            "mission");
  EXPECT_EQ(root.at("MessageData")
                .at("ObservationMeasurement")
                .at(0)
                .at("Measurements")
                .at(0)
                .at("IndependentMeasurement")
                .get<bool>(),
            true);
}

TEST(SleetClientTest, RejectsMalformedUriAtConstruction) {
  irst::SleetClientConfig config = config_for_port(10001);
  config.uri = "http://127.0.0.1:10001";

  EXPECT_THROW(static_cast<void>(irst::SleetClient{config}),
               std::invalid_argument);

  config.uri = "ws://127.0.0.1";

  EXPECT_THROW(static_cast<void>(irst::SleetClient{config}),
               std::invalid_argument);

  config.uri = "ws://127.0.0.1:abc";

  EXPECT_THROW(static_cast<void>(irst::SleetClient{config}),
               std::invalid_argument);

  config.uri = "ws://127.0.0.1:0";

  EXPECT_THROW(static_cast<void>(irst::SleetClient{config}),
               std::invalid_argument);

  config.uri = "ws://127.0.0.1:65536";

  EXPECT_THROW(static_cast<void>(irst::SleetClient{config}),
               std::invalid_argument);

  config.uri = "ws://localhost:10001";

  EXPECT_THROW(static_cast<void>(irst::SleetClient{config}),
               std::invalid_argument);
}

TEST(SleetClientTest, RejectsNonPositiveOperationTimeoutAtConstruction) {
  irst::SleetClientConfig config = config_for_port(10001);
  config.operation_timeout = std::chrono::steady_clock::duration::zero();

  EXPECT_THROW(static_cast<void>(irst::SleetClient{config}),
               std::invalid_argument);
}

TEST(SleetClientTest, RejectsEmptyOwpVersionAtConstruction) {
  irst::SleetClientConfig config = config_for_port(10001);
  config.owp_versions = {"1.0", ""};

  EXPECT_THROW(static_cast<void>(irst::SleetClient{config}),
               std::invalid_argument);
}

TEST(SleetClientTest, ConnectsSubscribesAndCachesPositionReport) {
  MockOwpServer server{
      [](websocket::stream<tcp::socket> &ws,
         const http::request<http::string_body> &request, std::size_t idx) {
        EXPECT_EQ(request[http::field::sec_websocket_protocol], "owp");
        if (idx == 0U) {
          complete_init_and_subscription(ws);
          write_text(ws, "MSG pos1 " + std::string{kPositionReport});
        } else {
          complete_init(ws);
        }
      },
      2U};

  irst::SleetClient client{config_for_port(server.port())};
  client.connect_and_subscribe();

  EXPECT_TRUE(client.receive_once());
  const auto latest = client.latest_position_report();
  ASSERT_TRUE(latest.has_value());
  EXPECT_FALSE(latest->at("PositionReport").contains("SecurityInformation"));
  EXPECT_FALSE(
      latest->at("PositionReport").at("MessageData").contains("Source"));
  EXPECT_EQ(latest->at("PositionReport")
                .at("MessageData")
                .at("InertialState")
                .at("Position")
                .at("Latitude")
                .get<double>(),
            1.0);
  client.close();
  server.rethrow_if_failed();
}

TEST(ServiceStatusBuilderTest, BuildsServiceStatusReport) {
  const nlohmann::json status = irst::make_service_status_report(
      "550e8400-e29b-41d4-a716-446655449999", "mission",
      "550e8400-e29b-41d4-a716-446655440000",
      "550e8400-e29b-41d4-a716-446655440001", "2026-01-01T00:00:00Z", "PT42S",
      "002.5.0", "OPERATE", "ir-search-and-track");

  ASSERT_TRUE(status.contains("ServiceStatus"));
  const auto &root = status.at("ServiceStatus");
  EXPECT_EQ(
      root.at("MessageHeader").at("MissionID").at("UUID").get<std::string>(),
      "550e8400-e29b-41d4-a716-446655449999");
  EXPECT_EQ(root.at("MessageHeader")
                .at("MissionID")
                .at("DescriptiveLabel")
                .get<std::string>(),
            "mission");
  EXPECT_EQ(
      root.at("MessageHeader").at("SystemID").at("UUID").get<std::string>(),
      "550e8400-e29b-41d4-a716-446655440000");
  EXPECT_EQ(root.at("MessageHeader").at("SchemaVersion").get<std::string>(),
            "002.5.0");
  EXPECT_EQ(
      root.at("MessageData").at("ServiceID").at("UUID").get<std::string>(),
      "550e8400-e29b-41d4-a716-446655440001");
  EXPECT_EQ(root.at("MessageData").at("ServiceState").get<std::string>(),
            "NORMAL");
  EXPECT_EQ(root.at("MessageData")
                .at("ServiceID")
                .at("DescriptiveLabel")
                .get<std::string>(),
            "ir-search-and-track");
  EXPECT_EQ(root.at("MessageData").at("TimeUp").get<std::string>(), "PT42S");
}

TEST(ServiceStatusBuilderTest, RejectsInvalidStatusFields) {
  EXPECT_THROW(
      static_cast<void>(irst::make_service_status_report(
          "550e8400-e29b-41d4-a716-446655449999", "mission", "",
          "550e8400-e29b-41d4-a716-446655440001", "2026-01-01T00:00:00Z",
          "PT1S", "002.5.0", "OPERATE", "ir-search-and-track")),
      std::invalid_argument);
  EXPECT_THROW(
      static_cast<void>(irst::make_service_status_report(
          "550e8400-e29b-41d4-a716-446655449999", "bad\nmission",
          "550e8400-e29b-41d4-a716-446655440000",
          "550e8400-e29b-41d4-a716-446655440001", "2026-01-01T00:00:00Z",
          "PT1S", "002.5.0", "OPERATE", "ir-search-and-track")),
      std::invalid_argument);
  EXPECT_THROW(
      static_cast<void>(irst::make_service_status_report(
          "550e8400-e29b-41d4-a716-446655449999", "mission",
          "550e8400-e29b-41d4-a716-446655440000",
          "550e8400-e29b-41d4-a716-446655440001", "2026-01-01T00:00:00Z",
          "PT1S", "002.5.0", "STANDBY", "ir-search-and-track")),
      std::invalid_argument);
  EXPECT_THROW(
      static_cast<void>(irst::make_service_status_report(
          "550e8400-e29b-41d4-a716-446655449999", "mission",
          "550e8400-e29b-41d4-a716-446655440000",
          "550e8400-e29b-41d4-a716-446655440001", "2026-01-01T00:00:00Z",
          "PT1S", "002.5.0", "OPERATE", "012345678901234567890123456789123")),
      std::invalid_argument);
}

TEST(SleetClientTest,
     PublishesMinimalObservationMeasurementReportToConfiguredTopic) {
  std::promise<nlohmann::json> published_payload;
  auto published_future = published_payload.get_future();
  MockOwpServer server{
      [&published_payload](websocket::stream<tcp::socket> &ws,
                           const http::request<http::string_body> &,
                           std::size_t idx) {
        if (idx == 0U) {
          complete_init_and_subscription(ws);
          return;
        }

        complete_init(ws);
        const auto pub_frame = read_text(ws);
        ASSERT_TRUE(pub_frame.starts_with("PUB observation.report "));
        published_payload.set_value(nlohmann::json::parse(
            pub_frame.substr(std::string{"PUB observation.report "}.size())));
        write_text(ws, "+OK");
      },
      2U};

  irst::SleetClient client{config_for_port(server.port())};
  client.connect_and_subscribe();
  client.publish_observation_measurement_report(
      irst::make_minimal_observation_measurement_report(
          "11111111-2222-3333-4444-555555555555", "mission",
          "550e8400-e29b-41d4-a716-446655440000",
          "550e8400-e29b-41d4-a716-446655440010",
          "550e8400-e29b-41d4-a716-446655440020", "2026-01-01T00:00:00Z",
          "002.5.0"));

  const auto payload = published_future.get();
  ASSERT_TRUE(payload.contains("ObservationMeasurementReport"));
  EXPECT_EQ(payload.at("ObservationMeasurementReport")
                .at("MessageData")
                .at("ObservationMeasurement")
                .at(0)
                .at("Measurements")
                .at(0)
                .at("MeasurementID")
                .at("UUID")
                .get<std::string>(),
            "550e8400-e29b-41d4-a716-446655440020");
  client.close();
  server.rethrow_if_failed();
}

TEST(SleetClientTest, PublishesServiceStatusToConfiguredTopic) {
  std::promise<nlohmann::json> published_payload;
  auto published_future = published_payload.get_future();
  MockOwpServer server{
      [&published_payload](websocket::stream<tcp::socket> &ws,
                           const http::request<http::string_body> &,
                           std::size_t idx) {
        if (idx == 0U) {
          complete_init_and_subscription(ws);
          return;
        }

        complete_init(ws);
        const auto pub_frame = read_text(ws);
        ASSERT_TRUE(pub_frame.starts_with("PUB status.report "));
        published_payload.set_value(nlohmann::json::parse(
            pub_frame.substr(std::string{"PUB status.report "}.size())));
        write_text(ws, "+OK");
      },
      2U};

  irst::SleetClient client{config_for_port(server.port())};
  client.connect_and_subscribe();
  client.publish_service_status(irst::make_service_status_report(
      "550e8400-e29b-41d4-a716-446655449999", "mission",
      "550e8400-e29b-41d4-a716-446655440000",
      "550e8400-e29b-41d4-a716-446655440001", "2026-01-01T00:00:00Z", "PT0S",
      "002.5.0", "INITIALIZATION", "ir-search-and-track"));

  const auto payload = published_future.get();
  ASSERT_TRUE(payload.contains("ServiceStatus"));
  EXPECT_EQ(payload.at("ServiceStatus")
                .at("MessageData")
                .at("ServiceState")
                .get<std::string>(),
            "INITIALIZING");
  client.close();
  server.rethrow_if_failed();
}

TEST(SleetClientTest, PublishesWhileReceiveWaitsForPositionMessage) {
  std::promise<void> allow_position_message;
  auto allow_position_future = allow_position_message.get_future().share();
  std::promise<nlohmann::json> published_payload;
  auto published_future = published_payload.get_future();

  MockOwpServer server{
      [&allow_position_future, &published_payload](
          websocket::stream<tcp::socket> &ws,
          const http::request<http::string_body> &, std::size_t idx) {
        if (idx == 0U) {
          complete_init_and_subscription(ws);
          allow_position_future.wait();
          write_text(ws, "MSG pos1 " + std::string{kPositionReport});
          return;
        }

        complete_init(ws);
        const auto pub_frame = read_text(ws);
        ASSERT_TRUE(pub_frame.starts_with("PUB observation.report "));
        published_payload.set_value(nlohmann::json::parse(
            pub_frame.substr(std::string{"PUB observation.report "}.size())));
        write_text(ws, "+OK");
      },
      2U};

  irst::SleetClient client{config_for_port(server.port())};
  client.connect_and_subscribe();

  auto receive_future = std::async(std::launch::async,
                                   [&client] { return client.receive_once(); });
  client.publish_observation_measurement_report(
      irst::make_minimal_observation_measurement_report(
          "11111111-2222-3333-4444-555555555555", "mission",
          "550e8400-e29b-41d4-a716-446655440000",
          "550e8400-e29b-41d4-a716-446655440010",
          "550e8400-e29b-41d4-a716-446655440020", "2026-01-01T00:00:00Z",
          "002.5.0"));

  const auto payload = published_future.get();
  ASSERT_TRUE(payload.contains("ObservationMeasurementReport"));
  allow_position_message.set_value();
  EXPECT_TRUE(receive_future.get());
  client.close();
  server.rethrow_if_failed();
}

TEST(SleetClientTest, TimesOutDuringWebSocketHandshake) {
  StallingTcpServer server{std::chrono::milliseconds{500}};
  irst::SleetClientConfig config = config_for_port(server.port());
  config.operation_timeout = std::chrono::milliseconds{100};
  irst::SleetClient client{config};

  const auto start = std::chrono::steady_clock::now();
  EXPECT_THROW(client.connect_and_subscribe(), std::runtime_error);
  const auto elapsed = std::chrono::steady_clock::now() - start;
  EXPECT_LT(elapsed, std::chrono::milliseconds{300});
  server.rethrow_if_failed();
}

TEST(SleetClientTest, TimesOutWaitingForPositionMessage) {
  MockOwpServer server{
      [](websocket::stream<tcp::socket> &ws,
         const http::request<http::string_body> &, std::size_t idx) {
        if (idx == 0U) {
          complete_init_and_subscription(ws);
        } else {
          complete_init(ws);
        }
        std::this_thread::sleep_for(std::chrono::milliseconds{500});
      },
      2U};

  irst::SleetClientConfig config = config_for_port(server.port());
  config.operation_timeout = std::chrono::milliseconds{100};
  irst::SleetClient client{config};
  client.connect_and_subscribe();

  const auto start = std::chrono::steady_clock::now();
  EXPECT_THROW(static_cast<void>(client.receive_once()), std::runtime_error);
  const auto elapsed = std::chrono::steady_clock::now() - start;
  EXPECT_LT(elapsed, std::chrono::milliseconds{300});
  client.close();
  server.rethrow_if_failed();
}

TEST(SleetClientTest, CloseInterruptsBlockedPositionReceive) {
  std::promise<void> allow_server_exit;
  auto allow_server_exit_future = allow_server_exit.get_future().share();

  MockOwpServer server{
      [&allow_server_exit_future](websocket::stream<tcp::socket> &ws,
                                  const http::request<http::string_body> &,
                                  std::size_t idx) {
        if (idx == 0U) {
          complete_init_and_subscription(ws);
        } else {
          complete_init(ws);
        }
        allow_server_exit_future.wait();
      },
      2U};

  irst::SleetClientConfig config = config_for_port(server.port());
  config.operation_timeout = std::chrono::seconds{30};
  irst::SleetClient client{config};
  client.connect_and_subscribe();

  auto receive_future = std::async(std::launch::async, [&client] {
    try {
      static_cast<void>(client.receive_once());
      return false;
    } catch (const std::runtime_error &) {
      return true;
    }
  });
  std::this_thread::sleep_for(std::chrono::milliseconds{50});

  client.close();
  allow_server_exit.set_value();

  ASSERT_EQ(receive_future.wait_for(std::chrono::milliseconds{500}),
            std::future_status::ready);
  EXPECT_TRUE(receive_future.get());
  server.rethrow_if_failed();
}

TEST(SleetClientTest, TimesOutWaitingForPublishAcknowledgment) {
  MockOwpServer server{
      [](websocket::stream<tcp::socket> &ws,
         const http::request<http::string_body> &, std::size_t idx) {
        if (idx == 0U) {
          complete_init_and_subscription(ws);
          return;
        }

        complete_init(ws);
        const auto pub_frame = read_text(ws);
        ASSERT_TRUE(pub_frame.starts_with("PUB observation.report "));
        std::this_thread::sleep_for(std::chrono::milliseconds{500});
      },
      2U};

  irst::SleetClientConfig config = config_for_port(server.port());
  config.operation_timeout = std::chrono::milliseconds{100};
  irst::SleetClient client{config};
  client.connect_and_subscribe();

  const auto start = std::chrono::steady_clock::now();
  EXPECT_THROW(client.publish_observation_measurement_report(
                   irst::make_minimal_observation_measurement_report(
                       "11111111-2222-3333-4444-555555555555", "mission",
                       "550e8400-e29b-41d4-a716-446655440000",
                       "550e8400-e29b-41d4-a716-446655440010",
                       "550e8400-e29b-41d4-a716-446655440020",
                       "2026-01-01T00:00:00Z", "002.5.0")),
               std::runtime_error);
  const auto elapsed = std::chrono::steady_clock::now() - start;
  EXPECT_LT(elapsed, std::chrono::milliseconds{300});
  client.close();
  server.rethrow_if_failed();
}

TEST(SleetClientTest, FailsFastOnInitError) {
  MockOwpServer server{
      [](websocket::stream<tcp::socket> &ws,
         const http::request<http::string_body> &, std::size_t) {
        const auto init_frame = read_text(ws);
        ASSERT_TRUE(init_frame.starts_with("INIT "));
        write_text(ws, "-ERR Unsupported-Service unknown service_id");
      },
      1U};

  irst::SleetClient client{config_for_port(server.port())};
  EXPECT_THROW(client.connect_and_subscribe(), std::runtime_error);
  server.rethrow_if_failed();
}

TEST(SleetClientTest,
     RejectsPublishPayloadWithoutObservationMeasurementReportRoot) {
  MockOwpServer server{[](websocket::stream<tcp::socket> &ws,
                          const http::request<http::string_body> &,
                          std::size_t idx) {
                         if (idx == 0U) {
                           complete_init_and_subscription(ws);
                         } else {
                           complete_init(ws);
                         }
                       },
                       2U};

  irst::SleetClient client{config_for_port(server.port())};
  client.connect_and_subscribe();
  EXPECT_THROW(client.publish_observation_measurement_report(
                   nlohmann::json{{"Other", {}}}),
               std::invalid_argument);
  client.close();
  server.rethrow_if_failed();
}

TEST(SleetClientTest, RejectsPositionMessagesForUnexpectedSubscription) {
  MockOwpServer server{
      [](websocket::stream<tcp::socket> &ws,
         const http::request<http::string_body> &, std::size_t idx) {
        if (idx == 0U) {
          complete_init_and_subscription(ws);
          write_text(ws, "MSG other " + std::string{kPositionReport});
        } else {
          complete_init(ws);
        }
      },
      2U};

  irst::SleetClient client{config_for_port(server.port())};
  client.connect_and_subscribe();
  EXPECT_THROW(static_cast<void>(client.receive_once()), std::runtime_error);
  client.close();
  server.rethrow_if_failed();
}

TEST(SleetClientTest, RejectsNonTextPositionFrames) {
  MockOwpServer server{[](websocket::stream<tcp::socket> &ws,
                          const http::request<http::string_body> &,
                          std::size_t idx) {
                         if (idx == 0U) {
                           complete_init_and_subscription(ws);
                           write_binary(ws, "not text");
                         } else {
                           complete_init(ws);
                         }
                       },
                       2U};

  irst::SleetClient client{config_for_port(server.port())};
  client.connect_and_subscribe();
  EXPECT_THROW(static_cast<void>(client.receive_once()), std::runtime_error);
  client.close();
  server.rethrow_if_failed();
}

TEST(SleetClientTest, RejectsMalformedPublishAcknowledgment) {
  MockOwpServer server{
      [](websocket::stream<tcp::socket> &ws,
         const http::request<http::string_body> &, std::size_t idx) {
        if (idx == 0U) {
          complete_init_and_subscription(ws);
          return;
        }

        complete_init(ws);
        const auto pub_frame = read_text(ws);
        ASSERT_TRUE(pub_frame.starts_with("PUB observation.report "));
        write_text(ws, "ACK");
      },
      2U};

  irst::SleetClient client{config_for_port(server.port())};
  client.connect_and_subscribe();
  EXPECT_THROW(client.publish_observation_measurement_report(
                   irst::make_minimal_observation_measurement_report(
                       "11111111-2222-3333-4444-555555555555", "mission",
                       "550e8400-e29b-41d4-a716-446655440000",
                       "550e8400-e29b-41d4-a716-446655440010",
                       "550e8400-e29b-41d4-a716-446655440020",
                       "2026-01-01T00:00:00Z", "002.5.0")),
               std::runtime_error);
  client.close();
  server.rethrow_if_failed();
}

TEST(SleetClientTest, RejectsPublishErrorResponse) {
  MockOwpServer server{
      [](websocket::stream<tcp::socket> &ws,
         const http::request<http::string_body> &, std::size_t idx) {
        if (idx == 0U) {
          complete_init_and_subscription(ws);
          return;
        }

        complete_init(ws);
        const auto pub_frame = read_text(ws);
        ASSERT_TRUE(pub_frame.starts_with("PUB observation.report "));
        write_text(ws, "-ERR Invalid-Message schema validation failed");
      },
      2U};

  irst::SleetClient client{config_for_port(server.port())};
  client.connect_and_subscribe();
  EXPECT_THROW(client.publish_observation_measurement_report(
                   irst::make_minimal_observation_measurement_report(
                       "11111111-2222-3333-4444-555555555555", "mission",
                       "550e8400-e29b-41d4-a716-446655440000",
                       "550e8400-e29b-41d4-a716-446655440010",
                       "550e8400-e29b-41d4-a716-446655440020",
                       "2026-01-01T00:00:00Z", "002.5.0")),
               std::runtime_error);
  client.close();
  server.rethrow_if_failed();
}

TEST(ObservationMeasurementReportBuilderTest,
     BuildsLosAzElMeasurementsFromPositionReport) {
  const auto report = irst::make_los_observation_measurement_report(
      "550e8400-e29b-41d4-a716-446655449999", "mission",
      "550e8400-e29b-41d4-a716-446655440010", "2026-01-01T00:00:01Z", "002.5.0",
      nlohmann::json::parse(kPositionReport),
      std::vector<irst::LosMeasurement>{
          {.measurement_uuid = "550e8400-e29b-41d4-a716-446655440020",
           .angles = {.azimuth_rad = -0.25, .elevation_rad = 0.125}}});

  const auto &measurement = report.at("ObservationMeasurementReport")
                                .at("MessageData")
                                .at("ObservationMeasurement")
                                .at(0)
                                .at("Measurements")
                                .at(0);
  EXPECT_EQ(report.at("ObservationMeasurementReport")
                .at("MessageHeader")
                .at("MissionID")
                .at("UUID"),
            "550e8400-e29b-41d4-a716-446655449999");
  EXPECT_EQ(report.at("ObservationMeasurementReport")
                .at("MessageHeader")
                .at("MissionID")
                .at("DescriptiveLabel"),
            "mission");
  EXPECT_EQ(report.at("ObservationMeasurementReport")
                .at("MessageHeader")
                .at("SystemID")
                .at("UUID"),
            "550e8400-e29b-41d4-a716-446655440000");
  EXPECT_EQ(measurement.at("UncorrelatedMeasurement"), "");
  EXPECT_EQ(
      measurement.at("MeasurementKinematics").at("LOS_AzEl").at("Reference"),
      "BODY");
  EXPECT_EQ(measurement.at("MeasurementKinematics")
                .at("LOS_AzEl")
                .at("MeasurementType"),
            nlohmann::json::array({"AZIMUTH", "ELEVATION"}));
  EXPECT_NEAR(measurement.at("MeasurementKinematics")
                  .at("LOS_AzEl")
                  .at("Measurement")
                  .at("LineOfSight")
                  .at("Azimuth")
                  .get<double>(),
              2.0 * std::numbers::pi - 0.25, 1.0e-12);
  EXPECT_DOUBLE_EQ(measurement.at("MeasurementKinematics")
                       .at("LOS_AzEl")
                       .at("Measurement")
                       .at("LineOfSight")
                       .at("Elevation")
                       .get<double>(),
                   0.125);
  EXPECT_EQ(measurement.at("ReferenceKinematics")
                .at("Kinematics")
                .at("PlatformKinematics")
                .at("Position")
                .at("FixedPoint")
                .at("Longitude"),
            1.0);
}

TEST(ObservationMeasurementReportBuilderTest, RejectsInvalidMissionLabel) {
  EXPECT_THROW(
      static_cast<void>(irst::make_los_observation_measurement_report(
          "550e8400-e29b-41d4-a716-446655449999", std::string(257U, 'a'),
          "550e8400-e29b-41d4-a716-446655440010", "2026-01-01T00:00:01Z",
          "002.5.0", nlohmann::json::parse(kPositionReport),
          std::vector<irst::LosMeasurement>{
              {.measurement_uuid = "550e8400-e29b-41d4-a716-446655440020",
               .angles = {.azimuth_rad = 0.25, .elevation_rad = 0.125}}})),
      std::invalid_argument);
}

TEST(ObservationMeasurementReportBuilderTest,
     RejectsMalformedPositionReportValues) {
  auto position_report = nlohmann::json::parse(kPositionReport);
  auto expect_rejected_position = [](const nlohmann::json &report) {
    EXPECT_THROW(
        static_cast<void>(irst::make_los_observation_measurement_report(
            "550e8400-e29b-41d4-a716-446655449999", "mission",
            "550e8400-e29b-41d4-a716-446655440010", "2026-01-01T00:00:01Z",
            "002.5.0", report,
            std::vector<irst::LosMeasurement>{
                {.measurement_uuid = "550e8400-e29b-41d4-a716-446655440020",
                 .angles = {.azimuth_rad = 0.25, .elevation_rad = 0.125}}})),
        std::runtime_error);
  };

  position_report["PositionReport"]["MessageData"]["InertialState"]["Position"]
                 ["Latitude"] = "1.0";
  expect_rejected_position(position_report);

  position_report = nlohmann::json::parse(kPositionReport);
  position_report["PositionReport"]["MessageData"]["InertialState"]["Position"]
                 ["Latitude"] = std::numbers::pi;
  expect_rejected_position(position_report);

  position_report = nlohmann::json::parse(kPositionReport);
  position_report["PositionReport"]["MessageData"]["InertialState"]["Position"]
                 ["Longitude"] = 2.0 * std::numbers::pi;
  expect_rejected_position(position_report);

  position_report = nlohmann::json::parse(kPositionReport);
  position_report["PositionReport"]["MessageData"]["InertialState"]["Position"]
                 ["Timestamp"] = "";
  expect_rejected_position(position_report);

  position_report = nlohmann::json::parse(kPositionReport);
  position_report["PositionReport"]["MessageData"]["InertialState"]["Position"]
                 ["Timestamp"] = "nonsenseZ";
  expect_rejected_position(position_report);

  position_report = nlohmann::json::parse(kPositionReport);
  position_report["PositionReport"]["MessageData"]["InertialState"]["Position"]
                 ["Timestamp"] = "2026-01-01T00:00:00";
  expect_rejected_position(position_report);

  position_report = nlohmann::json::parse(kPositionReport);
  position_report["PositionReport"]["MessageData"]["InertialState"]["Position"]
                 ["Timestamp"] = "2026-01-01T00:00:00+05:00";
  expect_rejected_position(position_report);

  position_report = nlohmann::json::parse(kPositionReport);
  position_report["PositionReport"]["MessageData"]["InertialState"]["Position"]
                 ["Timestamp"] = "2026-99-99T99:99:99Z";
  expect_rejected_position(position_report);

  position_report = nlohmann::json::parse(kPositionReport);
  position_report["PositionReport"]["MessageData"]["InertialState"]["Position"]
                 ["Altitude"] = "3000";
  expect_rejected_position(position_report);

  position_report = nlohmann::json::parse(kPositionReport);
  position_report["PositionReport"]["MessageData"]["SystemID"] =
      nlohmann::json::object();
  expect_rejected_position(position_report);

  position_report = nlohmann::json::parse(kPositionReport);
  position_report["PositionReport"]["MessageData"]["SystemID"]["UUID"] = "";
  expect_rejected_position(position_report);

  position_report = nlohmann::json::parse(kPositionReport);
  position_report["PositionReport"]["MessageData"]["SystemID"]["UUID"] =
      "not-a-uuid";
  expect_rejected_position(position_report);

  position_report = nlohmann::json::parse(kPositionReport);
  position_report["PositionReport"]["MessageData"]["SystemID"]["UUID"] =
      "550e8400-e29b-41d4-a716-44665544000";
  expect_rejected_position(position_report);

  position_report = nlohmann::json::parse(kPositionReport);
  position_report["PositionReport"]["MessageData"]["SystemID"]["UUID"] =
      "550e8400-e29b-41d4-a716-44665544000z";
  expect_rejected_position(position_report);
}

TEST(ApplicationIntegrationTest, ProcessesFrameAndPublishesLosReportOverOwp) {
  std::promise<nlohmann::json> published_payload;
  auto published_future = published_payload.get_future();
  MockOwpServer server{
      [&published_payload](websocket::stream<tcp::socket> &ws,
                           const http::request<http::string_body> &,
                           std::size_t idx) {
        if (idx == 0U) {
          complete_init_and_subscription(ws);
          write_text(ws, "MSG pos1 " + std::string{kPositionReport});
          return;
        }

        complete_init(ws);
        const auto pub_frame = read_text(ws);
        ASSERT_TRUE(pub_frame.starts_with("PUB observation.report "));
        published_payload.set_value(nlohmann::json::parse(
            pub_frame.substr(std::string{"PUB observation.report "}.size())));
        write_text(ws, "+OK");
      },
      2U};

  auto client =
      std::make_shared<irst::SleetClient>(config_for_port(server.port()));
  client->connect_and_subscribe();
  ASSERT_TRUE(client->receive_once());

  irst::ImageFrameQueue queue;
  irst::Application application(
      irst::Detector(
          irst::DetectorConfig{.threshold = 40, .min_area = 1, .max_area = 4}),
      irst::AngleMapper(irst::AngleMapperConfig{.horizontal_fov_rad = 2.0,
                                                .vertical_fov_rad = 1.0}),
      queue, client, "002.5.0", "550e8400-e29b-41d4-a716-446655449999",
      "mission");

  std::vector<std::uint8_t> payload(irst::kFrameWidth * irst::kFrameHeight, 0U);
  payload[99U * static_cast<std::size_t>(irst::kFrameWidth)] = 220U;
  send_frame(queue, payload);

  EXPECT_EQ(application.process_one_frame(), 1U);
  const auto published = published_future.get();
  const auto &los = published.at("ObservationMeasurementReport")
                        .at("MessageData")
                        .at("ObservationMeasurement")
                        .at(0)
                        .at("Measurements")
                        .at(0)
                        .at("MeasurementKinematics")
                        .at("LOS_AzEl");
  EXPECT_EQ(los.at("Reference"), "BODY");
  EXPECT_GT(los.at("Measurement").at("LineOfSight").at("Azimuth").get<double>(),
            std::numbers::pi);
  EXPECT_NEAR(
      los.at("Measurement").at("LineOfSight").at("Elevation").get<double>(),
      (99.5 - 99.0) / 199.0, 1.0e-12);

  client->close();
  server.rethrow_if_failed();
}

TEST(OwpServerFrameParserTest, ParsesOkErrInfoAndMsgFrames) {
  const auto ok = irst::parse_server_frame("+OK");
  EXPECT_EQ(ok.op, "+OK");
  EXPECT_TRUE(ok.first.empty());
  EXPECT_TRUE(ok.second.empty());

  const auto err =
      irst::parse_server_frame("-ERR Invalid-Message malformed payload body");
  EXPECT_EQ(err.op, "-ERR");
  EXPECT_EQ(err.first, "Invalid-Message");
  EXPECT_EQ(err.second, "malformed payload body");

  const auto info = irst::parse_server_frame(
      R"json(INFO {"version":"1.0","server_id":"sleet-1","system_label":"Platform"})json");
  EXPECT_EQ(info.op, "INFO");
  EXPECT_FALSE(info.first.empty());

  const auto msg =
      irst::parse_server_frame(R"json(MSG pos1 {"PositionReport":{}})json");
  EXPECT_EQ(msg.op, "MSG");
  EXPECT_EQ(msg.first, "pos1");
  EXPECT_EQ(msg.second, R"json({"PositionReport":{}})json");
}

TEST(OwpServerFrameParserTest, RejectsMalformedServerFrames) {
  EXPECT_THROW(static_cast<void>(irst::parse_server_frame("")),
               std::runtime_error);
  EXPECT_THROW(static_cast<void>(irst::parse_server_frame("+OK unexpected")),
               std::runtime_error);
  EXPECT_THROW(static_cast<void>(irst::parse_server_frame("-ERR")),
               std::runtime_error);
  EXPECT_THROW(static_cast<void>(irst::parse_server_frame("INFO")),
               std::runtime_error);
  EXPECT_THROW(static_cast<void>(irst::parse_server_frame("INFO {bad")),
               nlohmann::json::exception);
  EXPECT_THROW(static_cast<void>(irst::parse_server_frame("MSG bad/sid {}")),
               std::runtime_error);
  EXPECT_THROW(static_cast<void>(irst::parse_server_frame("MSG pos1")),
               std::runtime_error);
  EXPECT_THROW(static_cast<void>(irst::parse_server_frame("PING")),
               std::runtime_error);
}
