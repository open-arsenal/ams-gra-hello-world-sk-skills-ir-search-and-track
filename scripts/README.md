# Scripts

## `draw_detections.py`

Renders supplied pixel-space detections over a raw mono8 frame and writes a PNG image. This helper is for visual inspection of frames and detector outputs during local development.

Example:

```bash
scripts/draw_detections.py tests/fixtures/frame_001_320x200.mono8 --detection 143.36,110.67 --output /tmp/frame_001_overlay.png
```

Detection coordinates use `x,y` order, where `x` is the column and `y` is the row. Use `--detections-file` to pass one `x,y` pair per line.
