#include "Config.hpp"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <limits>
#include <memory>
#include <numbers>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include <boost/uuid/name_generator_sha1.hpp>
#include <boost/uuid/string_generator.hpp>
#include <boost/uuid/uuid.hpp>
#include <boost/uuid/uuid_io.hpp>
#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

namespace {

constexpr double kTolerance = 1.0e-12;
constexpr unsigned short kConfigTestPort = 10001;
constexpr unsigned short kEnvOverrideTestPort = kConfigTestPort + 1;
constexpr unsigned int kInvalidTooLargePort =
    static_cast<unsigned int>(std::numeric_limits<unsigned short>::max()) + 1U;
constexpr std::string_view kTestRegistryPath =
    "/test-fixtures/ir-mel-registry.json";
constexpr std::string_view kTestServiceId = "test-irst-service";
constexpr std::string_view kTestSchemaVersion = "test-schema-version";
constexpr std::string_view kTestSystemName = "test.system.irst";
constexpr std::string_view kTestMissionName = "test-mission-alpha";
constexpr std::string_view kTestNamespaceUuid =
    "aaaaaaaa-bbbb-4ccc-8ddd-eeeeeeeeeeee";
constexpr std::string_view kTestServiceName = "test-irst-name";

[[nodiscard]] std::string test_uri(unsigned short port,
                                   std::string_view path = {}) {
  return "ws://127.0.0.1:" + std::to_string(port) + std::string(path);
}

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

std::filesystem::path write_config_file(const std::string &name,
                                        const std::string &contents) {
  const std::filesystem::path path =
      std::filesystem::temp_directory_path() / name;
  std::ofstream output(path);
  if (!output) {
    throw std::runtime_error("failed to write test config: " + path.string());
  }
  output << contents;
  return path;
}

nlohmann::json valid_config_document() {
  return nlohmann::json{
      {"horizontal_fov_deg", 90.0},
      {"vertical_fov_deg", 45.0},
      {"ir_mel_registry_path", kTestRegistryPath},
      {"ir_mel_id", 1},
      {"ir_mel_max_frame_bytes", 1048576},
      {"ir_mel_buffer_pool_count", 24},
      {"ir_mel_channel",
       nlohmann::json{
           {"aperture_config_id", "00000000-0000-0000-0000-000000000000"},
           {"channel_id", "11111111-1111-1111-1111-111111111111"},
           {"platform_id", "22222222-2222-2222-2222-222222222222"},
           {"sensor_location",
            nlohmann::json{{"offset_x", 1.0},
                           {"offset_y", -1.0},
                           {"offset_z", 0.5},
                           {"location_id", "nose-gimbal"}}}}},
      {"owp_uri", test_uri(kConfigTestPort)},
      {"owp_service_id", kTestServiceId},
      {"owp_schema_version", kTestSchemaVersion},
      {"owp_versions", nlohmann::json::array({"1.0"})},
      {"position_subscription_id", "pos1"},
      {"position_topic", "position.report"},
      {"observation_topic", "observation.report"},
      {"system_name", kTestSystemName},
      {"mission_name", kTestMissionName},
      {"namespace_uuid", kTestNamespaceUuid},
      {"service_name", kTestServiceName},
      {"status_report_rate_hz", 1.0},
      {"service_status_topic", "status.report"}};
}

std::string valid_config_json(std::string overrides = {}) {
  nlohmann::json config = valid_config_document();
  if (!overrides.empty()) {
    const nlohmann::json override_fields =
        nlohmann::json::parse("{" + overrides + "}");
    for (const auto &[key, value] : override_fields.items()) {
      config[key] = value;
    }
  }
  return config.dump();
}

std::string valid_config_json_without(std::initializer_list<std::string> keys) {
  nlohmann::json config = valid_config_document();
  for (const std::string &key : keys) {
    config.erase(key);
  }
  return config.dump();
}

std::filesystem::path write_valid_config_file(const std::string &name) {
  return write_config_file(name, valid_config_json());
}

class ConfigTest : public ::testing::Test {
protected:
  void SetUp() override {
    clear_env_.push_back(
        std::make_unique<ScopedEnv>("IR_SEARCH_SKILL_NAMESPACE_UUID", nullptr));
    clear_env_.push_back(std::make_unique<ScopedEnv>(
        "IR_SEARCH_SKILL_SLEET_BIND_PORT", nullptr));
    clear_env_.push_back(
        std::make_unique<ScopedEnv>("IR_SEARCH_SKILL_MISSION_NAME", nullptr));
  }

private:
  std::vector<std::unique_ptr<ScopedEnv>> clear_env_;
};

} // namespace

TEST_F(ConfigTest, ParsesRequiredFieldsFromJsonConfig) {
  const std::filesystem::path path =
      write_valid_config_file("irst_config_valid.json");

  const irst::AppConfig config = irst::load_config(path);
  const irst::AngleMapperConfig mapper_config = config.angle_mapper_config();

  EXPECT_DOUBLE_EQ(config.horizontal_fov_deg, 90.0);
  EXPECT_DOUBLE_EQ(config.vertical_fov_deg, 45.0);
  EXPECT_EQ(config.ir_mel_registry_path, kTestRegistryPath);
  EXPECT_EQ(config.ir_mel_id, 1);
  EXPECT_EQ(config.ir_mel_max_frame_bytes, 1048576U);
  EXPECT_EQ(config.ir_mel_buffer_pool_count, 24U);
  EXPECT_EQ(config.ir_mel_channel.aperture_config_id,
            "00000000-0000-0000-0000-000000000000");
  EXPECT_EQ(config.ir_mel_channel.sensor_location.offset_x, 1.0);
  EXPECT_EQ(config.ir_mel_channel.sensor_location.offset_y, -1.0);
  EXPECT_EQ(config.ir_mel_channel.sensor_location.offset_z, 0.5);
  EXPECT_EQ(config.ir_mel_channel.sensor_location.location_id, "nose-gimbal");

  // channel_id UUID parsing verification
  const std::array<std::uint8_t, 16> expected_channel_id{
      0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11,
      0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11};
  EXPECT_EQ(config.ir_mel_channel.channel_id, expected_channel_id);

  // platform_id UUID parsing verification
  const std::array<std::uint8_t, 16> expected_platform_id{
      0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22,
      0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22};
  EXPECT_EQ(config.ir_mel_channel.platform_id, expected_platform_id);

  EXPECT_EQ(config.c2.uri,
            valid_config_document().at("owp_uri").get<std::string>());
  EXPECT_EQ(config.c2.service_id, kTestServiceId);
  EXPECT_EQ(config.c2.schema_version, kTestSchemaVersion);
  EXPECT_EQ(config.c2.owp_versions, std::vector<std::string>({"1.0"}));
  EXPECT_EQ(config.c2.position_subscription_id, "pos1");
  EXPECT_EQ(config.c2.position_topic, "position.report");
  EXPECT_EQ(config.c2.observation_topic, "observation.report");
  EXPECT_NEAR(mapper_config.horizontal_fov_rad, std::numbers::pi / 2.0,
              kTolerance);
  EXPECT_NEAR(mapper_config.vertical_fov_rad, std::numbers::pi / 4.0,
              kTolerance);

  EXPECT_EQ(config.service_name, kTestServiceName);
  EXPECT_DOUBLE_EQ(config.status_report_rate_hz, 1.0);
  EXPECT_EQ(config.service_status_topic, "status.report");
  EXPECT_EQ(config.c2.service_status_topic, "status.report");

  // UUIDv5 parsing verification
  boost::uuids::string_generator gen;
  boost::uuids::uuid expected_namespace = gen(std::string{kTestNamespaceUuid});
  boost::uuids::name_generator_sha1 uuid_v5_gen(expected_namespace);
  boost::uuids::uuid expected_system =
      uuid_v5_gen(std::string{kTestSystemName});
  boost::uuids::uuid expected_service =
      uuid_v5_gen(std::string(kTestSystemName) + ".service." +
                  std::string(kTestServiceName));
  boost::uuids::uuid expected_mission =
      uuid_v5_gen(std::string{kTestMissionName});

  std::array<std::uint8_t, 16> expected_system_bytes{};
  std::copy(expected_system.begin(), expected_system.end(),
            expected_system_bytes.begin());
  std::array<std::uint8_t, 16> expected_service_bytes{};
  std::copy(expected_service.begin(), expected_service.end(),
            expected_service_bytes.begin());
  std::array<std::uint8_t, 16> expected_mission_bytes{};
  std::copy(expected_mission.begin(), expected_mission.end(),
            expected_mission_bytes.begin());

  EXPECT_EQ(config.system_uuid, expected_system_bytes);
  EXPECT_EQ(config.service_uuid, expected_service_bytes);
  EXPECT_EQ(config.mission_uuid, expected_mission_bytes);
  EXPECT_EQ(config.mission_name, kTestMissionName);

  std::filesystem::remove(path);
}

TEST_F(ConfigTest, AcceptsMaximumFovBoundary) {
  const std::filesystem::path path = write_config_file(
      "irst_config_max_fov.json",
      valid_config_json(
          R"json("horizontal_fov_deg": 360.0, "vertical_fov_deg": 360.0)json"));

  const irst::AppConfig config = irst::load_config(path);
  const irst::AngleMapperConfig mapper_config = config.angle_mapper_config();

  EXPECT_NEAR(mapper_config.horizontal_fov_rad, 2.0 * std::numbers::pi,
              kTolerance);
  EXPECT_NEAR(mapper_config.vertical_fov_rad, 2.0 * std::numbers::pi,
              kTolerance);

  std::filesystem::remove(path);
}

TEST_F(ConfigTest, RejectsMissingOrInvalidIdentityFields) {
  const std::filesystem::path missing_component =
      write_config_file("irst_config_missing_system_name.json",
                        valid_config_json_without({"system_name"}));
  const std::filesystem::path missing_mission =
      write_config_file("irst_config_missing_mission_name.json",
                        valid_config_json_without({"mission_name"}));
  const std::filesystem::path missing_namespace =
      write_config_file("irst_config_missing_namespace_uuid.json",
                        valid_config_json_without({"namespace_uuid"}));
  const std::filesystem::path non_string_component =
      write_config_file("irst_config_non_string_system_name.json",
                        valid_config_json(R"json("system_name": 42)json"));
  const std::filesystem::path empty_component =
      write_config_file("irst_config_empty_system_name.json",
                        valid_config_json(R"json("system_name": "")json"));
  const std::filesystem::path non_string_mission =
      write_config_file("irst_config_non_string_mission_name.json",
                        valid_config_json(R"json("mission_name": 42)json"));
  const std::filesystem::path non_string_namespace =
      write_config_file("irst_config_non_string_namespace_uuid.json",
                        valid_config_json(R"json("namespace_uuid": 42)json"));

  EXPECT_THROW(static_cast<void>(irst::load_config(missing_component)),
               std::invalid_argument);
  EXPECT_THROW(static_cast<void>(irst::load_config(missing_mission)),
               std::invalid_argument);
  EXPECT_THROW(static_cast<void>(irst::load_config(missing_namespace)),
               std::invalid_argument);
  EXPECT_THROW(static_cast<void>(irst::load_config(non_string_component)),
               std::invalid_argument);
  EXPECT_THROW(static_cast<void>(irst::load_config(empty_component)),
               std::invalid_argument);
  EXPECT_THROW(static_cast<void>(irst::load_config(non_string_mission)),
               std::invalid_argument);
  EXPECT_THROW(static_cast<void>(irst::load_config(non_string_namespace)),
               std::invalid_argument);

  std::filesystem::remove(missing_component);
  std::filesystem::remove(missing_mission);
  std::filesystem::remove(missing_namespace);
  std::filesystem::remove(non_string_component);
  std::filesystem::remove(empty_component);
  std::filesystem::remove(non_string_mission);
  std::filesystem::remove(non_string_namespace);
}

TEST_F(ConfigTest, RejectsInvalidIrMelRegistryFields) {
  const std::filesystem::path missing_path =
      write_config_file("irst_config_missing_registry.json",
                        valid_config_json_without({"ir_mel_registry_path"}));
  const std::filesystem::path missing_id = write_config_file(
      "irst_config_missing_id.json", valid_config_json_without({"ir_mel_id"}));
  const std::filesystem::path non_string_path = write_config_file(
      "irst_config_non_string_registry.json",
      valid_config_json(R"json("ir_mel_registry_path": 123)json"));
  const std::filesystem::path non_integer_id =
      write_config_file("irst_config_non_integer_id.json",
                        valid_config_json(R"json("ir_mel_id": "1")json"));

  EXPECT_THROW(static_cast<void>(irst::load_config(missing_path)),
               std::invalid_argument);
  EXPECT_THROW(static_cast<void>(irst::load_config(missing_id)),
               std::invalid_argument);
  EXPECT_THROW(static_cast<void>(irst::load_config(non_string_path)),
               std::invalid_argument);
  EXPECT_THROW(static_cast<void>(irst::load_config(non_integer_id)),
               std::invalid_argument);

  std::filesystem::remove(missing_path);
  std::filesystem::remove(missing_id);
  std::filesystem::remove(non_string_path);
  std::filesystem::remove(non_integer_id);
}

TEST_F(ConfigTest, RejectsInvalidIrMelBufferPoolFields) {
  const std::filesystem::path missing_max_frame_bytes =
      write_config_file("irst_config_missing_max_frame_bytes.json",
                        valid_config_json_without({"ir_mel_max_frame_bytes"}));
  const std::filesystem::path missing_pool_count = write_config_file(
      "irst_config_missing_pool_count.json",
      valid_config_json_without({"ir_mel_buffer_pool_count"}));
  const std::filesystem::path zero_max_frame_bytes = write_config_file(
      "irst_config_zero_max_frame_bytes.json",
      valid_config_json(R"json("ir_mel_max_frame_bytes": 0)json"));
  const std::filesystem::path zero_pool_count = write_config_file(
      "irst_config_zero_pool_count.json",
      valid_config_json(R"json("ir_mel_buffer_pool_count": 0)json"));
  const std::filesystem::path non_integer_max_frame_bytes = write_config_file(
      "irst_config_non_integer_max_frame_bytes.json",
      valid_config_json(R"json("ir_mel_max_frame_bytes": 1.5)json"));
  const std::filesystem::path non_integer_pool_count = write_config_file(
      "irst_config_non_integer_pool_count.json",
      valid_config_json(R"json("ir_mel_buffer_pool_count": "24")json"));

  EXPECT_THROW(static_cast<void>(irst::load_config(missing_max_frame_bytes)),
               std::invalid_argument);
  EXPECT_THROW(static_cast<void>(irst::load_config(missing_pool_count)),
               std::invalid_argument);
  EXPECT_THROW(static_cast<void>(irst::load_config(zero_max_frame_bytes)),
               std::invalid_argument);
  EXPECT_THROW(static_cast<void>(irst::load_config(zero_pool_count)),
               std::invalid_argument);
  EXPECT_THROW(
      static_cast<void>(irst::load_config(non_integer_max_frame_bytes)),
      std::invalid_argument);
  EXPECT_THROW(static_cast<void>(irst::load_config(non_integer_pool_count)),
               std::invalid_argument);

  std::filesystem::remove(missing_max_frame_bytes);
  std::filesystem::remove(missing_pool_count);
  std::filesystem::remove(zero_max_frame_bytes);
  std::filesystem::remove(zero_pool_count);
  std::filesystem::remove(non_integer_max_frame_bytes);
  std::filesystem::remove(non_integer_pool_count);
}

TEST_F(ConfigTest, RejectsInvalidIrMelChannelFields) {
  const std::filesystem::path missing_channel =
      write_config_file("irst_config_missing_channel.json",
                        valid_config_json_without({"ir_mel_channel"}));

  // Overriding a nested object in nlohmann::json via simple top-level string
  // injection replaces the entire object.
  const std::filesystem::path bad_uuid = write_config_file(
      "irst_config_bad_uuid.json",
      valid_config_json(
          R"json("ir_mel_channel": {"aperture_config_id": "0", "channel_id": "bad-uuid", "platform_id": "22222222-2222-2222-2222-222222222222", "sensor_location": {"offset_x": 0.0, "offset_y": 0.0, "offset_z": 0.0, "location_id": "l"}})json"));

  const std::filesystem::path bad_uuid_format = write_config_file(
      "irst_config_bad_uuid_format.json",
      valid_config_json(
          R"json("ir_mel_channel": {"aperture_config_id": "0", "channel_id": "111111111111111111111111111111111111", "platform_id": "22222222-2222-2222-2222-222222222222", "sensor_location": {"offset_x": 0.0, "offset_y": 0.0, "offset_z": 0.0, "location_id": "l"}})json"));

  // Test missing sub-fields by selectively copying and mutating the valid
  // document
  nlohmann::json doc_missing_aperture = valid_config_document();
  doc_missing_aperture["ir_mel_channel"].erase("aperture_config_id");
  const std::filesystem::path missing_aperture = write_config_file(
      "irst_config_missing_aperture.json", doc_missing_aperture.dump());

  nlohmann::json doc_missing_channel_id = valid_config_document();
  doc_missing_channel_id["ir_mel_channel"].erase("channel_id");
  const std::filesystem::path missing_channel_id = write_config_file(
      "irst_config_missing_channel_id.json", doc_missing_channel_id.dump());

  nlohmann::json doc_missing_platform_id = valid_config_document();
  doc_missing_platform_id["ir_mel_channel"].erase("platform_id");
  const std::filesystem::path missing_platform_id = write_config_file(
      "irst_config_missing_platform_id.json", doc_missing_platform_id.dump());

  nlohmann::json doc_missing_sensor_location = valid_config_document();
  doc_missing_sensor_location["ir_mel_channel"].erase("sensor_location");
  const std::filesystem::path missing_sensor_location =
      write_config_file("irst_config_missing_sensor_location.json",
                        doc_missing_sensor_location.dump());

  nlohmann::json doc_missing_offset_x = valid_config_document();
  doc_missing_offset_x["ir_mel_channel"]["sensor_location"].erase("offset_x");
  const std::filesystem::path missing_offset_x = write_config_file(
      "irst_config_missing_offset_x.json", doc_missing_offset_x.dump());

  nlohmann::json doc_missing_location_id = valid_config_document();
  doc_missing_location_id["ir_mel_channel"]["sensor_location"].erase(
      "location_id");
  const std::filesystem::path missing_location_id = write_config_file(
      "irst_config_missing_location_id.json", doc_missing_location_id.dump());

  EXPECT_THROW(static_cast<void>(irst::load_config(missing_channel)),
               std::invalid_argument);
  EXPECT_THROW(static_cast<void>(irst::load_config(bad_uuid)),
               std::invalid_argument);
  EXPECT_THROW(static_cast<void>(irst::load_config(bad_uuid_format)),
               std::invalid_argument);
  EXPECT_THROW(static_cast<void>(irst::load_config(missing_aperture)),
               std::invalid_argument);
  EXPECT_THROW(static_cast<void>(irst::load_config(missing_channel_id)),
               std::invalid_argument);
  EXPECT_THROW(static_cast<void>(irst::load_config(missing_platform_id)),
               std::invalid_argument);
  EXPECT_THROW(static_cast<void>(irst::load_config(missing_sensor_location)),
               std::invalid_argument);
  EXPECT_THROW(static_cast<void>(irst::load_config(missing_offset_x)),
               std::invalid_argument);
  EXPECT_THROW(static_cast<void>(irst::load_config(missing_location_id)),
               std::invalid_argument);

  std::filesystem::remove(missing_channel);
  std::filesystem::remove(bad_uuid);
  std::filesystem::remove(bad_uuid_format);
  std::filesystem::remove(missing_aperture);
  std::filesystem::remove(missing_channel_id);
  std::filesystem::remove(missing_platform_id);
  std::filesystem::remove(missing_sensor_location);
  std::filesystem::remove(missing_offset_x);
  std::filesystem::remove(missing_location_id);
}

TEST_F(ConfigTest, RejectsNonFiniteOffsetValues) {
  // nlohmann-json 3.x allows parsing NaN and Infinity if configured, but by
  // default it rejects them when strictly parsing standard JSON. However, a
  // user could theoretically inject a double directly. We will simulate a
  // document where the nested offset contains a floating-point Infinity.

  nlohmann::json bad_doc = valid_config_document();
  bad_doc["ir_mel_channel"]["sensor_location"]["offset_x"] =
      std::numeric_limits<double>::infinity();

  const std::filesystem::path bad_path =
      write_config_file("irst_config_inf_offset.json", bad_doc.dump());

  EXPECT_THROW(static_cast<void>(irst::load_config(bad_path)),
               std::invalid_argument);

  std::filesystem::remove(bad_path);
}

TEST_F(ConfigTest, AppliesSleetBindPortEnvOverride) {
  const ScopedEnv sleet_port("IR_SEARCH_SKILL_SLEET_BIND_PORT",
                             std::to_string(kEnvOverrideTestPort).c_str());
  nlohmann::json document = valid_config_document();
  document["owp_uri"] = test_uri(kConfigTestPort, "/owp");
  const std::filesystem::path path =
      write_config_file("irst_config_env_sleet_port.json", document.dump());

  const irst::AppConfig config = irst::load_config(path);

  EXPECT_EQ(config.c2.uri, test_uri(kEnvOverrideTestPort, "/owp"));

  std::filesystem::remove(path);
}

TEST_F(ConfigTest, RejectsInvalidSleetBindPortEnvOverride) {
  const ScopedEnv sleet_port("IR_SEARCH_SKILL_SLEET_BIND_PORT",
                             std::to_string(kInvalidTooLargePort).c_str());
  const std::filesystem::path path =
      write_valid_config_file("irst_config_bad_env_sleet_port.json");

  EXPECT_THROW(static_cast<void>(irst::load_config(path)),
               std::invalid_argument);

  std::filesystem::remove(path);
}

TEST_F(ConfigTest, RejectsEmptyEnvironmentOverrides) {
  const ScopedEnv sleet_port("IR_SEARCH_SKILL_SLEET_BIND_PORT", "");
  const std::filesystem::path path =
      write_valid_config_file("irst_config_empty_env_sleet_port.json");

  EXPECT_THROW(static_cast<void>(irst::load_config(path)),
               std::invalid_argument);

  std::filesystem::remove(path);
}

TEST_F(ConfigTest, RejectsInvalidC2ConfigFields) {
  const std::filesystem::path missing_uri_path =
      write_config_file("irst_config_missing_uri.json",
                        valid_config_json(R"json("owp_uri": "")json"));
  const std::filesystem::path bad_uri_path = write_config_file(
      "irst_config_bad_uri.json",
      valid_config_json("\"owp_uri\": \"ws://localhost:" +
                        std::to_string(kConfigTestPort) + "\""));
  const std::filesystem::path bad_service_path = write_config_file(
      "irst_config_bad_service.json",
      valid_config_json(R"json("owp_service_id": "bad service")json"));
  const std::filesystem::path empty_versions_path =
      write_config_file("irst_config_empty_versions.json",
                        valid_config_json(R"json("owp_versions": [])json"));
  const std::filesystem::path non_string_version_path =
      write_config_file("irst_config_non_string_version.json",
                        valid_config_json(R"json("owp_versions": [1])json"));
  const std::filesystem::path bad_position_topic_path = write_config_file(
      "irst_config_bad_position_topic.json",
      valid_config_json(R"json("position_topic": "position/report")json"));
  const std::filesystem::path bad_observation_topic_path = write_config_file(
      "irst_config_bad_observation_topic.json",
      valid_config_json(
          R"json("observation_topic": "observation report")json"));

  EXPECT_THROW(static_cast<void>(irst::load_config(missing_uri_path)),
               std::invalid_argument);
  EXPECT_THROW(static_cast<void>(irst::load_config(bad_uri_path)),
               std::invalid_argument);
  EXPECT_THROW(static_cast<void>(irst::load_config(bad_service_path)),
               std::invalid_argument);
  EXPECT_THROW(static_cast<void>(irst::load_config(empty_versions_path)),
               std::invalid_argument);
  EXPECT_THROW(static_cast<void>(irst::load_config(non_string_version_path)),
               std::invalid_argument);
  EXPECT_THROW(static_cast<void>(irst::load_config(bad_position_topic_path)),
               std::invalid_argument);
  EXPECT_THROW(static_cast<void>(irst::load_config(bad_observation_topic_path)),
               std::invalid_argument);

  std::filesystem::remove(missing_uri_path);
  std::filesystem::remove(bad_uri_path);
  std::filesystem::remove(bad_service_path);
  std::filesystem::remove(empty_versions_path);
  std::filesystem::remove(non_string_version_path);
  std::filesystem::remove(bad_position_topic_path);
  std::filesystem::remove(bad_observation_topic_path);
}

TEST_F(ConfigTest, RejectsInvalidStatusReportConfigFields) {
  const std::filesystem::path bad_rate_zero = write_config_file(
      "irst_config_bad_rate_zero.json",
      valid_config_json(R"json("status_report_rate_hz": 0.0)json"));
  const std::filesystem::path bad_rate_negative = write_config_file(
      "irst_config_bad_rate_negative.json",
      valid_config_json(R"json("status_report_rate_hz": -1.0)json"));
  const std::filesystem::path bad_status_topic_path = write_config_file(
      "irst_config_bad_status_topic.json",
      valid_config_json(
          R"json("service_status_topic": "bad status topic")json"));
  const std::filesystem::path missing_service_name =
      write_config_file("irst_config_missing_service_name.json",
                        valid_config_json_without({"service_name"}));
  const std::filesystem::path long_service_name = write_config_file(
      "irst_config_long_service_name.json",
      valid_config_json(
          R"json("service_name": "012345678901234567890123456789123")json"));
  const std::filesystem::path bad_service_name = write_config_file(
      "irst_config_bad_service_name.json",
      valid_config_json(R"json("service_name": "bad\nmodel")json"));
  const std::filesystem::path bad_namespace_uuid = write_config_file(
      "irst_config_bad_namespace.json",
      valid_config_json(R"json("namespace_uuid": "not-a-uuid")json"));
  nlohmann::json bad_mission_name_doc = valid_config_document();
  bad_mission_name_doc["mission_name"] = "bad\nmission";
  const std::filesystem::path bad_mission_name = write_config_file(
      "irst_config_bad_mission_name.json", bad_mission_name_doc.dump());
  nlohmann::json long_mission_name_doc = valid_config_document();
  long_mission_name_doc["mission_name"] = std::string(257U, 'a');
  const std::filesystem::path long_mission_name = write_config_file(
      "irst_config_long_mission_name.json", long_mission_name_doc.dump());

  EXPECT_THROW(static_cast<void>(irst::load_config(bad_rate_zero)),
               std::invalid_argument);
  EXPECT_THROW(static_cast<void>(irst::load_config(bad_rate_negative)),
               std::invalid_argument);
  EXPECT_THROW(static_cast<void>(irst::load_config(bad_status_topic_path)),
               std::invalid_argument);
  EXPECT_THROW(static_cast<void>(irst::load_config(missing_service_name)),
               std::invalid_argument);
  EXPECT_THROW(static_cast<void>(irst::load_config(long_service_name)),
               std::invalid_argument);
  EXPECT_THROW(static_cast<void>(irst::load_config(bad_service_name)),
               std::invalid_argument);
  EXPECT_THROW(static_cast<void>(irst::load_config(bad_namespace_uuid)),
               std::invalid_argument);
  EXPECT_THROW(static_cast<void>(irst::load_config(bad_mission_name)),
               std::invalid_argument);
  EXPECT_THROW(static_cast<void>(irst::load_config(long_mission_name)),
               std::invalid_argument);

  std::filesystem::remove(bad_rate_zero);
  std::filesystem::remove(bad_rate_negative);
  std::filesystem::remove(bad_status_topic_path);
  std::filesystem::remove(missing_service_name);
  std::filesystem::remove(long_service_name);
  std::filesystem::remove(bad_service_name);
  std::filesystem::remove(bad_namespace_uuid);
  std::filesystem::remove(bad_mission_name);
  std::filesystem::remove(long_mission_name);
}

TEST_F(ConfigTest, AppliesMissionNameEnvOverride) {
  const ScopedEnv mission_name("IR_SEARCH_SKILL_MISSION_NAME", "env-mission");
  const std::filesystem::path path =
      write_valid_config_file("irst_config_env_mission_name.json");

  const irst::AppConfig config = irst::load_config(path);

  boost::uuids::string_generator gen;
  boost::uuids::uuid expected_namespace = gen(std::string{kTestNamespaceUuid});
  boost::uuids::name_generator_sha1 uuid_v5_gen(expected_namespace);
  boost::uuids::uuid expected_mission = uuid_v5_gen("env-mission");
  std::array<std::uint8_t, 16> expected_mission_bytes{};
  std::copy(expected_mission.begin(), expected_mission.end(),
            expected_mission_bytes.begin());

  EXPECT_EQ(config.mission_name, "env-mission");
  EXPECT_EQ(config.mission_uuid, expected_mission_bytes);

  std::filesystem::remove(path);
}

TEST_F(ConfigTest, RejectsEmptyMissionNameEnvOverride) {
  const ScopedEnv mission_name("IR_SEARCH_SKILL_MISSION_NAME", "");
  const std::filesystem::path path =
      write_valid_config_file("irst_config_empty_env_mission_name.json");

  EXPECT_THROW(static_cast<void>(irst::load_config(path)),
               std::invalid_argument);

  std::filesystem::remove(path);
}

TEST_F(ConfigTest, AppliesEnvVarNamespaceAndLegacySystemUuid) {
  const ScopedEnv namespace_uuid("IR_SEARCH_SKILL_NAMESPACE_UUID",
                                 "11111111-2222-3333-4444-555555555555");

  const std::filesystem::path path = write_config_file(
      "irst_config_legacy_system.json",
      valid_config_json(
          R"json("system_uuid": "00000000-0000-0000-0000-000000000000")json"));

  const irst::AppConfig config = irst::load_config(path);

  // Verify system_uuid was overridden
  std::array<std::uint8_t, 16> expected_system{0, 0, 0, 0, 0, 0, 0, 0,
                                               0, 0, 0, 0, 0, 0, 0, 0};
  EXPECT_EQ(config.system_uuid, expected_system);

  // Verify service_uuid used the ENV VAR namespace
  boost::uuids::string_generator gen;
  boost::uuids::uuid expected_namespace =
      gen("11111111-2222-3333-4444-555555555555");
  boost::uuids::name_generator_sha1 uuid_v5_gen(expected_namespace);
  boost::uuids::uuid expected_service =
      uuid_v5_gen(std::string(kTestSystemName) + ".service." +
                  std::string(kTestServiceName));
  std::array<std::uint8_t, 16> expected_service_bytes{};
  std::copy(expected_service.begin(), expected_service.end(),
            expected_service_bytes.begin());

  EXPECT_EQ(config.service_uuid, expected_service_bytes);

  std::filesystem::remove(path);
}

TEST_F(ConfigTest, RejectsMissingRequiredFovFields) {
  const std::filesystem::path path =
      write_config_file("irst_config_missing_field.json",
                        valid_config_json_without({"vertical_fov_deg"}));

  EXPECT_THROW(static_cast<void>(irst::load_config(path)),
               std::invalid_argument);

  std::filesystem::remove(path);
}

TEST_F(ConfigTest, RejectsOutOfRangeFovValues) {
  const std::filesystem::path zero_path = write_config_file(
      "irst_config_zero_fov.json",
      valid_config_json(R"json("horizontal_fov_deg": 0.0)json"));
  const std::filesystem::path too_large_path = write_config_file(
      "irst_config_too_large_fov.json",
      valid_config_json(R"json("vertical_fov_deg": 360.1)json"));

  EXPECT_THROW(static_cast<void>(irst::load_config(zero_path)),
               std::invalid_argument);
  EXPECT_THROW(static_cast<void>(irst::load_config(too_large_path)),
               std::invalid_argument);

  std::filesystem::remove(zero_path);
  std::filesystem::remove(too_large_path);
}

TEST_F(ConfigTest, RejectsNonNumericFovValues) {
  const std::filesystem::path path = write_config_file(
      "irst_config_non_numeric_fov.json",
      valid_config_json(R"json("horizontal_fov_deg": "wide")json"));

  EXPECT_THROW(static_cast<void>(irst::load_config(path)),
               std::invalid_argument);

  std::filesystem::remove(path);
}

TEST_F(ConfigTest, RejectsMalformedJsonConfig) {
  const std::filesystem::path path = write_config_file(
      "irst_config_malformed.json",
      R"json({"horizontal_fov_deg": 90.0, "vertical_fov_deg": )json");

  EXPECT_THROW(static_cast<void>(irst::load_config(path)),
               std::invalid_argument);

  std::filesystem::remove(path);
}

TEST_F(ConfigTest, RejectsUnreadableConfigFile) {
  const std::filesystem::path path =
      std::filesystem::temp_directory_path() / "irst_config_missing.json";
  std::filesystem::remove(path);

  EXPECT_THROW(static_cast<void>(irst::load_config(path)), std::runtime_error);
}

TEST_F(ConfigTest, ParsesRequiredConfigCliArgument) {
  const char *argv[] = {"ir-search-and-track", "--config", "/tmp/config.json"};

  const std::filesystem::path path = irst::parse_config_path(3, argv);

  EXPECT_EQ(path, std::filesystem::path("/tmp/config.json"));
}

TEST_F(ConfigTest, RejectsInvalidConfigCliArguments) {
  const char *missing_path[] = {"ir-search-and-track", "--config"};
  const char *wrong_flag[] = {"ir-search-and-track", "--configuration",
                              "/tmp/config.json"};
  const char *empty_path[] = {"ir-search-and-track", "--config", ""};

  EXPECT_THROW(static_cast<void>(irst::parse_config_path(2, missing_path)),
               std::invalid_argument);
  EXPECT_THROW(static_cast<void>(irst::parse_config_path(3, wrong_flag)),
               std::invalid_argument);
  EXPECT_THROW(static_cast<void>(irst::parse_config_path(3, empty_path)),
               std::invalid_argument);
}

TEST_F(ConfigTest, ParsesConfigJsonDirectlyAndRejectsNonObjectRoot) {
  const irst::AppConfig config = irst::parse_config_json(valid_config_json());
  EXPECT_NEAR(config.horizontal_fov_deg, 90.0, kTolerance);
  EXPECT_NEAR(config.vertical_fov_deg, 45.0, kTolerance);

  EXPECT_THROW(static_cast<void>(irst::parse_config_json("[]")),
               std::invalid_argument);
  EXPECT_THROW(static_cast<void>(irst::parse_config_json("\"string\"")),
               std::invalid_argument);
}
