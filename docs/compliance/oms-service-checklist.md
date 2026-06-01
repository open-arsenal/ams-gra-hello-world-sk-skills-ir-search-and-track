# OMS Service Checklist: IR Search and Track

## Overview
This checklist documents the compliance of the `ir-search-and-track` service against the OMS v2.5 standard.

## Service Details
* **Service Name**: IR Search and Track
* **Version**: 1.0.0
* **Target OMS Tier**: Tier 1

## Checklist Items

| Req ID | Requirement Description | Compliance (Yes/No/NA) | Justification / Evidence |
|---|---|---|---|
| SRV-001 | Does the service adhere to the CAL for all intra-mission package communications? | Yes | Utilizes the Sleet LA-CAL binding (WebSocket OWP) for all C2 and track publish interactions. |
| SRV-002 | Does the service start, initialize, run, and shutdown using standard CAL lifecycle hooks? | Yes | Implemented via process supervision and LA-CAL connection lifecycle within the container. |
| SRV-003 | Does the service provide a documented Service Contract? | Yes | See `oms-service-contract.md`. |
| SRV-004 | Are all consumed and produced messages defined in the Service Contract? | Yes | Yes, `PositionReport`, `ObservationMeasurementReport`, and `ServiceStatus` are defined. |
| SRV-005 | Does the service publish periodic health/status via UCI `SystemStatus` / `ServiceStatus`? | Yes | Publishes `ServiceStatus` at the configured `status_report_rate_hz`. |
| SRV-006 | Does the service avoid using direct point-to-point IP addressing for mission data? | Yes | All UCI mission data traverses the LA-CAL WebSocket router using topics. |

## Assessment Summary
* **Status**: Self-Assessed
* **Assessor**: Hello World Starter Kit Maintainers
* **Date**: (Current build)
