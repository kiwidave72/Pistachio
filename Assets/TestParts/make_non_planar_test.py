"""Makes non-planar-test.step and non-planar-test.stl, both from one shape.

    pip install cadquery
    python make_non_planar_test.py

A flat block with a gentle hill and a hollow of the same size in its top.
See README.md for what each feature is there to test.
"""

import argparse
import math
import struct
from pathlib import Path

import cadquery as cq

# All sizes in mm.
LENGTH = 100.0
WIDTH = 50.0
BASE_HEIGHT = 12.0      # the flat part of the top
CORNER_RADIUS = 4.0

FEATURE_RADIUS = 24.0   # of the hill and of the hollow
FEATURE_Y = 14.0        # less than the radius, so the front wall cuts through both
HILL_X = 25.0
HOLLOW_X = 75.0

HOLE_RADIUS = 4.0       # goes straight through the steepest part of the hill
HOLE_X = 33.5
HOLE_Y = 22.5


def feature(x, height):
    """The solid between the flat top and a hill, or a hollow if height is negative.

    The profile is two equal arcs, so it is level in the middle and at the rim,
    and the STEP file holds it exactly, without facets. The steepest point is
    halfway, at an angle of 2 * atan(|height| / FEATURE_RADIUS).
    """
    angle = 2 * math.atan(abs(height) / FEATURE_RADIUS)
    arc_radius = FEATURE_RADIUS / (2 * math.sin(angle))
    sign = math.copysign(1.0, height)

    def on_top_arc(a):
        return (arc_radius * math.sin(a), height - sign * arc_radius * (1 - math.cos(a)))

    def on_rim_arc(a):
        return (FEATURE_RADIUS - arc_radius * math.sin(a), sign * arc_radius * (1 - math.cos(a)))

    # Reaches past the flat top, so that joining and cutting never meet it edge to edge.
    past = -sign * BASE_HEIGHT / 2
    return (
        cq.Workplane("XZ")
        .moveTo(0, past)
        .lineTo(0, height)
        .threePointArc(on_top_arc(angle / 2), on_top_arc(angle))
        .threePointArc(on_rim_arc(angle / 2), (FEATURE_RADIUS, 0))
        .lineTo(FEATURE_RADIUS, past)
        .close()
        .revolve(360, (0, 0, 0), (0, 1, 0))
        .translate((x, FEATURE_Y, BASE_HEIGHT))
    )


def make_part(height):
    outline = (
        cq.Workplane("XY")
        .rect(LENGTH, WIDTH, centered=False)
        .extrude(BASE_HEIGHT + height + 1)
        .edges("|Z")
        .fillet(CORNER_RADIUS)
    )
    block = cq.Workplane("XY").rect(LENGTH, WIDTH, centered=False).extrude(BASE_HEIGHT)
    hole = (
        cq.Workplane("XY")
        .center(HOLE_X, HOLE_Y)
        .circle(HOLE_RADIUS)
        .extrude(BASE_HEIGHT + height + 1)
    )
    return (
        block.union(feature(HILL_X, height))
        .cut(feature(HOLLOW_X, -height))
        .intersect(outline)
        .cut(hole)
    )


def write_stl(shape, path):
    # Stays within about 0.02 mm of the true surface, a tenth of a layer. Much
    # finer gives edges under 0.05 mm, which the slicer treats as one point.
    points, triangles = shape.tessellate(0.005, 0.08)

    # The faces are meshed one by one. Rounding makes their shared points
    # identical, and triangles that shrink to nothing are left out.
    points = [tuple(round(c, 4) + 0.0 for c in p.toTuple()) for p in points]
    triangles = [[points[i] for i in t] for t in triangles]
    triangles = [t for t in triangles if len(set(t)) == 3]

    with open(path, "wb") as f:
        f.write(bytes(80) + struct.pack("<I", len(triangles)))
        for a, b, c in triangles:
            u, v = [q - p for p, q in zip(a, b)], [q - p for p, q in zip(a, c)]
            n = (u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0])
            size = math.hypot(*n) or 1.0
            f.write(struct.pack("<12fH", *(x / size for x in n), *a, *b, *c, 0))


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--height", type=float, default=3.0,
                        help="height of the hill and depth of the hollow, in mm (default: 3)")
    parser.add_argument("--name", default="non-planar-test", help="file name without extension")
    parser.add_argument("--out", type=Path, default=Path(__file__).parent, help="folder to write to")
    args = parser.parse_args()
    if not 0 < args.height < BASE_HEIGHT / 2:
        parser.error(f"--height must be between 0 and {BASE_HEIGHT / 2:g}")

    part = make_part(args.height)
    cq.exporters.export(part, str(args.out / f"{args.name}.step"))
    write_stl(part.val(), args.out / f"{args.name}.stl")

    slope = math.degrees(2 * math.atan(args.height / FEATURE_RADIUS))
    print(f"{args.name}: steepest slope {slope:.1f} degrees")


if __name__ == "__main__":
    main()
