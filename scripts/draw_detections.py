#!/usr/bin/env python3
"""Render supplied pixel-space detections over a mono8 frame as a PNG."""

from __future__ import annotations

import argparse
import binascii
from dataclasses import dataclass
from math import isfinite
from pathlib import Path
import struct
import zlib


@dataclass(frozen=True)
class Detection:
    """Pixel-space detection coordinate."""

    col: float
    row: float


def parse_detection(value: str) -> Detection:
    """Parse a detection supplied as ``x,y`` where x is column and y is row."""

    parts = value.split(",")
    if len(parts) != 2:
        raise argparse.ArgumentTypeError("detections must use x,y format")

    try:
        col = float(parts[0])
        row = float(parts[1])
    except ValueError as exc:
        raise argparse.ArgumentTypeError("detection coordinates must be numeric") from exc

    if not isfinite(col) or not isfinite(row):
        raise argparse.ArgumentTypeError("detection coordinates must be finite")

    return Detection(col=col, row=row)


def read_detection_file(path: Path) -> list[Detection]:
    """Read detections from a CSV-style text file containing one ``x,y`` pair per line."""

    detections: list[Detection] = []
    for line_number, raw_line in enumerate(path.read_text(encoding="utf-8").splitlines(), start=1):
        line = raw_line.strip()
        if not line or line.startswith("#"):
            continue
        try:
            detections.append(parse_detection(line))
        except argparse.ArgumentTypeError as exc:
            raise ValueError(f"{path}:{line_number}: {exc}") from exc
    return detections


def png_chunk(kind: bytes, data: bytes) -> bytes:
    """Encode one PNG chunk."""

    crc = binascii.crc32(kind + data) & 0xFFFFFFFF
    return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", crc)


def write_rgb_png(path: Path, width: int, height: int, rgb: bytearray) -> None:
    """Write an RGB PNG with no per-row filtering."""

    stride = width * 3
    rows = bytearray()
    for row in range(height):
        rows.append(0)  # PNG filter type: None
        rows.extend(rgb[row * stride : (row + 1) * stride])

    payload = b"\x89PNG\r\n\x1a\n"
    payload += png_chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0))
    payload += png_chunk(b"IDAT", zlib.compress(bytes(rows), level=9))
    payload += png_chunk(b"IEND", b"")
    path.write_bytes(payload)


def load_mono8(path: Path, width: int, height: int) -> bytes:
    """Load a raw mono8 frame and validate its byte count."""

    frame = path.read_bytes()
    expected_size = width * height
    if len(frame) != expected_size:
        raise ValueError(f"{path}: expected {expected_size} bytes, got {len(frame)}")
    return frame


def draw_cross(
    rgb: bytearray,
    *,
    width: int,
    height: int,
    detection: Detection,
    radius: int,
) -> None:
    """Draw one red cross centered at the rounded detection coordinate."""

    center_row = round(detection.row)
    center_col = round(detection.col)

    for delta in range(-radius, radius + 1):
        for y, x in ((center_row, center_col + delta), (center_row + delta, center_col)):
            if 0 <= y < height and 0 <= x < width:
                offset = (y * width + x) * 3
                rgb[offset : offset + 3] = bytes((255, 0, 0))


def overlay_frame(
    frame: bytes,
    detections: list[Detection],
    *,
    width: int,
    height: int,
    cross_radius: int,
) -> bytearray:
    """Convert mono8 bytes to RGB and draw the supplied detections."""

    rgb = bytearray()
    for value in frame:
        rgb.extend((value, value, value))

    for detection in detections:
        draw_cross(
            rgb,
            width=width,
            height=height,
            detection=detection,
            radius=cross_radius,
        )

    return rgb


def default_output_path(frame_path: Path) -> Path:
    """Return the default output path for a frame."""

    return frame_path.with_suffix(".png")


def parse_args() -> argparse.Namespace:
    """Parse command-line arguments."""

    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("frame", type=Path, help="raw mono8 frame to render")
    parser.add_argument(
        "--detection",
        action="append",
        default=[],
        type=parse_detection,
        metavar="X,Y",
        help="pixel-space detection to draw; repeat for multiple detections",
    )
    parser.add_argument(
        "--detections-file",
        type=Path,
        help="text file containing one x,y detection per line; blank lines and # comments are ignored",
    )
    parser.add_argument("--output", type=Path, help="output PNG path; defaults to the frame path with .png suffix")
    parser.add_argument("--width", type=int, default=320, help="frame width in pixels")
    parser.add_argument("--height", type=int, default=200, help="frame height in pixels")
    parser.add_argument("--cross-radius", type=int, default=8, help="red cross half-size in pixels")
    return parser.parse_args()


def main() -> int:
    """Render the requested overlay."""

    args = parse_args()
    if args.width <= 0 or args.height <= 0:
        raise ValueError("width and height must be positive")
    if args.cross_radius < 0:
        raise ValueError("cross radius must be non-negative")

    detections = list(args.detection)
    if args.detections_file is not None:
        detections.extend(read_detection_file(args.detections_file))

    frame = load_mono8(args.frame, args.width, args.height)
    rgb = overlay_frame(
        frame,
        detections,
        width=args.width,
        height=args.height,
        cross_radius=args.cross_radius,
    )

    output_path = args.output or default_output_path(args.frame)
    output_path.parent.mkdir(parents=True, exist_ok=True)
    write_rgb_png(output_path, args.width, args.height, rgb)

    print(f"wrote {output_path} with {len(detections)} detection overlay(s)")
    return 0


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except ValueError as exc:
        raise SystemExit(f"error: {exc}") from exc
