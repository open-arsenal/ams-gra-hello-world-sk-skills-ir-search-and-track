# Changelog

All notable changes to Hello World Starter Kit (HWSK) `skills/ir-search-and-track` will be documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.1.0/), and this project adheres to [Calendar Versioning](https://calver.org/) (`vYYYY.MM.NN`).

## [v2026.11.01](https://gitlab.com/open-arsenal/ams-gra/hello-world-sk/skills/ir-search-and-track/-/releases/v2026.11.01) ([diff](https://gitlab.com/open-arsenal/ams-gra/hello-world-sk/skills/ir-search-and-track/-/compare/v2026.10.02...v2026.11.01))

### Added

- Operational HTTP `/health`, `/ready`, and `/status` listener (default port `21328`) with `--health-check` CLI self-probe and container healthchecks.
- `restart: unless-stopped` policy in `compose.yaml`.
- Project icon asset (`docs/ir-search-and-track-icon.png`).
- Periodic 60-second `INFO` pipeline publication summary.

### Changed

- Upgraded container base images to AlmaLinux 10.2 and updated the `vcpkg` baseline to `2026.07.29`.
- Made `Containerfile` self-contained by fetching pinned `ir-mel`, `common-mel`, `ams-math`, and Squall IR Multi-Function Aperture (MFA) Encapsulation Layer (MEL) dependencies internally during container builds.
- Bounded OpenCV's thread pool to a single thread and reused the UUIDv5 generator across frames to reduce per-frame overhead.
- Defaulted `IR_SEARCH_SKILL_HEALTH_ADDRESS` to `127.0.0.1` (`0.0.0.0` in `Containerfile`).

### Fixed

- Added `SIGTERM`, `SIGINT`, and `SIGPIPE` signal handling with cooperative queue and WebSocket wakeups so container and bare-metal instances exit cleanly.
- Hardened Open Mission Systems (OMS) WebSocket Protocol (OWP) frame and JSON configuration parsing against malformed inputs.

## [v2026.10.02](https://gitlab.com/open-arsenal/ams-gra/hello-world-sk/skills/ir-search-and-track/-/releases/v2026.10.02) ([diff](https://gitlab.com/open-arsenal/ams-gra/hello-world-sk/skills/ir-search-and-track/-/compare/v2026.10.01...v2026.10.02))

### Added

- Configurable per-frame detection cap (`max_targets`, default `16`) retaining the highest-peak targets.
- Standardized contributor guide (`CONTRIBUTING.md`).

### Changed

- Derived `ObservationMeasurementReportID` and `MeasurementID` via UUIDv5 with a per-run seed, UTC timestamp, and monotonic counter so identifiers stay unique across restarts.
- Increased default minimum target area (`min_area`) to `2` pixels to reject single-pixel noise spikes.
- Migrated integration smoke validation to `la-cal-mock-server` from `test/la-cal-harness`.
- Pinned upstream interface, library, harness, and Squall IR MEL references to `v2026.10.02`.

### Removed

- In-tree `irst-owp-fixture` OWP mock server in favor of `test/la-cal-harness`.

## [v2026.10.01](https://gitlab.com/open-arsenal/ams-gra/hello-world-sk/skills/ir-search-and-track/-/releases/v2026.10.01) ([diff](https://gitlab.com/open-arsenal/ams-gra/hello-world-sk/skills/ir-search-and-track/-/compare/v2026.09.01...v2026.10.01))

### Added

- Unified HWSK `Makefile` workflow and devcontainer configuration.
- Federal licensing intent notice (`INTENT.md`) packaged into release archives.

### Changed

- Adopted shared CI pipelines and multi-stage `vcpkg` dependency caching in `Containerfile`.
- Aligned documentation terminology with canonical Agile Mission Suite Government Reference Architecture (AMS GRA) and MEL definitions.

### Fixed

- Joined background status and C2 receive threads before publishing degraded `ServiceStatus` during teardown.

### Security

- Enforced RFC 4122 UUID and ISO-8601 UTC timestamp validation on cached Universal Command and Control Interface (UCI) `PositionReport` messages.
- Sanitized newlines and control characters in diagnostic log fields.

## [v2026.09.01](https://gitlab.com/open-arsenal/ams-gra/hello-world-sk/skills/ir-search-and-track/-/releases/v2026.09.01) ([diff](https://gitlab.com/open-arsenal/ams-gra/hello-world-sk/skills/ir-search-and-track/-/compare/v2026.06.01...v2026.09.01))

### Added

- Multi-architecture (`linux/amd64` and `linux/arm64`) container builds and per-architecture runtime and developer kit release archives.
- Standalone native `ir-search-and-track` release binaries.

### Changed

- Updated Squall IR MEL package and container image resolution to use namespace-relative defaults.

## [v2026.06.01](https://gitlab.com/open-arsenal/ams-gra/hello-world-sk/skills/ir-search-and-track/-/releases/v2026.06.01)

### Added

- Initial release.

---

## Releases

- **[v2026.11.01](https://gitlab.com/open-arsenal/ams-gra/hello-world-sk/skills/ir-search-and-track/-/releases/v2026.11.01)** ([diff](https://gitlab.com/open-arsenal/ams-gra/hello-world-sk/skills/ir-search-and-track/-/compare/v2026.10.02...v2026.11.01))
- **[v2026.10.02](https://gitlab.com/open-arsenal/ams-gra/hello-world-sk/skills/ir-search-and-track/-/releases/v2026.10.02)** ([diff](https://gitlab.com/open-arsenal/ams-gra/hello-world-sk/skills/ir-search-and-track/-/compare/v2026.10.01...v2026.10.02))
- **[v2026.10.01](https://gitlab.com/open-arsenal/ams-gra/hello-world-sk/skills/ir-search-and-track/-/releases/v2026.10.01)** ([diff](https://gitlab.com/open-arsenal/ams-gra/hello-world-sk/skills/ir-search-and-track/-/compare/v2026.09.01...v2026.10.01))
- **[v2026.09.01](https://gitlab.com/open-arsenal/ams-gra/hello-world-sk/skills/ir-search-and-track/-/releases/v2026.09.01)** ([diff](https://gitlab.com/open-arsenal/ams-gra/hello-world-sk/skills/ir-search-and-track/-/compare/v2026.06.01...v2026.09.01))
- **[v2026.06.01](https://gitlab.com/open-arsenal/ams-gra/hello-world-sk/skills/ir-search-and-track/-/releases/v2026.06.01)**

[v2026.11.01]: https://gitlab.com/open-arsenal/ams-gra/hello-world-sk/skills/ir-search-and-track/-/compare/v2026.10.02...v2026.11.01
[v2026.10.02]: https://gitlab.com/open-arsenal/ams-gra/hello-world-sk/skills/ir-search-and-track/-/compare/v2026.10.01...v2026.10.02
[v2026.10.01]: https://gitlab.com/open-arsenal/ams-gra/hello-world-sk/skills/ir-search-and-track/-/compare/v2026.09.01...v2026.10.01
[v2026.09.01]: https://gitlab.com/open-arsenal/ams-gra/hello-world-sk/skills/ir-search-and-track/-/compare/v2026.06.01...v2026.09.01
[v2026.06.01]: https://gitlab.com/open-arsenal/ams-gra/hello-world-sk/skills/ir-search-and-track/-/releases/v2026.06.01
