# Architecture

IR Search and Track is a C++20 project with a runtime executable, a detector library, an angle mapper, an IR MEL integration pipeline, and a UCI/OWP Data/C2 client library.

## Components

### Runtime executable

`ir-search-and-track` is the container entrypoint. It requires `--config <path>`, parses fixed field-of-view, IR MEL registry settings, image buffer pool settings, and Sleet UCI/OWP settings from a JSON config file, applies supported environment overrides, loads the AMS GRA IR MEL dynamically, registers image buffers, enables the image channel, connects to Sleet, subscribes to `PositionReport`, and starts continuous processing.

At runtime, one thread receives Sleet `PositionReport` messages and updates the latest-position cache, and another thread publishes periodic `ServiceStatus` messages. A second thread is spawned by the IR MEL implementation, pushing `QueuedImage`s into the thread-safe `ImageFrameQueue`. The main thread pops frames from the queue, detects targets, maps detections to line-of-sight angles, and publishes `ObservationMeasurementReport` messages when at least one `PositionReport` has been cached.

Invalid command-line usage, unreadable config files, malformed JSON, missing fields, invalid FOV values, dynamic library loading failures, invalid C2 settings, Sleet connection failures, C2 protocol failures, malformed `PositionReport` data, detector failures, or publish failures cause the process to exit non-zero.

### Configuration loader

The configuration loader reads JSON using `nlohmann-json` and validates these required fields:

1. `horizontal_fov_deg`
2. `vertical_fov_deg`
3. `ir_mel_registry_path`
4. `ir_mel_id`
5. `ir_mel_channel` (and nested properties)
6. `owp_uri`
7. `owp_service_id`
8. `owp_schema_version`
9. `owp_versions`
10. `position_subscription_id`
11. `position_topic`
12. `observation_topic`
13. `ir_mel_max_frame_bytes`
14. `ir_mel_buffer_pool_count`
15. `status_report_rate_hz`
16. `service_status_topic`
17. `system_name`
18. `mission_name`
19. `namespace_uuid`
20. `service_name`

Both FOV values must be finite numbers where `0 < value <= 360.0`. The `ir_mel_registry_path` and `system_name` must be non-empty strings. `mission_name` must be 1-256 visible ASCII characters and `service_name` must be 1-32 visible ASCII characters. `ir_mel_max_frame_bytes` and `ir_mel_buffer_pool_count` must be positive integers. `channel_id`, `platform_id`, and `namespace_uuid` must be valid 36-character hyphenated UUID strings. The Sleet URI host must be an IPv4 address, the Sleet URI port must be in `1..65535`, and OWP identifiers must contain only ASCII letters, digits, `_`, `-`, or `.`. `IR_SEARCH_SKILL_SLEET_BIND_PORT` overrides the configured Sleet URI port when set; `IR_SEARCH_SKILL_NAMESPACE_UUID` overrides the configured namespace UUID; `IR_SEARCH_SKILL_MISSION_NAME` overrides the configured mission name.

### Detector library

The detector library processes OpenCV mono8 frames:

1. Accept a `CV_8UC1` mono8 frame.
2. Compute the mean pixel value for each row.
3. Subtract the row mean from each pixel, clamping negative residuals to zero.
4. Threshold the residual image to produce a binary target mask.
5. Run connected-component extraction on the mask.
6. Filter components by configured pixel area.
7. Compute an intensity-weighted centroid and peak residual intensity for each accepted component.
8. Cap detections at `max_targets` per frame (selecting highest-peak components before ordering by row and column).

Invalid pixel formats are rejected with `std::invalid_argument`.

### Angle mapper

The angle mapper projects pixel coordinates into line-of-sight azimuth/elevation angles in radians. It uses the configured fixed FOV and the frame size supplied with each mapping call.

For a frame with width `w` and height `h`, boresight is:

```text
center_col = (w - 1) / 2
center_row = (h - 1) / 2
```

Azimuth is positive to the right of boresight. Elevation is positive above boresight. Edge pixel centers map to the configured FOV boundaries.

### IR MEL interface and frame queue

The IR MEL interface provides imagery transport and abstract service integration. The runtime parses the configured `ir_mel_registry_path` to find the shared library and configuration path for `ir_mel_id`. It builds an `ams::iface::irmel::Config` payload with the channel ID, platform ID, sensor location, image listener, and `IRSTImage` channel type. It uses POSIX `dlopen` and `dlsym` to acquire the `getControl` symbol, initializes the provider using the configured path, explicitly validates that the provider advertises `IRSTImage` and `CommandAndControl` capabilities, and attaches the `ams::iface::irmel::ImageChannel` and `ams::iface::irmel::C2Channel`.

The runtime creates a pool of local host-memory `Buffer` implementations sized by `ir_mel_max_frame_bytes`, registers `ir_mel_buffer_pool_count` buffers with the image channel, and calls `enable()` after all registrations succeed. Buffer registration or enable failures are fatal startup errors. The loaded shared object remains open for the lifetime of the returned image channel.

The listener is an `ImageFrameQueue` that pushes frames asynchronously and handles explicit memory release. The main application blocks on `pop()`, validates the `FrameHeader`, extracts the `CV_8UC1` raw image pointer from the GRA `Buffer`, and passes it to the detector. Actual frame width and height come from the IR MEL `FrameHeader`; the detector and angle mapper do not use a fixed configured resolution. Frames that are not 8-bit mono, have invalid dimensions, use a null buffer address, or require more bytes than the supplied buffer size are skipped with a warning.

### Application pipeline

The application pipeline coordinates the detector, angle mapper, IR MEL interface, and Data/C2 client. For each received frame it:

1. Runs target detection.
2. Skips publication when the frame contains no detections.
3. Skips publication when no `PositionReport` has been cached.
4. Maps each target centroid into boresight-relative azimuth/elevation radians.
5. Wraps azimuth into the UCI non-negative azimuth range for `LOS_AzEl`.
6. Builds one `ObservationMeasurementReport` containing all detections from the frame.
7. Publishes the report through the C2 client.

The pipeline does not perform frame-to-frame target association.

### C2 client library

The C2 client is implemented as synchronous Boost.Beast/Asio WebSocket sessions for Sleet's OWP protocol. It uses one session for `PositionReport` subscription traffic and one session for `ObservationMeasurementReport` publication traffic. It exposes a Data/C2 abstraction that:

* upgrades with the `owp` WebSocket subprotocol
* sends `INIT` with caller-provided service ID, OWP versions, and UCI schema version
* subscribes to caller-provided `PositionReport` topic settings
* caches the latest received `PositionReport` JSON message
* publishes caller-provided `ObservationMeasurementReport` JSON messages to the configured observation topic
* publishes caller-provided `ServiceStatus` JSON messages to the configured status topic
* builds UCI `ObservationMeasurementReport` structures with optional `LOS_AzEl` measurement kinematics
* builds UCI `ServiceStatus` structures with `TimeUp` duration and explicit string states

Protocol errors, malformed frames, `-ERR` responses, operation timeouts, and transport read/write failures are reported as exceptions for the runtime to treat as fatal.

## Build and validation

The project uses CMake with vcpkg-managed `boost-beast`, `opencv4`, `gtest`, and `nlohmann-json` dependencies. It integrates AMS GRA Distro A reference interfaces and libraries by vendoring them in `vendor/ams-interfaces/` and `vendor/ams-libraries/`. Their upstream sources are:
* `irmel`: https://gitlab.com/open-arsenal/ams-gra/hello-world-sk/interfaces/ir-mel
* `mel`: https://gitlab.com/open-arsenal/ams-gra/hello-world-sk/interfaces/common-mel
* `math`: https://gitlab.com/open-arsenal/ams-gra/hello-world-sk/libraries/ams-math

Building and validation require the AMS GRA IR MEL release artifact at `vendor/libs/libir_mel.so`. Local validation checks that the file is present, non-empty, an ELF shared object for the local architecture, and exports only the expected GRA IR MEL factory symbols. The runtime image copies the validated builder-image artifact to `/usr/lib64/libir_mel.so` and includes a small `dlopen()` smoke executable used by image validation.

`SQUALL_MEL_VERSION` is used to control the version of the Squall MEL implementation. It derives integration package and image references (using Squall as the default integration). The integration release for that version must include `libir_mel.so` (distributed by Squall as `libsquall_ir_mel.so`), the optical image, and the Couloir image. CI downloads `libir_mel.so` from the integration package registry during builder-image creation, then runtime image packaging reuses that builder image and verifies that the referenced integration images are available. Local validation does not download packages or pull integration images.

The integration smoke test (`make integration-smoke`) runs a compose-backed smoke test with the source-mounted IRST dev image and cached build output, the staged integration IR MEL library, the integration optical image, the integration Couloir image, a local OWP fixture, and a deterministic DIS fixture. The smoke test switches the optical runtime to `OPERATIONAL`, drives the integration implementation's IR environment source with DIS ownship and target PDUs, receives Mono8 frames through the GRA IR MEL path, and passes after the fixture observes both `ServiceStatus` and `ObservationMeasurementReport` publications.
