# IR Search and Track

[![Latest Release](https://img.shields.io/gitlab/v/release/open-arsenal/ams-gra/hello-world-sk/skills/ir-search-and-track)](https://gitlab.com/open-arsenal/ams-gra/hello-world-sk/skills/ir-search-and-track/-/releases)
[![Pipeline Status](https://img.shields.io/gitlab/pipeline-status/open-arsenal/ams-gra/hello-world-sk/skills/ir-search-and-track?branch=main)](https://gitlab.com/open-arsenal/ams-gra/hello-world-sk/skills/ir-search-and-track/-/pipelines)
[![License: Apache 2.0](https://img.shields.io/badge/License-Apache_2.0-blue.svg)](https://opensource.org/licenses/Apache-2.0)

> An AMS GRA compliant C++ reference skill for detecting bright point targets in mono8 infrared frames, mapping detections to fixed-FOV line-of-sight angles, and publishing UCI `ObservationMeasurementReport` messages. 

This skill integrates against the Agile Mission Suite Government Reference Architecture (AMS GRA) IR MFA Encapsulation Layer (MEL) Interface Description Document (IDD) to receive hardware-accelerated video frames and execute hardware mode commands.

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

## Supported Development Paths

This repository adopts the Unified Makefile Contract (`CONTAINER ?= 0`) and supports four development workflows:

### 1. Direct Host Execution (Default)
Run validation and builds directly on the host using the local C++20 / CMake toolchain:
```bash
make check       # Format check (clang-format) and CMake build check
make test        # Run unit and integration test suite via ctest
make gate-fast   # Fast iteration loop (check-fast + test-fast)
make gate        # Full validation gate (check + test + audit)
make build       # Compile ir-search-and-track binaries
```
*Note: AMS interface dependencies in `vendor/ams-interfaces/` and the IR MEL runtime library at `vendor/libs/libir_mel.so` are automatically resolved from your local workspace (`../../interfaces`, `../../libraries`, `../../sensors/squall`) or container image cache via `make ensure-interfaces`.*

### 2. Containerized Development (`CONTAINER=1`)
Wrap execution in a development container via Podman without installing local C++ or vcpkg tooling:
```bash
export CONTAINER=1
make gate-fast   # Executes check-fast and test-fast inside ir-search-and-track-dev container
make gate        # Executes full validation gate inside container
```

### 3. Container Image Assembly
Build the multi-stage container images locally:
```bash
make build-runtime-image    # Build minimal production runtime image (ir-search-and-track:latest)
make build-builder-image    # Build builder and dev images (ir-search-and-track-builder:latest, ir-search-and-track-dev:latest)
make image                  # Alias to build-runtime-image
```

### 4. Devcontainer Integration
Open in VS Code Dev Containers or any OCI-compliant devcontainer CLI (`.devcontainer/devcontainer.json` targets the `dev` stage in `Containerfile`).
### Development validation

`make gate-fast` and `make gate` run source-mounted fast and full foundational build/test checks, respectively. `make integration-gate` also runs the compose-backed smoke test (`la-cal-mock-server` from `LA_CAL_HARNESS_IMAGE` plus Squall optical and Couloir images), so the required images must already exist in the local container image store. Local validation does not download package files or pull container images.

```bash
make gate-fast
make gate
make integration-gate
```

CI resolves Squall under `${HELLO_WORLD_SK_NAMESPACE}/sensors/squall` by default. Each native builder-image build downloads `libsquall_ir_mel-${SQUALL_MEL_VERSION}-el10-${ARCH}.so` from that project's generic package registry into `vendor/libs/libir_mel.so`. Runtime builds require Squall IR and Couloir images from `${CI_REGISTRY}` under the same project path, using the same `SQUALL_MEL_VERSION` tag for both amd64 and arm64. See [CI variables](docs/configuration.md#ci-variables) for project, registry, and image overrides.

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
- Mono8 infrared frame ingestion through the AMS GRA compliant IR MEL runtime interface.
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

## Contributing

Contributions are welcome. Read [CONTRIBUTING.md](CONTRIBUTING.md) for the local verification workflow, code style guidelines, and merge request requirements.

## License

This project is licensed under the Apache License 2.0. See [LICENSE](LICENSE) for details.
