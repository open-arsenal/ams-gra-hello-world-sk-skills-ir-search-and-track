# IR Search and Track

[![Latest Release](https://img.shields.io/gitlab/v/release/open-arsenal/ams-gra/hello-world-sk/skills/ir-search-and-track)](https://gitlab.com/open-arsenal/ams-gra/hello-world-sk/skills/ir-search-and-track/-/releases)
[![Pipeline Status](https://img.shields.io/gitlab/pipeline-status/open-arsenal/ams-gra/hello-world-sk/skills/ir-search-and-track?branch=main)](https://gitlab.com/open-arsenal/ams-gra/hello-world-sk/skills/ir-search-and-track/-/pipelines)
[![License: Apache 2.0](https://img.shields.io/badge/License-Apache_2.0-blue.svg)](https://opensource.org/licenses/Apache-2.0)

> An AMS-GRA compliant C++ reference skill for detecting bright point targets in mono8 infrared frames, mapping detections to fixed-FOV line-of-sight angles, and publishing UCI `ObservationMeasurementReport` messages. 

This skill integrates against the Avionics/Mission Systems Government Reference Architecture (AMS-GRA) IR Mission Equipment Location (MEL) Interface Description Document (IDD) to receive hardware-accelerated video frames and execute hardware mode commands.

## Quick Start

### Container

```bash
# Run the published image
podman-compose up
```

The compose file runs with host networking so host-local Sleet and optical sensor endpoints are visible to the container. The runtime image includes a default config at `/etc/ir-search-and-track/config.json`; `IR_SEARCH_SKILL_SLEET_BIND_PORT` overrides the configured Sleet port when set.

Override the config by passing another path to the image entrypoint. Use host networking when the runtime must receive Sleet multicast traffic or connect to a host-local Sleet endpoint:

```bash
podman run --rm --network host -v "$PWD/config/default.json:/config.json:ro" \
  registry.gitlab.com/open-arsenal/ams-gra/hello-world-sk/skills/ir-search-and-track:latest \
  --config /config.json
```

### Local source build

Local builds require an AMS GRA IR MEL release artifact. The skill integrates against the generic MEL interface, but the integration testing environment uses the Squall implementation as the default example. The default integration release version is `<version>`, and that release must include:

- `libir_mel.so` (distributed by Squall as `libsquall_ir_mel.so`, which should be saved locally as `libir_mel.so`)
- `registry.gitlab.com/open-arsenal/ams-gra/hello-world-sk/sensors/squall/ir:<version>`
- `registry.gitlab.com/open-arsenal/ams-gra/hello-world-sk/sensors/squall/couloir:<version>`

Stage the shared library at the canonical build-context path before building or validating:

```bash
mkdir -p vendor/libs
cp /path/to/libir_mel.so vendor/libs/libir_mel.so
make compose-build-up
```

### Host build

Host builds require CMake, Ninja, a C++20 compiler, and vcpkg. Set `VCPKG_ROOT` if vcpkg is not installed at `/opt/vcpkg`. Place `libir_mel.so` at `vendor/libs/libir_mel.so` as described above.

```bash
VCPKG_ROOT=/path/to/vcpkg make host-build
./build/ir-search-and-track --config config/default.json
```

### Development validation

`make gate-fast` and `make gate` run source-mounted fast and full foundational build/test checks, respectively. `make integration-gate` also runs the compose-backed smoke test, so the integration optical and Couloir images (e.g., Squall) for `<version>` must already exist in the local container image store. Local validation does not download package files or pull container images.

```bash
make gate-fast
make gate
make integration-gate
```

CI resolves Squall relative to this skill's namespace (`${CI_PROJECT_NAMESPACE%/skills}/sensors/squall`) by default. Each native builder-image build downloads `libsquall_ir_mel-${SQUALL_MEL_VERSION}-el10-${ARCH}.so` from that project's generic package registry into `vendor/libs/libir_mel.so`. Runtime builds require Squall IR and Couloir images from `${CI_REGISTRY}` under the same project path, using the same `SQUALL_MEL_VERSION` tag for both amd64 and arm64. See [CI variables](docs/configuration.md#ci-variables) for project, registry, and image overrides.

See [docs/architecture.md](docs/architecture.md) and [docs/configuration.md](docs/configuration.md) for build and validation details.

## Architecture

```mermaid
flowchart LR
    Supervisor[Process supervisor or shell] -->|starts process| Runtime[ir-search-and-track]
    InfraredSource[IR MEL Implementation] -->|Mono8 frames| Runtime
    Sleet[Sleet] -->|OWP PositionReport| Runtime
    Runtime -->|OWP ObservationMeasurementReport| Sleet
    Runtime -->|stdout and stderr| Logs[Process logs]
```

See [docs/architecture.md](docs/architecture.md) for component details and [docs/contracts.md](docs/contracts.md) for process-boundary behavior.

## Features

- CMake and vcpkg based C++20 build.
- Containerized builder and runtime image targets.
- OpenCV detector for Mono8 `CV_8UC1` frames sized by the IR MEL frame header.
- Row-mean background subtraction, thresholding, connected components, and weighted centroid extraction.
- Fixed-FOV pixel-to-angle mapping with radians output.
- Mono8 infrared frame ingestion through the AMS-GRA compliant IR MEL runtime interface.
- UCI/OWP Sleet C2 client for `PositionReport` subscription and `ObservationMeasurementReport` publication.
- Runtime pipeline that publishes angle-only LOS measurements using cached `PositionReport` reference kinematics.
- GoogleTest coverage for target detection, frame ingestion, angle mapping, config parsing, C2 protocol behavior, application integration, and input validation.

## Configuration

The runtime requires `--config <path>` and reads fixed field-of-view values, IR MEL registry settings, image buffer pool settings, and Sleet UCI/OWP settings from a JSON file. Detector parameters are supplied in code through `irst::DetectorConfig`.

See [docs/configuration.md](docs/configuration.md) for details.

## Documentation

- [docs/architecture.md](docs/architecture.md)
- [docs/configuration.md](docs/configuration.md)
- [docs/contracts.md](docs/contracts.md)
- [docs/decisions.md](docs/decisions.md)

## License

This project is licensed under the Apache License 2.0. See [LICENSE](LICENSE) for details.
