# Resource Requirements Document (RRD)

## 1. Scope
* **Unit Name**: IR Search and Track
* **MPU Type**: AMS GRA Service MPU (Skill)

This document details the computing resources required by the `ir-search-and-track` service to operate nominally within an AMS GRA Mission System.

## 2. Hardware Resource Requirements

| Resource | Minimum Requirement | Recommended | Notes |
|---|---|---|---|
| **CPU Cores** | 1 Core | 2 Cores | Threaded execution: one thread for OMS C2 messaging, one for IR MEL frame processing. |
| **Memory (RAM)** | < 100 MB | < 100 MB | Primarily determined by the frame buffer pool size configured via `ir_mel_buffer_pool_count` and `ir_mel_max_frame_bytes` in the system configuration. (Example: The starter kit 320x200 simulated demo requires a 64,000 byte buffer. A default pool of 24 buffers utilizes only ~1.5 MB of dedicated pool memory). |
| **GPU / Accelerators** | None | None | Current baseline detection algorithms are CPU-bound (OpenCV). |
| **Storage (Disk)** | < 100 MB | < 100 MB | Container image footprint. No persistent state is written to disk at runtime. |

## 3. Network & Data Requirements

| Interface | Protocol / Type | Expected Bandwidth | Notes |
|---|---|---|---|
| **OMS LA-CAL (C2)** | WebSocket / TCP | < 1 Mbps | Low-bandwidth telemetry, tracking updates (`ObservationMeasurementReport`), and `ServiceStatus`. |
| **IR MEL** | Configurable (Shared Mem / UDP / IPC) | < 5 Mbps (demo config) | High-bandwidth interface. Speed requirements depend entirely on the underlying IR MEL library implementation injected into the container (e.g., shared memory vs. network streams). The service relies on the MEL interface encapsulation to manage the physical transport. (Example: The starter kit 320x200 Mono8 simulated demo running at 8 FPS requires exactly 4.096 Mbps of bandwidth). |

## 4. Operational Boundaries
The service expects the underlying container orchestrator or Digital Payload Processor (DPP) to provide a POSIX-compliant execution environment and network routing to the LA-CAL and IR MEL data sources. Ensure the provided `libir_mel.so` implementation is compatible with the environment's resource constraints.
