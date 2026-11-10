# External Interface Contracts

## Inputs

### Runtime command line

* **Direction:** Input
* **External party:** Operator, shell, process supervisor, or container runtime
* **Transport:** Process arguments
* **Schema:** `ir-search-and-track --config <path>`
* **Validation:** Exactly one `--config <path>` argument pair is required. The path must be non-empty.
* **Error handling:** Invalid usage exits non-zero and writes usage text to standard error.
* **Security:** The config path is treated as local process input. Secrets are not accepted through command-line arguments.

### JSON configuration file

* **Direction:** Input
* **External party:** Operator, deployment configuration, or mounted container file
* **Transport:** Local file read from the path supplied by `--config`
* **Schema:** JSON object with required fields:
  * `horizontal_fov_deg`: finite number where `0 < value <= 360.0`
  * `vertical_fov_deg`: finite number where `0 < value <= 360.0`
  * `ir_mel_registry_path`: non-empty string
  * `ir_mel_id`: integer
  * `ir_mel_channel`: object containing:
    * `aperture_config_id`: non-empty string
    * `channel_id`: valid 36-character hyphenated UUID string
    * `platform_id`: valid 36-character hyphenated UUID string
    * `sensor_location`: object containing `offset_x` (number), `offset_y` (number), `offset_z` (number), and `location_id` (non-empty string)
  * `ir_mel_max_frame_bytes`: positive integer
  * `ir_mel_buffer_pool_count`: positive integer
  * `owp_uri`: string that must use `ws://<ipv4>:<port>` or `ws://<ipv4>:<port>/<path>`, and the port must be a decimal integer where `1 <= port <= 65535`. Hostnames are not supported.
  * `owp_service_id`: non-empty string (OWP identifiers must contain only ASCII letters, digits, `_`, `-`, or `.`)
  * `owp_schema_version`: non-empty string
  * `owp_versions`: non-empty string array containing only non-empty strings
  * `position_subscription_id`: non-empty string (OWP identifiers must contain only ASCII letters, digits, `_`, `-`, or `.`)
  * `position_topic`: non-empty string
  * `observation_topic`: non-empty string
  * `system_name`: non-empty string
  * `mission_name`: non-empty string
  * `namespace_uuid`: valid 36-character hyphenated UUID string
  * `service_name`: string containing 1-32 visible ASCII characters
  * `status_report_rate_hz`: positive finite number
  * `service_status_topic`: non-empty string
* **Optional Schema Fields:**
  * `system_uuid`: valid 36-character hyphenated UUID string
* **Environment overrides:** `IR_SEARCH_SKILL_SLEET_BIND_PORT` overrides the port component of `owp_uri` when set. The configured URI host and path are preserved. `IR_SEARCH_SKILL_NAMESPACE_UUID` overrides `namespace_uuid` and `IR_SEARCH_SKILL_MISSION_NAME` overrides `mission_name`. Environment variables have precedence over the JSON config file. Unset environment variables use the JSON config value; empty environment variables are configuration errors.
* **UUIDv5 Resolution Strategy:** `ServiceID` and `SystemID` are deterministically generated at startup using UUIDv5. The realm is derived from the `IR_SEARCH_SKILL_NAMESPACE_UUID` environment variable, then the `namespace_uuid` config key. The identity for `SystemID` is the `system_name`. The identity for `ServiceID` is dynamically generated as `system_name + ".service." + service_name`. If `system_uuid` is provided in the config, it overrides the generated `SystemID`. Published `ObservationMeasurementReportID` and `MeasurementID` values are derived with UUIDv5 under the resolved `ServiceID` namespace from the per-run nonce, UTC timestamp, and monotonic sequence counter.
* **Error handling:** Unreadable files, malformed JSON, missing required fields, invalid FOV values, invalid UUID formats, invalid status model values, invalid C2 settings, or Sleet connection failures exit non-zero and write an error to standard error.
* **Security:** No secrets are required or logged.

### AMS GRA IR MEL implementation artifact

* **Direction:** Input
* **External party:** A compliant AMS GRA IR MEL implementation package registry or operator staging a local artifact
* **Transport:** CI package download or local filesystem staging
* **Schema:** `libir_mel.so` staged at the canonical path `vendor/libs/libir_mel.so` before builder-image creation. The runtime image copies `/build/vendor/libs/libir_mel.so` from the builder image to `/usr/lib64/libir_mel.so`. `SQUALL_MEL_VERSION` defaults to `<version>` and derives the integration package URL and related image references (using Squall as the integration). The integration release for that version must include `libir_mel.so` (distributed by Squall as `libsquall_ir_mel.so` and saved locally as `libir_mel.so`), the optical image, and the Couloir image. The expected IR MEL factory export is `getControl`. Legacy `create*Channel` exports are permitted but unused.
* **Validation:** Validation rejects missing files, non-regular files, empty files, non-ELF files, non-shared-object ELF files, artifacts built for a different host architecture, missing expected factory exports, and unexpected exported symbols. CI also verifies that the referenced integration optical and Couloir images are available before runtime image packaging.
* **Error handling:** Local validation exits non-zero with staging instructions when the file is absent or invalid. CI downloads the artifact during builder-image creation; failed download, failed artifact validation, or unavailable integration image references fail the pipeline.
* **Security:** The shared library is executable code loaded by the runtime. Operators and CI must source it from the expected integration release package.

### AMS GRA IR MEL frame input

* **Direction:** Input
* **External party:** AMS GRA Distro A IR MEL implementation (`libir_mel.so`)
* **Transport:** Synchronous method callbacks via dynamically loaded shared library
* **Schema:** The `ir_mel_registry_path` JSON file maps integer IDs to a configuration object that contains an absolute `library` path pointing to `libir_mel.so` and a `config` file path. At runtime, the application parses the registry, loads the object via POSIX `dlopen`, resolves `getControl`, initializes it with the registry's `config` path, explicitly validates capabilities, and attaches `IRSTImage` and `CommandAndControl` channels using the vendored `ams::iface::irmel::Config` payload. The runtime allocates `ir_mel_buffer_pool_count` local host-memory buffers, each sized by `ir_mel_max_frame_bytes`, registers them with the returned image channel, and calls `enable()` on the C2 channel and Image channel. A thread-safe `ImageFrameQueue` is attached to receive `ImageListener::onImage` callbacks. The implementation expects `PixelFormat::Mono` and 8 `bitsPerPixel` in the `FrameHeader`; actual frame width and height also come from the `FrameHeader`. Accepted frames produce `CV_8UC1` OpenCV matrices wrapped over the GRA `Buffer` image address.
* **Validation:** The implementation rejects missing registry files, malformed JSON, missing ID mappings, non-string or empty path entries, invalid file paths (causing `dlopen` failure), missing `getControl` symbols, null factory results, missing capabilities, buffer registration failures, and channel enable failures as fatal. Frames whose header pixel format is not `Mono`, whose bit depth is not `8`, whose dimensions are invalid, whose image address is null, or whose required Mono8 byte count exceeds the supplied buffer size are skipped without processing.
* **Error handling:** Dynamic loading, factory, buffer registration, or enable failures are reported as fatal startup errors. Unsupported or oversized frames are reported as runtime warnings and skipped.
* **Security:** Requires container runtime permissions to load arbitrary shared objects configured by the registry file.
* **Reliability semantics:** Memory for images is loaned to the application via `Buffer::getImageAddress`. The thread-safe queue ensures `Buffer::release()` is explicitly called when the application has finished consuming the frame.

### UCI PositionReport subscription

* **Direction:** Input
* **External party:** Sleet UCI/OWP WebSocket server
* **Transport:** WebSocket over `ws://` with the `owp` subprotocol
* **Schema:** OWP text frames on the receive WebSocket session. The client sends `INIT <json>` and `SUB <sid> PositionReport <topic>`, then accepts `MSG <sid> <json>` payloads with a single `PositionReport` root object. Runtime publication requires `PositionReport.MessageData.SystemID` and `PositionReport.MessageData.InertialState.Position` with latitude, longitude, and timestamp fields.
* **Validation:** The client validates configured OWP identifiers, requires the selected WebSocket subprotocol to be `owp`, parses `INFO` and `PositionReport` JSON payloads, rejects `MSG` frames for unexpected subscription IDs, and rejects malformed position state when building measurement reports.
* **Error handling:** Malformed frames, `-ERR` responses, non-text WebSocket frames, disconnects, operation timeouts, read/write failures, and malformed required position state are fatal runtime errors.
* **Security:** Service ID and topics are caller-provided. No secrets are added to OWP frames by the client library.

## Outputs

### Startup banner

* **Direction:** Output
* **External party:** Process supervisor, shell, or container runtime collecting stdout
* **Transport:** Standard output
* **Schema:** UTF-8 text line: `ir-search-and-track running`
* **Validation:** Not applicable
* **Error handling:** The banner is written only after command-line parsing, config parsing, IR MEL loading, buffer registration, image-channel enablement, and Sleet connection/subscription succeed.
* **Security:** No secrets are written.

### Runtime errors

* **Direction:** Output
* **External party:** Process supervisor, shell, or container runtime collecting stderr
* **Transport:** Standard error
* **Schema:** UTF-8 text describing invalid usage, startup failure, dynamic library loading failure, C2 receive failure, malformed message data, or publish failure
* **Validation:** Not applicable
* **Error handling:** Startup or runtime exits non-zero after writing the error.
* **Security:** Error text may include the configured file path or C2 endpoint, but does not include config contents.

### UCI ServiceStatus publication

* **Direction:** Output
* **External party:** Sleet UCI/OWP WebSocket server
* **Transport:** WebSocket over `ws://` with the `owp` subprotocol
* **Schema:** OWP text frames on the publish WebSocket session. Published payloads contain a single `ServiceStatus` root object with required security information, message header, `SystemID`, `ServiceID`, `ServiceState`, `TimeUp`, and `About.Model` from `service_name`.
* **Validation:** `service_name` must be 1-32 visible ASCII characters. The runtime publishes `INITIALIZING` on startup, `NORMAL` periodically at `status_report_rate_hz`, and `DEGRADED` prior to exiting on fatal errors.
* **Error handling:** `-ERR` responses, disconnects, timeouts, or read/write failures are fatal runtime errors. When fatal startup or runtime errors occur, the runtime attempts to publish a `DEGRADED` state with the error reason before exiting.
* **Security:** Requires valid message generation. The client does not add credentials or secrets to OWP frames.
* **Reliability semantics:** Publication is periodic and best-effort according to Sleet OWP semantics.

### UCI ObservationMeasurementReport publication

* **Direction:** Output
* **External party:** Sleet UCI/OWP WebSocket server
* **Transport:** WebSocket over `ws://` with the `owp` subprotocol
* **Schema:** OWP text frames on the publish WebSocket session. The client sends `INIT <json>` and `PUB <topic> <json>`. Published payloads contain a single `ObservationMeasurementReport` root object with required security information, message header, report ID, and one `ObservationMeasurement` containing all measurements detected in the frame. Each measurement includes `MeasurementKinematics.LOS_AzEl` with `Reference` set to `BODY`, `MeasurementType` values `AZIMUTH` and `ELEVATION`, a non-negative azimuth in radians, and elevation in radians. `ReferenceKinematics` is derived from the latest cached `PositionReport.MessageData.InertialState.Position`.
* **Validation:** The client validates configured OWP identifiers and rejects publish payloads that do not have a single `ObservationMeasurementReport` root object. The runtime does not publish detections until a `PositionReport` has been cached.
* **Error handling:** `-ERR` responses, malformed acknowledgments, disconnects, operation timeouts, and read/write failures are fatal runtime errors.
* **Security:** Report IDs, timestamps, topics, and service identifiers are supplied by runtime state and configuration. The client does not add credentials or secrets to OWP frames.
* **Reliability semantics:** Publication is synchronous per report. Sleet accepts a valid `PUB` for routing, but downstream subscriber delivery is best effort according to Sleet OWP semantics.
