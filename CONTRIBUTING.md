# Contributing to IR Search and Track


## Prerequisites


Install the following tools for container and version-control operations:

- [Podman](https://podman.io/getting-started/installation) (or Docker)
- [podman-compose](https://github.com/containers/podman-compose) (`pip install podman-compose`)
- Git
- GNU Make


For default native host execution (`CONTAINER=0`), also install:

- A C++20 compiler (`gcc-c++` or Clang), CMake (`3.25` or newer), and Ninja (`ninja-build`)
- `clang-format` (`clang-tools-extra`, required by `scripts/format.sh` and `scripts/check_format.sh`)
- Python 3 (runs `scripts/generate_licenses.py` and `tests/integration-smoke/run.py`)
- `readelf` and `nm` (`binutils`, required by `scripts/validate_ir_mel.sh`)
- [vcpkg](https://github.com/microsoft/vcpkg) at `VCPKG_ROOT` (defaults to `/opt/vcpkg`, pinned via `VCPKG_REF` in [`Containerfile`](Containerfile) and `builtin-baseline` in [`vcpkg.json`](vcpkg.json)). Manifest packages install in `VCPKG_INSTALLED_DIR` (`/build/vcpkg_installed` or `build/vcpkg_installed`): `boost-beast`, `boost-geometry`, `boost-ublas`, `boost-uuid`, `gtest`, `nlohmann-json`, `spdlog`, and `opencv4`
- Optional host tools: Doxygen and Graphviz (`dot`) for native `make doc` builds


For containerized execution (`CONTAINER=1`) and continuous integration, `make build-builder-image` builds `ir-search-and-track-builder:latest` and `ir-search-and-track-dev:latest` from [`Containerfile`](Containerfile). Those images include the C++20 toolchain, CMake, Ninja, `clang-format`, Doxygen, Graphviz, Python 3, `binutils`, `/opt/vcpkg`, and `/build/vcpkg_installed`.


## Building and testing locally


IR Search and Track uses the Unified Makefile Contract (`CONTAINER ?= 0`). By default, Make targets run directly on the host. When `CONTAINER=1` is set, Make runs commands inside the `ir-search-and-track-dev:latest` Podman container with the repository mounted at `/workspace`.


Target prerequisites run `ensure-interfaces` to resolve Agile Mission Suite (AMS) interface headers and the Infrared (IR) MFA Encapsulation Layer (MEL) shared library:

- If `vendor/ams-interfaces/` is missing or incomplete on the host, `ensure-interfaces` copies `interfaces/ir-mel`, `interfaces/common-mel`, and `libraries/ams-math` from `/build/vendor/ams-interfaces` (inside the builder container) or clones them from Git. Container builds (`podman build -f Containerfile .`) fetch these repositories directly inside `Containerfile`.
- If `vendor/libs/libir_mel.so` is absent on the host, `ensure-interfaces` copies it from `/build/vendor/libs/libir_mel.so` or downloads `SQUALL_MEL_PACKAGE_URL` (failing fast on error) and validates it with `scripts/validate_ir_mel.sh`. Container builds stage `/usr/lib64/libsquall_ir_mel.so` directly from `SQUALL_MEL_IMAGE` (`FROM ${SQUALL_MEL_IMAGE} AS squall-mel`).

```bash
# Run the full verification gate before opening a Merge Request (MR)
make gate

# Run the fast verification gate during iteration
make gate-fast

# Configure CMake with Ninja and compile all binaries and test targets into build/
make build

# Check C++ formatting with clang-format and compile all CMake targets
make check-fast
make check

# Compile all targets and run the CTest suite
make test-fast
make test

# Format all C++ headers and sources under src/, tests/, and scripts/
make fmt

# Verify C++ formatting without modifying files
make fmt-check

# Verify that root governance files exist and no inline Python invocations exist
make audit

# Generate THIRD_PARTY_LICENSES.html from installed vcpkg package copyright files
make licenses

# Generate Doxygen HTML API documentation into docs/api/
make doc

# Remove build artifacts, generated docs, license reports, SBOMs, and local vcpkg outputs
make clean
```

| Target | Command / behavior |
|---|---|
| `make gate` | Runs `check`, `test`, and `audit`. Run this target before opening an MR. |
| `make gate-fast` | Runs `check-fast` and `test-fast` for fast local feedback. |
| `make build` | Runs `ensure-interfaces`, configures CMake with Ninja (`CMAKE_BUILD_TYPE ?= Debug`), and builds all targets in `build/`. |
| `make check-fast` | Runs `ensure-interfaces`, checks formatting (`bash scripts/check_format.sh`), and compiles all CMake targets. |
| `make check` | Runs `check-fast`. |
| `make test-fast` | Runs `ensure-interfaces`, compiles all CMake targets, and runs `ctest --test-dir build --output-on-failure`. |
| `make test` | Runs `ensure-interfaces`, compiles all CMake targets, and runs `ctest --test-dir build --output-on-failure`. |
| `make fmt` | Formats `.hpp` and `.cpp` files under `src/`, `tests/`, and `scripts/` (`bash scripts/format.sh`). |
| `make fmt-check` | Verifies `.hpp` and `.cpp` formatting with `clang-format --dry-run --Werror` (`bash scripts/check_format.sh`). |
| `make audit` | Verifies that `LICENSE`, `INTENT.md`, `README.md`, and `CONTRIBUTING.md` exist at the repository root and checks that `scripts/` and `tests/` contain no inline Python invocations. |
| `make licenses` | Runs `python3 scripts/generate_licenses.py` to generate `THIRD_PARTY_LICENSES.html`. |
| `make doc` | Runs `ensure-interfaces` and builds Doxygen HTML API documentation into `docs/api/` (`cmake --build build --target docs`). |
| `make clean` | Removes `build`, `dist`, `docs/api`, `THIRD_PARTY_LICENSES.html`, `sbom-*.cdx.json`, and `vcpkg_installed`. |


The [`Makefile`](Makefile) also provides `host-*`, `dev-*`, and `image-*` compatibility aliases that delegate to the canonical targets above.


### Containerized execution and image builds


To run Make targets inside the Podman development container or build container images locally:

```bash
# Build the builder and development images (ir-search-and-track-builder:latest and ir-search-and-track-dev:latest)
make build-builder-image

# Run verification gates inside ir-search-and-track-dev:latest
make gate-fast CONTAINER=1
make gate CONTAINER=1

# Build the production runtime image (ir-search-and-track:latest)
make build-runtime-image
make image
```


### IR MEL validation and integration smoke testing


Use the specialized validation targets when staging an IR MEL provider shared library or verifying end-to-end runtime integration:

```bash
# Validate the staged IR MEL ELF shared library (defaults to vendor/libs/libir_mel.so)
make ir-mel-artifact-validate

# Verify the canonical runtime artifact path and validate its ELF header and symbol exports
make ir-mel-runtime-artifact-path-check
make ir-mel-runtime-artifact-validate

# Run the dlopen smoke binary against the staged IR MEL shared library
make ir-mel-dlopen-smoke

# Build the containerized binary, build the development image, and run the Compose-backed Squall IR MEL smoke test
make build CONTAINER=1
make integration-smoke
```


`scripts/validate_ir_mel.sh` verifies that `vendor/libs/libir_mel.so` is a non-empty Executable and Linkable Format (ELF) shared object for the target architecture. It also checks that the library exports `getControl` and defines no dynamic symbols outside the Government Reference Architecture (GRA) IR MEL factory boundary. `make integration-smoke` builds `ir-search-and-track-dev:latest` and runs `python3 tests/integration-smoke/run.py`. That script requires `/workspace/build/ir-search-and-track` in the `ir-search-and-track-build` volume (`make build CONTAINER=1`), `vendor/libs/libir_mel.so`, `SQUALL_OPTICAL_IMAGE`, `SQUALL_COULOIR_IMAGE`, and `LA_CAL_HARNESS_IMAGE`.


### Running the service locally


Use the Compose targets to run the skill service defined in [`compose.yaml`](compose.yaml):

```bash
# Start the configured runtime image (podman-compose up)
make compose-up

# Build the runtime image from local source and start the service
# (podman-compose -f compose.yaml -f compose.build.yaml up --build)
make compose-build-up

# Start the development Compose overlay with /workspace mounted
# (podman-compose -f compose.yaml -f compose.dev.yaml up --build)
make compose-dev-up
```


## Code style and testing guidelines


### Code style and linting


- Format all C++ headers and sources (`.hpp` and `.cpp` under `src/`, `tests/`, and `scripts/`) with `clang-format` using `make fmt`.
- Verify formatting with `make fmt-check` (`clang-format --dry-run --Werror`, included in `make check-fast` and `make check`).
- Write standard C++20 code (`CMAKE_CXX_STANDARD 20`, `CMAKE_CXX_EXTENSIONS OFF` in [`CMakeLists.txt`](CMakeLists.txt)).
- Resolve all compiler warnings. [`CMakeLists.txt`](CMakeLists.txt) enforces `-Wall -Wextra -Wpedantic -Werror` on GNU and Clang compilers across library, executable, and test targets.
- Document public headers and runtime interfaces with Doxygen comments (`Doxyfile.in`). Verify that `make doc` builds `docs/api/` cleanly.
- When changing C++ dependencies, keep [`vcpkg.json`](vcpkg.json) and `VCPKG_REF` in [`Containerfile`](Containerfile) synchronized.


### Testing guidelines


- Test observable behavior, edge cases, and failure paths rather than internal implementation details.
- Run the CTest suite with `make test` or `make test-fast`. [`CMakeLists.txt`](CMakeLists.txt) registers GoogleTest suites (`detector_tests`) and `ir_mel_artifact_validation_tests`.
- Prefer inline test inputs or established repository fixtures over ad-hoc external files. Repository fixtures include test frames and configurations in `tests/fixtures/` and mock IR MEL shared libraries in `tests/`.
- Do not grep source code, logs, or command output as test assertions.
- Do not test file existence or repository directory structure in unit tests.
- Cover one logical concept per test with a descriptive name.
- Use test doubles (`la-cal-mock-server` for Open Mission Systems (OMS) WebSocket Protocol (OWP) smoke tests and mock IR MEL shared libraries) for isolated tests. If you modify IR MEL loading, target detection, or Command and Control (C2) reporting, run `make integration-smoke`.


## Merge request guidelines


Before opening an MR, verify the following requirements:

1. **Full gate passes:** Run `make gate` (`make gate-fast` during iteration). Confirm that all formatting checks, builds, CTest suites, and root governance audits succeed.
2. **Code is formatted and warning-free:** Run `make fmt`. Run `make check` to confirm `clang-format` and the C++20 compiler (`-Wall -Wextra -Wpedantic -Werror`) report zero warnings.
3. **Tests cover the change:** Add or update behavioral tests in `tests/` for new logic and failure paths. If you modify IR MEL integration, target detection, or Universal Command and Control Interface (UCI) reporting, run `make integration-smoke`.
4. **Documentation is updated:** If you change configuration, interfaces, or runtime behavior, update [`README.md`](README.md) and affected files under [`docs/`](docs/).
5. **Commit messages are clear:** Describe what changed and why.


On merge requests and `main`, the CI pipeline ([`.gitlab-ci.yml`](.gitlab-ci.yml) via `ci-components/hwsk-service`) runs the following stages:

- Downloads and validates `libsquall_ir_mel-${SQUALL_MEL_VERSION}-el10-${ARCH}.so` into `vendor/libs/libir_mel.so`, clones `vendor/ams-interfaces/` when absent, and builds `amd64` and `arm64` builder images.
- Runs `make gate` in the `validate` stage inside the architecture-matched builder image.
- Builds `amd64` and `arm64` runtime images.
- Runs container scanning, secret detection, Static Application Security Testing (SAST), and Infrastructure as Code (IaC) SAST in the `security` stage.
- Assembles multi-architecture builder and runtime image manifests.
- Generates CycloneDX Software Bill of Materials (SBOM) artifacts for `amd64` and `arm64` runtime and builder images.


All required CI jobs must pass before merge.


## Licensing


IR Search and Track is licensed under the Apache License 2.0. See [`LICENSE`](LICENSE) and [`INTENT.md`](INTENT.md).


Third-party C++ dependencies (`boost-beast`, `boost-geometry`, `boost-ublas`, `boost-uuid`, `gtest`, `nlohmann-json`, `spdlog`, and `opencv4`) are declared in [`vcpkg.json`](vcpkg.json) and pinned via `builtin-baseline` in [`vcpkg.json`](vcpkg.json) and `VCPKG_REF` in [`Containerfile`](Containerfile).


`make licenses` runs `python3 scripts/generate_licenses.py`. It collects copyright notices from installed vcpkg packages (`vcpkg_installed/*/share/*/copyright`) into `THIRD_PARTY_LICENSES.html`.
