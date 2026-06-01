#!/usr/bin/env python3
"""Broadcast deterministic DIS Entity State PDUs for the integration smoke test."""

from __future__ import annotations

import argparse
import signal
import socket
import struct
import time
from pathlib import Path

RUNNING = True


def stop(_signum: int, _frame: object) -> None:
    """Request fixture shutdown from SIGINT or SIGTERM."""

    global RUNNING  # noqa: PLW0603 - signal handler updates process state
    RUNNING = False


def entity_state_pdu(
    *,
    exercise_id: int,
    site_id: int,
    application_id: int,
    entity_id: int,
    force_id: int,
    x: float,
    y: float,
    z: float,
) -> bytes:
    """Encode one DIS v7 Entity State PDU with static dead reckoning."""

    body = b"".join(
        (
            # Entity ID, Force ID, number of variable parameters.
            struct.pack(">HHHBB", site_id, application_id, entity_id, force_id, 0),
            # Entity Type and Alternative Entity Type.
            struct.pack(">BBHBBBB", 1, 2, 225, 1, 1, 0, 0),
            struct.pack(">BBHBBBB", 1, 2, 225, 1, 1, 0, 0),
            # Linear velocity, geocentric location, orientation.
            struct.pack(">fff", 0.0, 0.0, 0.0),
            struct.pack(">ddd", x, y, z),
            struct.pack(">fff", 0.0, 0.0, 0.0),
            # Appearance.
            struct.pack(">I", 0),
            # Dead Reckoning Parameters: algorithm 1 (Static - Non-moving Entity),
            # 15 parameter bytes, linear acceleration, angular velocity.
            struct.pack(">B15sffffff", 1, b"\x00" * 15, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0),
            # Entity Marking and capabilities.
            struct.pack(">B11sI", 1, f"entity{entity_id}".encode("ascii")[:11].ljust(11, b"\x00"), 0),
        )
    )
    pdu_length = 12 + len(body)
    timestamp = int(time.time() * 1000) & 0xFFFFFFFF
    header = struct.pack(
        ">BBBBIHBB",
        7,  # DIS v7
        exercise_id,
        1,  # Entity State PDU
        1,  # Entity Information family
        timestamp,
        pdu_length,
        0,  # PDU status
        0,  # padding
    )
    return header + body


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--multicast-addr", required=True)
    parser.add_argument("--port", type=int, required=True)
    parser.add_argument("--exercise-id", type=int, default=1)
    parser.add_argument("--interface", required=True)
    parser.add_argument("--ready-file", type=Path)
    return parser.parse_args()


def main() -> int:
    args = parse_args()
    signal.signal(signal.SIGINT, stop)
    signal.signal(signal.SIGTERM, stop)

    destination = (args.multicast_addr, args.port)
    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM, socket.IPPROTO_UDP)
    sock.setsockopt(socket.IPPROTO_IP, socket.IP_MULTICAST_TTL, 1)
    sock.setsockopt(socket.IPPROTO_IP, socket.IP_MULTICAST_LOOP, 1)
    sock.setsockopt(socket.IPPROTO_IP, socket.IP_MULTICAST_IF, socket.inet_aton(args.interface))

    if args.ready_file is not None:
        args.ready_file.parent.mkdir(parents=True, exist_ok=True)
        args.ready_file.write_text("ready\n")

    ownship = (0.0, 0.0, 6_371_000.0)
    target_x = 100.0
    target_y = 2_000.0
    target_z = 6_371_000.0

    while RUNNING:
        target_x -= 10.0
        target_y -= 10.0
        ownship_pdu = entity_state_pdu(
            exercise_id=args.exercise_id,
            site_id=1,
            application_id=1,
            entity_id=1,
            force_id=1,
            x=ownship[0],
            y=ownship[1],
            z=ownship[2],
        )
        target_pdu = entity_state_pdu(
            exercise_id=args.exercise_id,
            site_id=2,
            application_id=2,
            entity_id=2,
            force_id=2,
            x=target_x,
            y=target_y,
            z=target_z,
        )
        sock.sendto(ownship_pdu, destination)
        sock.sendto(target_pdu, destination)
        time.sleep(0.1)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
