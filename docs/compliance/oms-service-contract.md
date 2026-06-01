# OMS Service Contract: IR Search and Track

## 1. Scope
* **Identification**: IR Search and Track Skill
* **Version**: 1.0.0
* **OMS Standard Version**: v2.5

This document defines the service contract for the `ir-search-and-track` component in accordance with OMS v2.5. This component is an AMS GRA Skill that provides an OMS Service interface to the Mission Agnostic Service Infrastructure (MASI).

## 2. Applicable Documents
* Open Mission Systems (OMS) Standard v2.5 (OMSC-STD-001)
* Universal Command and Control Interface (UCI) Standard v2.5
* AMS GRA v2026.01

## 3. Service Identification
* **Service Name**: IR Search and Track
* **Service Vendor**: Hello World Starter Kit
* **Service Class**: Skill / Data Processor

## 4. Interfaces

### 4.1. Lifecycle & OS Facade
The `ir-search-and-track` service complies with the OMS Critical Abstraction Layer (CAL) and OS Facade specifications for service lifecycle management. It connects to the broader OMS ecosystem to receive position updates and publish detections.

* **Startup/Shutdown**: Managed via process lifecycle within the deployment container; connects to Sleet LA-CAL OWP WebSocket on startup.
* **Health Monitoring**: Publishes periodic `ServiceStatus` representing its health and configuration state.

#### LA-CAL Interaction Sequence

```mermaid
sequenceDiagram
    participant OS as OS / Process Supervisor
    participant IRST as IR Search and Track
    participant OWP as Sleet LA-CAL Router
    
    OS->>IRST: Start Process
    activate IRST
    IRST->>IRST: Load Configuration (JSON)
    
    rect rgb(240, 248, 255)
        Note right of IRST: LA-CAL OWP Connection Phase
        IRST->>OWP: WebSocket Connect (sleet_url)
        OWP-->>IRST: 101 Switching Protocols
        IRST->>OWP: OWP Handshake
        IRST->>OWP: SUBSCRIBE mission.position-report
    end
    
    loop Status Polling Tick
        IRST->>OWP: PUBLISH mission.service-status
    end

    loop Frame Processing Tick
        IRST->>IRST: Process incoming IR MEL frame
        opt Target Detected
            IRST->>OWP: PUBLISH mission.observation-measurement-report
        end
    end
    
    OS->>IRST: SIGTERM / Shutdown
    IRST->>OWP: WebSocket Close
    IRST->>OS: Exit (0)
    deactivate IRST
```

### 4.2. Messages Consumed (Inputs)
* `PositionReport` (UCI) - Subscribes via LA-CAL to maintain the current location and attitude of the ownship, which is required for mapping detected targets to line-of-sight angles.

### 4.3. Messages Produced (Outputs)
* `ServiceStatus` (UCI) - Periodic health and state reporting for the service over LA-CAL.
* `ObservationMeasurementReport` (UCI) - Published over LA-CAL when targets are detected in the IR imagery stream, translating pixel coordinates to azimuth/elevation angles relative to the ownship.

## 5. Security & Isolation
The service operates within the standard OMS mission package security boundary. Outbound UCI messages are marked according to the provided configuration. Security markings are dynamically injected via configuration (`system_uuid`, `mission_name`).

## 6. Service Parameters
Key configuration parameters that dictate OMS interaction (typically loaded from `config.json`):
* `sleet_url`: WebSocket URL for the LA-CAL OWP endpoint.
* `position_report_topic`: UCI `PositionReport` subscription topic name.
* `observation_report_topic`: UCI `ObservationMeasurementReport` publication topic name.
* `service_status_topic`: UCI `ServiceStatus` publication topic name.
* `status_report_rate_hz`: Periodic reporting rate in Hz for status publications.
* `system_uuid` / `mission_name`: Identifiers injected into outbound messages.
