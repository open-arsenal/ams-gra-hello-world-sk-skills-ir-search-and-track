# Decisions

## C++ build and dependency management

The project uses CMake with vcpkg manifest mode. This keeps C++ dependency declarations in `vcpkg.json` and allows the CMake toolchain integration to install dependencies during configuration.

## vcpkg pin

The container build pins vcpkg with `VCPKG_REF=9e593bb18ea69cc5095e012465dcd675a822ed0d`. Pinning the package manager source makes dependency resolution and container builds reproducible.

## Detector algorithm

The detector uses a lightweight OpenCV pipeline: row-mean background subtraction, static thresholding, connected components, and intensity-weighted centroid extraction. This matches the fixed mono8 frame format and avoids introducing tracking or C2 dependencies into the detector library.

## Test data

Unit tests use synthetic 320x200 mono8 frames for focused detector behavior and committed raw mono8 fixtures for golden-frame coverage. This keeps detector tests deterministic while still validating real detector behavior and target coordinates.

## OpenCV dependency footprint

The vcpkg manifest disables OpenCV default features. The detector only requires OpenCV core and image-processing functionality, so disabling default features avoids pulling GUI, DNN, and image codec dependencies into the builder image.

## Runtime FOV configuration

The runtime requires `--config <path>` and reads fixed field-of-view values from JSON. FOV values are expressed in degrees for operator readability and converted to radians before angle mapping.

## Pixel-to-angle convention

Angle mapping derives boresight from each supplied frame size as `((width - 1) / 2, (height - 1) / 2)`. This keeps even-sized frames symmetric, maps edge pixel centers to FOV boundaries, and uses positive elevation for rows above boresight.

## UCI/OWP client boundaries

Sleet URI, service ID, schema version, OWP versions, PositionReport topic, and ObservationMeasurementReport topic are explicit caller-supplied settings. The client library avoids deployment-specific defaults and reports protocol or transport errors as exceptions so runtime integration can treat C2 loss as fatal. It uses separate receive and publish WebSocket sessions so a blocked subscription read cannot prevent outgoing report publication.

## Minimal ObservationMeasurementReport construction

The client library provides a minimal UCI `ObservationMeasurementReport` builder that matches the required UCI message structure. Report and measurement identifiers (`ObservationMeasurementReportID` and `MeasurementID`) are derived via UUIDv5 under the skill's `ServiceID` namespace using a per-run nonce, the frame UTC timestamp, and a monotonic sequence counter so identifiers remain unique across restarts. Smoke validation uses `la-cal-mock-server` from `LA_CAL_HARNESS_IMAGE` to capture published OWP messages.

## Runtime C2 configuration

The runtime JSON config uses explicit OWP-prefixed setting names for shared C2 values: `owp_uri`, `owp_service_id`, `owp_schema_version`, `owp_versions`, `position_subscription_id`, `position_topic`, and `observation_topic`. The OWP prefix distinguishes external runtime configuration keys from internal `SleetClientConfig` field names and protocol frame fields.

## IR MEL configuration registry pattern

The JSON config uses `ir_mel_registry_path` and `ir_mel_id` as top-level fields to locate the configured IR MEL shared library dynamically at runtime. The deeply nested struct required by `ams::iface::irmel::Config` (UUIDs, sensor offsets, and aperture config ID) is scoped under an `ir_mel_channel` sub-object. We chose this hybrid layout to keep registry selection explicit while grouping the verbose IR MEL channel configuration cleanly.

## IR MEL factory-symbol loading

The runtime loads `libir_mel.so` with POSIX `dlopen`, resolves the `getControl` factory symbol, and calls it. The runtime invokes `init` and `attachChannel` on the returned `Control` interface, passing channel-specific `Config` payloads so C2 is created as `CommandAndControl` and image ingestion is created as `IRSTImage`. The returned channels keep the loaded shared object alive through shared ownership so channel destruction happens before `dlclose`.

## LOS ObservationMeasurementReport publication

The runtime publishes angle-only detections as UCI `ObservationMeasurementReport` messages with `MeasurementKinematics.LOS_AzEl`. Internal mapper azimuth remains boresight-relative and may be negative, while published UCI azimuth is wrapped into the non-negative UCI azimuth range. `LOS_AzEl.Reference` is `BODY`, and `ReferenceKinematics` is derived from the latest cached `PositionReport.MessageData.InertialState.Position`.

## Position-gated publication

The runtime skips publishing detections until at least one valid `PositionReport` has been cached. This avoids publishing LOS measurements without the reference kinematics required by the UCI measurement structure.

## C2 operation timeouts

The C2 client accepts only IPv4-literal Sleet WebSocket URIs and applies a timeout to each TCP and WebSocket operation. Removing hostname resolution keeps fail-fast transport behavior bounded without adding DNS cancellation logic.

## Runtime failure policy

The runtime separates static deployment/configuration failures from transient dependency failures. Invalid command lines and invalid config contents exit with code `2`; missing config files and fatal startup errors exit non-zero. Missing or malformed IR MEL registries, `dlopen` failures, missing factory symbols, and null factory results are fatal because retrying cannot repair an invalid provider contract. Sleet outages, publish/receive failures, image-channel startup failures, provider rejections of `MFA_State::Operate`, IR frame stalls, and prolonged invalid-frame streams are retried indefinitely after publishing a best-effort degraded `ServiceStatus` when C2 is available.

## IR MEL startup buffer pool

The runtime allocates a local host-memory buffer pool before enabling the IR MEL image channel. `ir_mel_max_frame_bytes` controls each buffer size, and `ir_mel_buffer_pool_count` controls how many buffers are registered. Runtime startup puts channel handles and registered buffers in one owner before registration begins, so failures during registration, enablement, or operation commands tear down provider channel state before releasing buffers. Buffer registration, channel enable, and IR MEL C2 `MFA_State::Operate` command rejections stop the current runtime attempt and retry because the optical MFA may reject operation transiently. Structural C2 control-path failures such as send/response exceptions, timeouts, or null mode responses exit non-zero because the runtime cannot safely control the optical MFA through an invalid control path.

## IR MEL Buffer lifetime management

The AMS GRA IR MEL interface supplies `Buffer` instances via `std::shared_ptr` but requires an explicit `release()` call instead of relying on the pointer's reference count. We enforce this boundary using a move-only `QueuedImage` RAII wrapper that guarantees `Buffer::release()` is called exactly once upon frame destruction, whether the frame is processed by the pipeline or dropped from a full queue.

## IR MEL frame validation

Frame dimensions come from the IR MEL `FrameHeader` rather than a fixed detector resolution. Unsupported formats, invalid dimensions, null image addresses, and frames requiring more bytes than the supplied buffer size are reported as warnings and skipped without publishing measurements. If no valid frame is processed for 5 seconds, the runtime reports degraded status and restarts the runtime attempt.

## IR MEL release artifact validation

Runtime image packaging treats `vendor/libs/libir_mel.so` as the canonical pre-staged IR MEL release artifact. Foundational source build and validation targets do not require this artifact. `SQUALL_MEL_VERSION` defaults to `<version>` and derives both package-download and Squall image references. Implementation-specific local validation checks only the staged shared library and does not pull Squall images. CI downloads the same package artifact during builder-image creation, the Containerfile builder stage validates it, and runtime image packaging copies that validated artifact from the builder image.

## Squall image reference policy

Squall optical and Couloir image references are configuration values derived from the Squall implementation registry namespace and `SQUALL_MEL_VERSION`. Foundational source validation does not require those images. `integration-smoke` validation requires them to exist locally because Squall implementation source builds can create matching local tags for local development.

## ServiceStatus model identity

The runtime uses `service_name` as the descriptive label on `ServiceStatus.MessageData.ServiceID`. UCI defines the label as a visible string, so it is configured separately from runtime UUID identity and OWP service identifiers. `mission_name` is resolved with the same namespace UUID strategy and emitted as `MessageHeader.MissionID` because Sleet deployments require mission-scoped status messages.

## integration smoke validation

`make integration-smoke` runs a compose-backed smoke test against pre-staged Squall optical and Couloir images plus the staged Squall IR MEL shared library. CI pre-stages the Squall implementation shared library and validates that the referenced release images are available, while the compose-backed smoke remains local because the CI validation job runs inside the project builder image without a compose-capable container runtime.
