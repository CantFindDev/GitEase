#!/usr/bin/env python3
"""Makes src/ui/qml/studio.hdr, the light the 3D viewer's models stand in.

A model lit by a few lamps alone shows small, hard highlights on black, which reads as glossy
plastic; engines light it from a picture of its surroundings as well. This draws such a picture:
a soft grey room, lighter above than below, with a large soft box in front and to the left, a
smaller fill on the right, a thin strip behind for the edges and a light overhead. It is made by
this script rather than downloaded, so it has no licence to carry and can be tuned here.

    python tools/make-studio-light.py

The picture is equirectangular (longitude across, latitude down), 512 x 256, in Radiance RGBE.
Longitude 0 is in front of the model, positive to the viewer's right; latitude 90 is straight up.
"""

import math
import os

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, "src", "ui", "qml", "studio.hdr")
WIDTH, HEIGHT = 512, 256

# (longitude, latitude, half width, half height in degrees, softness in degrees, brightness, tint)
BOXES = [
    (-40, 30, 26, 18, 10, 4.0, (1.00, 0.98, 0.95)),   # key: large, front left, above
    (70, 10, 14, 22, 10, 1.3, (0.95, 0.98, 1.00)),    # fill: right
    (165, 25, 6, 30, 5, 3.0, (1.00, 1.00, 1.00)),     # rim: a strip behind
    (0, 85, 180, 10, 12, 1.2, (1.00, 1.00, 1.00)),    # overhead
]


def smoothstep(edge0, edge1, x):
    t = min(max((x - edge0) / (edge1 - edge0), 0.0), 1.0)
    return t * t * (3 - 2 * t)


def wrap(degrees):
    return (degrees + 180) % 360 - 180


def radiance(lon, lat):
    # The room: brighter above, a darker warm floor, blended over the horizon.
    up = smoothstep(-8, 8, lat)
    sky = 0.30 + 0.25 * max(lat, 0) / 90
    floor = 0.10
    r = floor * 1.04 * (1 - up) + sky * 0.97 * up
    g = floor * 1.00 * (1 - up) + sky * 1.00 * up
    b = floor * 0.94 * (1 - up) + sky * 1.04 * up
    for box_lon, box_lat, half_w, half_h, soft, bright, tint in BOXES:
        dx = abs(wrap(lon - box_lon)) * max(math.cos(math.radians(lat)), 0.2)
        dy = abs(lat - box_lat)
        weight = (1 - smoothstep(half_w - soft, half_w + soft, dx)) * (1 - smoothstep(half_h - soft, half_h + soft, dy))
        r += bright * tint[0] * weight
        g += bright * tint[1] * weight
        b += bright * tint[2] * weight
    return r, g, b


def rgbe(r, g, b):
    largest = max(r, g, b)
    if largest < 1e-32:
        return bytes((0, 0, 0, 0))
    mantissa, exponent = math.frexp(largest)
    scale = mantissa * 256.0 / largest
    return bytes((int(r * scale), int(g * scale), int(b * scale), exponent + 128))


def scanline(pixels):
    # New-style run-length scanline, each channel stored as literal runs of at most 128.
    out = bytearray((2, 2, WIDTH >> 8, WIDTH & 0xFF))
    for channel in range(4):
        values = [p[channel] for p in pixels]
        for start in range(0, len(values), 128):
            chunk = values[start:start + 128]
            out.append(len(chunk))
            out.extend(chunk)
    return bytes(out)


def main():
    with open(OUT, "wb") as f:
        f.write(b"#?RADIANCE\n# GitEase studio light, made by tools/make-studio-light.py\nFORMAT=32-bit_rle_rgbe\n\n")
        f.write(f"-Y {HEIGHT} +X {WIDTH}\n".encode())
        for y in range(HEIGHT):
            lat = 90 - (y + 0.5) * 180 / HEIGHT
            row = [rgbe(*radiance((x + 0.5) * 360 / WIDTH - 180, lat)) for x in range(WIDTH)]
            f.write(scanline(row))
    print(OUT)


if __name__ == "__main__":
    main()
