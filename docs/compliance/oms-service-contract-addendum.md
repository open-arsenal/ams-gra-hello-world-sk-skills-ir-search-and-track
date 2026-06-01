# OMS Service Contract Addendum: IR Search and Track

## 1. Scope
* **Service**: IR Search and Track
* **GRA Version**: v2026.01
* **OMS Standard**: v2.5

This document serves as the OMS Service Contract Addendum for the `ir-search-and-track` component, mapping AMS GRA requirements to the OMS implementation details as required by GRA-MPU-002.

## 2. Service Description
The `ir-search-and-track` component operates as an AMS GRA Skill. It bridges high-bandwidth raw sensor data to the Mission Agnostic Service Infrastructure (MASI) by consuming imagery over the AMS GRA IR MEL interface and generating track events (`ObservationMeasurementReport`) over the OMS Critical Abstraction Layer (CAL).

## 3. AMS GRA Interfaces & Openness
* **Transport**: The service utilizes the Abstract Service Bus (ASB) provided by the hosting platform, accessed via the OMS Critical Abstraction Layer (CAL). This interface is **Open**.
* **Message Exchange Layer (MEL)**: The service consumes the internal AMS GRA IR MEL API for high-bandwidth imagery ingestion. This boundary is **Open** per the AMS GRA specification.

## 4. OMS Addendum

### 4.1. CAL Binding
The service utilizes the Sleet Language-Agnostic CAL (LA-CAL) binding over a WebSocket OWP connection for all ASB interactions.

### 4.2. Service Abstraction
The service acts as a Data Processor. It relies on `PositionReport` data from the environment and uses it to calculate relative line-of-sight angles when targets are detected in the optical stream.

### 4.3. Data Exchange Constraints
* Delivery reliability: Handled by the underlying TCP/WebSocket layer for LA-CAL communication.
* Payload size: Standard JSON UCI status payloads fit within standard WebSocket frame constraints.

## 5. Security Addendum

### 5.1. Controls & Risks
* **Security Constraints**: Outbound UCI messages are generated programmatically and inject required identity state via system configuration.
* **Compute Constraints**: Frame processing algorithms are CPU-bound. Frame buffers are pooled based on configuration to bound memory usage. 
* **Supply Chain Risks**: C++ dependencies are tracked and assessed during CI.

### 5.2. Application Security Testing
* **Static Application Security Analysis (SAST)**: Enforced via CI pipeline linting and vulnerability checks (`container_scanning`, `kics-iac-sast`).
* **Dynamic Application Security Testing (DAST)**: Not Met - Formal DAST security tooling is not currently integrated into the CI pipeline.
