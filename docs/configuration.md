# Configuration

## Runtime executable

`ir-search-and-track` requires a JSON configuration file passed with `--config <path>`.

```bash
ir-search-and-track --config config.json
```

The runtime image includes the repository default config at `/etc/ir-search-and-track/config.json` and uses it when no container command override is supplied. The source copy is `config/default.json`.

### JSON config file

| Key | Type | Required | Default | Description | Valid values | Example |
|---|---|---|---|---|---|---|
| `horizontal_fov_deg` | number | yes | none | Horizontal sensor field of view in degrees. The angle mapper converts this value to radians internally. | Finite number where `0 < value <= 360.0` | `90.0` |
| `vertical_fov_deg` | number | yes | none | Vertical sensor field of view in degrees. The angle mapper converts this value to radians internally. | Finite number where `0 < value <= 360.0` | `45.0` |
| `ir_mel_registry_path` | string | yes | none | Absolute path to the IR MEL registry JSON file. The registry file must contain a mapping from implementation ID to an object with `library` and `config` keys (both strings). | Non-empty string | `"/etc/ir-search-and-track/ir_mel_registry.json"` |
| `ir_mel_id` | integer | yes | none | ID of the IR MEL implementation to load from the registry. | Integer | `1` |
| `ir_mel_max_frame_bytes` | integer | yes | none | Bytes allocated for each local image buffer registered with the IR MEL channel. Size this value for the largest expected Mono8 frame. | Positive integer | `1048576` |
| `ir_mel_buffer_pool_count` | integer | yes | none | Number of local image buffers registered with the IR MEL channel before the channel is enabled. | Positive integer | `24` |
| `ir_mel_channel` | object | yes | none | IR MEL channel configuration details. | Object with required keys | `{...}` |
| `owp_uri` | string | yes | none | Sleet UCI/OWP WebSocket URI. Hostnames are not supported. `IR_SEARCH_SKILL_SLEET_BIND_PORT` overrides the port when set. | `ws://<ipv4>:<port>` or `ws://<ipv4>:<port>/<path>` | `"ws://127.0.0.1:21402"` |
| `owp_service_id` | string | yes | none | OWP service identifier sent in `INIT`. | Valid OWP identifier | `"ir-search-and-track-skill"` |
| `owp_schema_version` | string | yes | none | UCI schema version sent in `INIT` and written into published messages. | Non-empty string | `"002.5.0"` |
| `owp_versions` | string array | yes | none | OWP protocol versions offered during `INIT`. | Non-empty array of non-empty strings | `["1.0"]` |
| `position_subscription_id` | string | yes | none | Subscription identifier for `PositionReport` messages. | Valid OWP identifier | `"pos1"` |
| `position_topic` | string | yes | none | OWP topic used for the `PositionReport` subscription. | Valid OWP identifier | `"mission.position-report"` |
| `observation_topic` | string | yes | none | OWP topic used when publishing `ObservationMeasurementReport` messages. | Valid OWP identifier | `"mission.observation-measurement-report"` |
| `system_uuid` | string | no | none | Explicit legacy override for the UCI SystemID. Must be a valid 36-character hyphenated UUID string. If not provided, it is deterministically generated. | 36-character hyphenated UUID | `"00000000-0000-0000-0000-000000000000"` |
| `system_name` | string | yes | none | Identity name used to deterministically generate UUIDv5 SystemID and ServiceID values. | Non-empty string | `"supercell"` |
| `mission_name` | string | yes | none | Identity name used to deterministically generate the UCI MissionID included in ServiceStatus headers. Overridden by `IR_SEARCH_SKILL_MISSION_NAME` when set. | 1-256 visible ASCII characters | `"mission"` |
| `namespace_uuid` | string | yes | none | Realm UUID used to deterministically generate UUIDv5 SystemID/ServiceID/MissionID values. Overridden by `IR_SEARCH_SKILL_NAMESPACE_UUID` when set. | 36-character hyphenated UUID | `"507e1ce1-1111-4444-8888-507e1ce11111"` |
| `service_name` | string | yes | none | Identity name used alongside `system_name` to deterministically generate the UUIDv5 ServiceID, and used as the UCI `ServiceStatus.MessageData.ServiceID.DescriptiveLabel` value. | 1-32 visible ASCII characters | `"ir-search-and-track"` |
| `status_report_rate_hz` | number | yes | none | Rate at which ServiceStatus messages are published. | Positive double `> 0.0` | `1.0` |
| `service_status_topic` | string | yes | none | OWP topic used when publishing ServiceStatus messages. | Valid OWP identifier | `"mission.service-status"` |

**`ir_mel_channel` object keys:**

| Key | Type | Required | Default | Description | Valid values | Example |
|---|---|---|---|---|---|---|
| `aperture_config_id` | string | yes | none | ID of the aperture configuration to attach. | Non-empty string | `"config-1"` |
| `channel_id` | string | yes | none | UCI UUID identifying the MEL channel. | 36-character hyphenated UUID | `"11111111-1111-1111-1111-111111111111"` |
| `platform_id` | string | yes | none | UCI UUID identifying the platform. | 36-character hyphenated UUID | `"22222222-2222-2222-2222-222222222222"` |
| `sensor_location` | object | yes | none | Sensor physical offset and location ID. | Object with required keys | `{...}` |

**`sensor_location` object keys:**

| Key | Type | Required | Default | Description | Valid values | Example |
|---|---|---|---|---|---|---|
| `offset_x` | number | yes | none | Forward offset from navigational center in meters. | Finite number | `1.0` |
| `offset_y` | number | yes | none | Right offset from navigational center in meters. | Finite number | `-1.0` |
| `offset_z` | number | yes | none | Down offset from navigational center in meters. | Finite number | `0.5` |
| `location_id` | string | yes | none | Logical location ID where the component is mounted (e.g., pylon, bay). | Non-empty string | `"nose-gimbal"` |

Example:

```json
{
  "horizontal_fov_deg": 90.0,
  "vertical_fov_deg": 45.0,
  "ir_mel_registry_path": "/etc/ir-search-and-track/ir_mel_registry.json",
  "ir_mel_id": 1,
  "ir_mel_max_frame_bytes": 1048576,
  "ir_mel_buffer_pool_count": 24,
  "ir_mel_channel": {
    "aperture_config_id": "00000000-0000-0000-0000-000000000000",
    "channel_id": "11111111-1111-1111-1111-111111111111",
    "platform_id": "22222222-2222-2222-2222-222222222222",
    "sensor_location": {
      "offset_x": 0.0,
      "offset_y": 0.0,
      "offset_z": 0.0,
      "location_id": "nose-gimbal"
    }
  },
  "owp_uri": "ws://127.0.0.1:21402",
  "owp_service_id": "ir-search-and-track-skill",
  "owp_schema_version": "002.5.0",
  "owp_versions": ["1.0"],
  "position_subscription_id": "pos1",
  "position_topic": "mission.position-report",
  "observation_topic": "mission.observation-measurement-report",
  "system_name": "supercell",
  "mission_name": "mission",
  "namespace_uuid": "507e1ce1-1111-4444-8888-507e1ce11111",
  "service_name": "ir-search-and-track",
  "status_report_rate_hz": 1.0,
  "service_status_topic": "mission.service-status"
}
```

### CLI flags

| Flag | Required | Description |
|---|---|---|
| `--config <path>` | yes | Path to the JSON configuration file. |

### Environment variables

Environment values override JSON config values only for the fields listed here. Unset environment variables use the JSON config value. Empty environment variables are configuration errors.

| Variable | Overrides | Description | Valid values |
|---|---|---|---|
| `IR_SEARCH_SKILL_SLEET_BIND_PORT` | Port component of `owp_uri` | Sleet UCI/OWP WebSocket TCP port. The configured URI host and path are preserved. | Decimal TCP port `1..65535` |
| `IR_SEARCH_SKILL_NAMESPACE_UUID` | `namespace_uuid` | Realm UUID used for deterministic UCI SystemID, ServiceID, and MissionID generation. | 36-character hyphenated UUID |
| `IR_SEARCH_SKILL_MISSION_NAME` | `mission_name` | Identity name used to deterministically generate the UCI MissionID. | 1-256 visible ASCII characters |
| `IR_SEARCH_SKILL_LOG_LEVEL` | n/a | Runtime log level. Defaults to `info` (includes a 60-second periodic pipeline rate summary); `debug` adds 5-second IR frame and detection sample counters; `trace` adds per-observation logs and IR frame dumps. | `info`, `debug`, or `trace` |
| `IR_SEARCH_SKILL_DEBUG_FRAME_DIR` | n/a | Directory used for trace-level IR frame dumps. Defaults to `/home/app/debug-data` in the container image. | Non-empty filesystem path |

Precedence: environment variables > JSON config file > no code default for required port and address values.

## Detector parameters

Detector behavior is configured in code with `irst::DetectorConfig`.

| Field | Type | Required | Default | Description |
|---|---:|---|---:|---|
| `threshold` | `std::uint8_t` | no | `100` | Row-background-subtracted pixel values must be greater than this threshold to enter a target blob. |
| `min_area` | `int` | no | `2` | Minimum connected-component area, in pixels, accepted as a target. |
| `max_area` | `int` | no | `1024` | Maximum connected-component area, in pixels, accepted as a target. |
| `max_targets` | `std::size_t` | no | `16` | Maximum number of target detections returned per frame (ordered by descending peak intensity prior to spatial ordering). |

## Angle mapping parameters

Angle mapping uses the configured FOV values and the frame size supplied with each mapping call. Boresight is derived from the frame size as `((width - 1) / 2, (height - 1) / 2)`. Edge pixel centers map to the configured FOV boundaries.

## C2 client settings

The C2 client library is configured by the caller through explicit constructor values. The runtime maps the JSON config keys above directly into `irst::SleetClientConfig`.

| Setting | Type | Required | Default | Description |
|---|---|---:|---|---|
| `owp_uri` | string | yes | none | Sleet UCI/OWP WebSocket URI using `ws://<ipv4>:<port>` or `ws://<ipv4>:<port>/<path>`. Hostnames are not supported. `IR_SEARCH_SKILL_SLEET_BIND_PORT` overrides the port when set. |
| `owp_service_id` | string | yes | none | OWP service identifier used in the `INIT` frame. |
| `owp_schema_version` | string | yes | none | UCI schema version requested in the `INIT` frame. |
| `owp_versions` | string list | yes | none | Accepted OWP protocol versions sent in the `INIT` frame. |
| `position_subscription_id` | string | yes | none | Subscription identifier for `PositionReport` messages. |
| `position_topic` | string | yes | none | OWP topic used for the `PositionReport` subscription. |
| `observation_topic` | string | yes | none | OWP topic used when publishing `ObservationMeasurementReport` messages. |
| `system_uuid` | string | no | none | Explicit legacy override for the UCI SystemID. Must be a valid 36-character hyphenated UUID string. If not provided, it is deterministically generated. |
| `system_name` | string | yes | none | Identity name used to deterministically generate UUIDv5 SystemID and ServiceID values. |
| `mission_name` | string | yes | none | Identity name used to deterministically generate the UCI MissionID included in ServiceStatus headers. Overridden by `IR_SEARCH_SKILL_MISSION_NAME` when set. |
| `namespace_uuid` | string | yes | none | Realm UUID used to deterministically generate UUIDv5 SystemID/ServiceID/MissionID values. Overridden by `IR_SEARCH_SKILL_NAMESPACE_UUID` when set. |
| `service_name` | string | yes | none | Identity name used to generate UUIDv5 ServiceID and used as the UCI `ServiceStatus.MessageData.ServiceID.DescriptiveLabel` value. Must be 1-32 visible ASCII characters. |
| `status_report_rate_hz` | number | yes | none | Rate at which ServiceStatus messages are published. |
| `service_status_topic` | string | yes | none | OWP topic used when publishing ServiceStatus messages. |

OWP identifiers must contain only letters, digits, `_`, `-`, or `.`. C2 transport operations use a 30-second timeout and fail the runtime when Sleet stalls during connect, WebSocket handshake, OWP initialization, subscription, receive, publish, or acknowledgment handling.

## Failure modes

The application will exit with a non-zero code on unrecoverable configuration and startup errors:
* Command line arguments are missing or invalid
* JSON config file is missing, empty, malformed, or fails required schema validation
* OWP identifiers contain invalid characters
* OWP/Sleet binding fails or requires a port out of range
* `ir_mel_registry_path` is missing or unreadable
* `ir_mel_id` is missing from the registry or malformed
* Target `libir_mel.so` fails to `dlopen`
* Required `getControl` symbol is missing
* IR MEL `getControl` returns `nullptr`
* IR MEL `Control::init` fails
* IR MEL does not advertise required capabilities (`IRSTImage`, `CommandAndControl`, `Mono`, 8-bit depth)
* IR MEL channel creation (`attachChannel`) fails
* `enable` on the C2 channel fails
* The runtime fails to send the `Operate` / `TaskSched` mode command, it times out, or the command returns an invalid result or rejection

Recoverable runtime errors (e.g. Sleet disconnections, frame ingestion timeouts) will cause the `ir-search-and-track` service loop to exit, print a warning, and retry after a 2-second delay.

## Build variables

The Makefile supports the following build variables.

| Variable | Default | Description |
|---|---:|---|
| `BUILD_DIR` | `/build/build` in CI builder image; `build` otherwise | CMake build directory. |
| `SOURCE_DIR` | `/build` when `BUILD_DIR=/build/build`; `.` otherwise | CMake source directory. |
| `CMAKE_BUILD_TYPE` | `Release` when `BUILD_DIR=/build/build`; `Debug` otherwise | CMake build type. |
| `VCPKG_ROOT` | `/opt/vcpkg` | Location of the vcpkg installation used by CMake. |
| `CMAKE_TOOLCHAIN_FILE` | `$(VCPKG_ROOT)/scripts/buildsystems/vcpkg.cmake` | CMake toolchain file used for vcpkg integration. |
| `VCPKG_INSTALLED_DIR` | `/build/vcpkg_installed` when present or `CONTAINER=1`; `build/vcpkg_installed` otherwise | Installed vcpkg package directory passed to CMake. |
| `VCPKG_MANIFEST_INSTALL` | `OFF` when `/build/vcpkg_installed` is present or `CONTAINER=1`; `ON` otherwise | Controls whether CMake runs `vcpkg install` during configuration. |
| `IMAGE_NAME` | `ir-search-and-track` | Container image base name. |
| `TAG` | `latest` | Runtime, builder, and dev image tag. |
| `BUILD_VOL` | `ir-search-and-track-build` | Podman volume mounted at `/workspace/build` when `CONTAINER=1`. |
| `VCPKG_DOWNLOADS_VOL` | `ir-search-and-track-vcpkg-downloads` | Podman volume mounted at `/opt/vcpkg/downloads` when `CONTAINER=1`. |
| `COMPOSE` | `podman-compose` | Compose command used by `make compose-up`, `make compose-build-up`, and `make compose-dev-up`. |
| `CI_SERVER_FQDN` | `gitlab.com` | GitLab server FQDN used to derive `CI_API_V4_URL` and dependency clone URLs. |
| `CI_REGISTRY` | `registry.gitlab.com` | Container registry host used to derive `SQUALL_MEL_REGISTRY`. |
| `HELLO_WORLD_SK_NAMESPACE` | `open-arsenal/ams-gra/hello-world-sk` | Root HWSK namespace used to derive Squall registry, package project, and dependency clone paths. |
| `SQUALL_MEL_VERSION` | `<version>` | Integration release version used to derive package and image references. |
| `IR_MEL_INTERFACE_VERSION` | `v2026.11.01` | Git tag or branch cloned for `interfaces/ir-mel` when `vendor/ams-interfaces` is fetched from Git. |
| `COMMON_MEL_INTERFACE_VERSION` | `v2026.11.01` | Git tag or branch cloned for `interfaces/common-mel` when `vendor/ams-interfaces` is fetched from Git. |
| `AMS_MATH_VERSION` | `v2026.11.01` | Git tag or branch cloned for `libraries/ams-math` when `vendor/ams-interfaces` is fetched from Git. |
| `SQUALL_MEL_REGISTRY` | `$(CI_REGISTRY)/$(HELLO_WORLD_SK_NAMESPACE)/sensors/squall` | Registry namespace used for integration image references (defaults to Squall). |
| `SQUALL_OPTICAL_IMAGE` | `$(SQUALL_MEL_REGISTRY)/ir:$(SQUALL_MEL_VERSION)` | Optical image reference for integration environments. Local validation does not pull this image. |
| `SQUALL_COULOIR_IMAGE` | `$(SQUALL_MEL_REGISTRY)/couloir:$(SQUALL_MEL_VERSION)` | Couloir image reference for integration environments. Local validation does not pull this image. |
| `LA_CAL_HARNESS_VERSION` | `<version>` | Shared `la-cal-harness` image version used by local smoke validation. |
| `LA_CAL_HARNESS_IMAGE` | `$(CI_REGISTRY)/$(HELLO_WORLD_SK_NAMESPACE)/test/la-cal-harness:$(LA_CAL_HARNESS_VERSION)` | Shared `la-cal-harness` image providing `la-cal-mock-server` for the local compose-backed smoke test. |
| `IR_MEL_LIBRARY_PATH` | `vendor/libs/libir_mel.so` | Local path validated by integration artifact checks. Runtime image builds validate and package the file staged in the builder image at the canonical path `vendor/libs/libir_mel.so`; CI downloads to that path during builder-image creation, and local developers place the library there before integration validation and image packaging. |
| `CI_API_V4_URL` | `https://$(CI_SERVER_FQDN)/api/v4` (`https://gitlab.com/api/v4` locally) | GitLab API base URL used to derive the integration package download URL. |
| `SQUALL_MEL_PACKAGE_PROJECT` | URL-encoded Squall implementation project path | GitLab project identifier used in the package download URL. |
| `SQUALL_MEL_PACKAGE_NAME` | `squall` | Generic package name used for integration release downloads. |
| `SQUALL_MEL_PACKAGE_URL` | Derived from the package API URL, project, package name, and `SQUALL_MEL_VERSION` | Download URL for the integration `libsquall_ir_mel.so` honored by `make ensure-interfaces` when overridden. |

### CI variables

The CI job shell resolves Squall relative to the skill's namespace. Package downloads and default prerequisite image references use the same Squall project and release. The local Makefile defaults are listed above.

| Variable | Default | Description |
|---|---|---|
| `SQUALL_MEL_VERSION` | Project default in [`.gitlab-ci.yml`](../.gitlab-ci.yml) | Squall MEL package and adapter image version. |
| `HELLO_WORLD_SK_NAMESPACE` | `open-arsenal/ams-gra/hello-world-sk` | Root HWSK namespace on the current GitLab server (`${HELLO_WORLD_SK_NAMESPACE}/sensors/squall`), used for package downloads and the default image registry prefix. |
| `SQUALL_MEL_REGISTRY` | `${CI_REGISTRY}/<resolved Squall project path>` | Registry prefix for the Squall OMS IR adapter image (`${SQUALL_MEL_REGISTRY}/oms-ir-adapter:<resolved version>`). |

Non-empty `HELLO_WORLD_SK_NAMESPACE` and `SQUALL_MEL_REGISTRY` CI variables override their respective defaults.

### Integration release prerequisites

The skill is agnostic to the specific MEL implementation, but integration testing uses the Squall implementation as its default integration. The default integration release version is `<version>`. That release must provide:

* `libir_mel.so` (distributed by Squall as `libsquall_ir_mel.so`), staged into the builder container from `SQUALL_MEL_IMAGE` (`${SQUALL_MEL_REGISTRY}/oms-ir-adapter:<resolved version>`) or fetched locally to `vendor/libs/libir_mel.so` via `make ensure-interfaces`.

### IR MEL artifact validation

`make ir-mel-artifact-validate`, `make integration-smoke`, and runtime image packaging require `IR_MEL_LIBRARY_PATH` to point to a staged integration IR MEL shared library. Foundational source targets such as `make build`, `make gate-fast`, and `make gate` do not require artifacts from Squall or other implementations. Runtime image builds validate the canonical artifact inside the Containerfile builder stage and copy `/build/vendor/libs/libir_mel.so` into `/usr/lib64/`, so the packaged file is the same file validated during builder-image creation. Validation fails if the file is missing, empty, not a readable ELF shared object, built for a different architecture, or missing the expected IR MEL factory exports.

Expected exports are `getControl`. Legacy `create*Channel` exports are permitted but unused. Runtime startup uses `getControl` to command `MFA_State::Operate` via C2 and receive Mono8 frames via the image channel.

### Integration smoke validation

`make integration-smoke` runs the compose-backed integration smoke test using the source-mounted build from `make dev-build`. The smoke test requires these local assets before it starts:

* `vendor/libs/libir_mel.so`
* `$(IRST_DEV_IMAGE)`, defaulting to the local IRST dev image tag
* the cached `$(BUILD_VOL)` build volume populated by `make dev-build`
* `$(SQUALL_OPTICAL_IMAGE)`, defaulting to the Squall integration ir image `registry.gitlab.com/open-arsenal/ams-gra/hello-world-sk/sensors/squall/ir:<version>`
* `$(SQUALL_COULOIR_IMAGE)`, defaulting to the Squall integration couloir image `registry.gitlab.com/open-arsenal/ams-gra/hello-world-sk/sensors/squall/couloir:<version>`

The smoke harness starts a local DIS fixture that broadcasts deterministic ownship and target Entity State PDUs to the integration implementation's IR environment source. It starts the Squall optical sensor without a separate mode-command CLI because the runtime commands the optical MFA to operate through IR MEL C2. Local validation does not download the shared library, pull container images, or rebuild the runtime image. It runs the current source build from the cached dev build volume so smoke validation matches the working tree. CI downloads the integration IR MEL library to `vendor/libs/libir_mel.so` during builder-image creation and checks that the referenced integration release images can be pulled during runtime image packaging.

The smoke harness renders temporary runtime config files from checked-in fixture configs before starting compose. Environment variables override the checked-in smoke config values; unset environment variables use the checked-in config value, and empty environment variables are configuration errors. The checked-in values match the integration allocation.

| Variable | Overrides | Description |
|---|---|---|
| `IR_SEARCH_SKILL_SLEET_BIND_PORT` | OWP fixture listen port and IRST Sleet URI port | Sleet UCI/OWP WebSocket TCP port. |
| `IR_SEARCH_SKILL_DIS_MULTICAST_IP` | Optical DIS multicast group | DIS EntityState multicast group. |
| `IR_SEARCH_SKILL_DIS_PORT` | Optical DIS UDP port | DIS EntityState ingest port. |
| `IR_SEARCH_SKILL_DIS_MULTICAST_IFACE` | Optical DIS multicast interface used by the smoke fixture | IPv4 interface used for DIS multicast publication. |
| `IR_SEARCH_SKILL_COULOIR_METRICS_HOST` | Couloir health/metrics host used by the smoke harness | Couloir health, status, and Prometheus metrics endpoint host. |
| `IR_SEARCH_SKILL_COULOIR_METRICS_PORT` | Couloir health/metrics port | Couloir health, status, and Prometheus metrics endpoint. |
| `IR_SEARCH_SKILL_OPTICAL_HEALTH_HOST` | Optical health host | Optical health and status endpoint host. |
| `IR_SEARCH_SKILL_OPTICAL_HEALTH_PORT` | Optical health port | Optical health and status endpoint port. |
| `IR_SEARCH_SKILL_OPTICAL_METRICS_PORT` | Optical metrics port | Optical Prometheus metrics endpoint. |

## Compose networking

The default compose file uses the published runtime image, host networking, and the image's default `/etc/ir-search-and-track/config.json`. Host networking keeps host-local Sleet OWP WebSocket/TCP and optical sensor endpoints visible to the container.
