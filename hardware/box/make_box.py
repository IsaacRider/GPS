#!/usr/bin/env python3
"""Generate gps_tracker_box.3mf: a two-piece snap-close box for the tracker.

Closed outside size: 63.5 x 127.0 x 38.1 mm (2.5 x 5 x 1.5 in).
The lid and base have same-size outer shells, each 63.5 x 127.0 x 19.05 mm.
The base has snap tongues that stand up inside the lid, so its print height is
25.8 mm; the lid print height is 19.05 mm. The 3MF lays both open-side up.

Requires: manifold3d, numpy.
Run: python3 hardware/box/make_box.py
"""

from __future__ import annotations

import math
import zipfile
from pathlib import Path
from xml.sax.saxutils import escape

import manifold3d as m
import numpy as np

# ---------------------------------------------------------------------------
# Outside size and wall sizes (mm)
# ---------------------------------------------------------------------------
W = 63.5                 # 2.5 in wide (X)
H = 127.0                # 5.0 in tall (Y)
T = 38.1                 # 1.5 in thick (Z, closed)
HALF = T / 2.0           # 19.05 mm for each half

SIDE_WALL = 1.2
END_WALL = 1.6
FLOOR = 1.6
R_OUT = 5.0
R_IN = R_OUT - END_WALL

IX0 = SIDE_WALL
IX1 = W - SIDE_WALL
IY0 = END_WALL
IY1 = H - END_WALL

# Snap fit at both 63.5 mm ends. The bump sits near the tongue tip so the
# 0.25 mm snap deflection uses most of the tongue as a spring.
TONGUE_CENTERS = (16.0, 47.5)
TONGUE_WIDTH = 6.5
TONGUE_THICK = 1.0
TONGUE_TOP = 25.8
TONGUE_Y0 = 2.0          # 0.4 mm gap to the lid wall at y = 1.6
TONGUE_Y1 = TONGUE_Y0 + TONGUE_THICK
BUMP_WIDTH = 5.0
BUMP_TIP_Y = 1.35        # 0.25 mm past the lid wall face, 0.35 mm off groove floor
BUMP_Z0, BUMP_Z1, BUMP_ZC = 23.5, 24.9, 24.2
GROOVE_DEPTH = 0.6       # groove floor at y = 1.0, leaving 1.0 mm outer skin
GROOVE_Z0, GROOVE_Z1, GROOVE_ZC = 23.25, 25.15, 24.2
GROOVE_HALF_WIDTH = BUMP_WIDTH / 2.0 + 0.2
GUIDE_WIDTH = 6.0
GUIDE_TOP = 22.05

# Rough hand-snap check for PLA (E = 3000 MPa). PETG has a lower modulus, so
# the same geometry takes less force to snap.
SNAP_YOUNG_PLA = 3000.0  # MPa
SNAP_DEFLECTION = END_WALL - BUMP_TIP_Y
SNAP_EFFECTIVE_LENGTH = BUMP_ZC - HALF

# Zip-tie eyelets: 4.4 x 2.4 mm slot, 2.4 mm thick, 8.0 mm tall
EYELET_W = 9.0
EYELET_T = 2.4
EYELET_H = 8.0
EYELET_SLOT_W = 4.4
EYELET_SLOT_H = 2.4
EYELET_SLOT_Z0 = 3.8
EYELET_XS = (12.0, 31.75, 51.5)
BASE_EYELET_YS = (6.5, 120.5)   # 111.6 mm clear span for the 111 mm board
LID_EYELET_YS = (4.0, 123.0)


# ---------------------------------------------------------------------------
# Geometry helpers
# ---------------------------------------------------------------------------
def rounded_rect_points(x0, y0, x1, y1, r, segments=16):
    """CCW rounded rectangle outline."""
    pts = []
    corners = (
        (x1 - r, y0 + r, -90.0, 0.0),
        (x1 - r, y1 - r, 0.0, 90.0),
        (x0 + r, y1 - r, 90.0, 180.0),
        (x0 + r, y0 + r, 180.0, 270.0),
    )
    for cx, cy, a0, a1 in corners:
        for i in range(segments + 1):
            a = math.radians(a0 + (a1 - a0) * i / segments)
            pts.append((cx + r * math.cos(a), cy + r * math.sin(a)))
    return pts


def ensure_ccw(points):
    """CrossSection treats clockwise contours as empty, so enforce CCW."""
    area2 = 0.0
    for i, (x0, y0) in enumerate(points):
        x1, y1 = points[(i + 1) % len(points)]
        area2 += x0 * y1 - x1 * y0
    return points if area2 > 0 else list(reversed(points))


def rounded_rect_cs(x0, y0, x1, y1, r, segments=16):
    return m.CrossSection([rounded_rect_points(x0, y0, x1, y1, r, segments)])


def extrude_z(cs, z0, z1):
    return cs.extrude(z1 - z0).translate([0.0, 0.0, z0])


def extrude_yz_cs(cs, x0, x1):
    """Extrude a (y, z) cross-section along X from x0 to x1."""
    return cs.extrude(x1 - x0).transform(
        [[0.0, 0.0, 1.0, x0], [1.0, 0.0, 0.0, 0.0], [0.0, 1.0, 0.0, 0.0]]
    )


def extrude_yz(points_yz, x0, x1):
    return extrude_yz_cs(m.CrossSection([ensure_ccw(points_yz)]), x0, x1)


def extrude_xz(cs, y0, y1):
    """Extrude an (x, z) cross-section along Y from y0 to y1 (proper rotation)."""
    return cs.extrude(y1 - y0).transform(
        [[1.0, 0.0, 0.0, 0.0], [0.0, 0.0, -1.0, y1], [0.0, 1.0, 0.0, 0.0]]
    )


def make_eyelet():
    """One upright eyelet, centered at x=0, y=0, with its base at z=0.

    The bottom extends 0.2 mm below z=0 so it fuses into the floor.
    """
    outer = rounded_rect_cs(-EYELET_W / 2, -0.2, EYELET_W / 2, EYELET_H, 1.0)
    slot = rounded_rect_cs(
        -EYELET_SLOT_W / 2,
        EYELET_SLOT_Z0,
        EYELET_SLOT_W / 2,
        EYELET_SLOT_Z0 + EYELET_SLOT_H,
        1.0,
    )
    return extrude_xz(outer - slot, -EYELET_T / 2, EYELET_T / 2)


# ---------------------------------------------------------------------------
# Base half
# ---------------------------------------------------------------------------
def build_base():
    outer = extrude_z(rounded_rect_cs(0, 0, W, H, R_OUT), 0, HALF)
    inner = extrude_z(rounded_rect_cs(IX0, IY0, IX1, IY1, R_IN), FLOOR, HALF + 10)
    base = outer - inner

    outer_foot = extrude_z(rounded_rect_cs(0, 0, W, H, R_OUT), 0, HALF + 10)

    # 45-degree underside shelves at both ends. They overlap the end walls by
    # 0.4 mm so the union is solid, and print without a horizontal overhang.
    shelf_y0 = extrude_yz(
        [(1.2, 15.05), (3.2, 17.05), (3.2, HALF), (1.2, HALF)], 0, W
    ) ^ outer_foot
    shelf_y1 = extrude_yz(
        [(H - 1.2, 15.05), (H - 3.2, 17.05), (H - 3.2, HALF), (H - 1.2, HALF)], 0, W
    ) ^ outer_foot
    base = base + shelf_y0 + shelf_y1

    # Snap tongues and bumps at the y = 0 end.
    for cx in TONGUE_CENTERS:
        tongue = m.Manifold.cube([TONGUE_WIDTH, TONGUE_THICK, TONGUE_TOP - 18.0]).translate(
            [cx - TONGUE_WIDTH / 2, TONGUE_Y0, 18.0]
        )
        bump = extrude_yz(
            [(TONGUE_Y0 + 0.2, BUMP_Z0), (BUMP_TIP_Y, BUMP_ZC), (TONGUE_Y0 + 0.2, BUMP_Z1)],
            cx - BUMP_WIDTH / 2,
            cx + BUMP_WIDTH / 2,
        )
        base = base + tongue + bump

    # Snap tongues and bumps at the y = H end (mirrored).
    for cx in TONGUE_CENTERS:
        tongue = m.Manifold.cube([TONGUE_WIDTH, TONGUE_THICK, TONGUE_TOP - 18.0]).translate(
            [cx - TONGUE_WIDTH / 2, H - TONGUE_Y1, 18.0]
        )
        bump = extrude_yz(
            [(H - TONGUE_Y0 - 0.2, BUMP_Z0), (H - BUMP_TIP_Y, BUMP_ZC), (H - TONGUE_Y0 - 0.2, BUMP_Z1)],
            cx - BUMP_WIDTH / 2,
            cx + BUMP_WIDTH / 2,
        )
        base = base + tongue + bump

    # Center guide ribs at both ends, with a 0.7 mm lead-in chamfer.
    rib_y0 = extrude_yz(
        [(TONGUE_Y0, 18.0), (TONGUE_Y1, 18.0), (TONGUE_Y1, GUIDE_TOP),
         (TONGUE_Y0 + 0.7, GUIDE_TOP), (TONGUE_Y0, GUIDE_TOP - 0.7)],
        W / 2 - GUIDE_WIDTH / 2,
        W / 2 + GUIDE_WIDTH / 2,
    )
    rib_y1 = extrude_yz(
        [(H - TONGUE_Y0, 18.0), (H - TONGUE_Y1, 18.0), (H - TONGUE_Y1, GUIDE_TOP),
         (H - TONGUE_Y0 - 0.7, GUIDE_TOP), (H - TONGUE_Y0, GUIDE_TOP - 0.7)],
        W / 2 - GUIDE_WIDTH / 2,
        W / 2 + GUIDE_WIDTH / 2,
    )
    base = base + rib_y0 + rib_y1

    # Zip-tie eyelets on the base floor, in two rows near the ends.
    eye = make_eyelet()
    for cy in BASE_EYELET_YS:
        for cx in EYELET_XS:
            base = base + eye.translate([cx, cy, FLOOR])

    return base


# ---------------------------------------------------------------------------
# Lid half
# ---------------------------------------------------------------------------
def build_lid():
    outer = extrude_z(rounded_rect_cs(0, 0, W, H, R_OUT), HALF, T)
    inner = extrude_z(rounded_rect_cs(IX0, IY0, IX1, IY1, R_IN), HALF - 2.0, T - FLOOR)
    lid = outer - inner

    # Snap grooves in the inner end walls.
    for cx in TONGUE_CENTERS:
        g0 = extrude_yz(
            [(IY0, GROOVE_Z0), (IY0 - GROOVE_DEPTH, GROOVE_ZC), (IY0, GROOVE_Z1)],
            cx - GROOVE_HALF_WIDTH,
            cx + GROOVE_HALF_WIDTH,
        )
        g1 = extrude_yz(
            [(IY1, GROOVE_Z0), (IY1 + GROOVE_DEPTH, GROOVE_ZC), (IY1, GROOVE_Z1)],
            cx - GROOVE_HALF_WIDTH,
            cx + GROOVE_HALF_WIDTH,
        )
        lid = lid - g0 - g1

    # Zip-tie eyelets on the lid floor, pointing down into the box when closed.
    eye = make_eyelet().rotate([180.0, 0.0, 0.0])
    for cy in LID_EYELET_YS:
        for cx in EYELET_XS:
            lid = lid + eye.translate([cx, cy, T - FLOOR])

    return lid


# ---------------------------------------------------------------------------
# Mesh and 3MF output
# ---------------------------------------------------------------------------
def manifold_to_arrays(man):
    mesh = man.to_mesh()
    vertices = np.asarray(mesh.vert_properties, dtype=np.float64)[:, :3]
    faces = np.asarray(mesh.tri_verts, dtype=np.int64)
    return vertices, faces


def fmt(value):
    text = f"{value:.6f}".rstrip("0").rstrip(".")
    return "0" if text in ("-0", "") else text


def write_3mf(path, objects, build_items, title):
    """Write a core-spec 3MF with one mesh per object and placed build items.

    objects: list of (id, name, vertices, faces)
    build_items: list of (object_id, (tx, ty, tz))
    """
    lines = [
        '<?xml version="1.0" encoding="UTF-8"?>',
        '<model unit="millimeter" xml:lang="en-US" '
        'xmlns="http://schemas.microsoft.com/3dmanufacturing/core/2015/02">',
        f' <metadata name="Title">{escape(title)}</metadata>',
        ' <metadata name="Application">gps_tracker_box make_box.py</metadata>',
        " <resources>",
    ]
    for obj_id, name, vertices, faces in objects:
        lines.append(f'  <object id="{obj_id}" name="{escape(name)}" type="model">')
        lines.append("   <mesh>")
        lines.append("    <vertices>")
        for x, y, z in vertices:
            lines.append(
                f'     <vertex x="{fmt(x)}" y="{fmt(y)}" z="{fmt(z)}"/>'
            )
        lines.append("    </vertices>")
        lines.append("    <triangles>")
        for a, b, c in faces:
            lines.append(f'     <triangle v1="{int(a)}" v2="{int(b)}" v3="{int(c)}"/>')
        lines.append("    </triangles>")
        lines.append("   </mesh>")
        lines.append("  </object>")
    lines.append(" </resources>")
    lines.append(" <build>")
    for obj_id, (tx, ty, tz) in build_items:
        lines.append(
            f'  <item objectid="{obj_id}" '
            f'transform="1 0 0 0 1 0 0 0 1 {fmt(tx)} {fmt(ty)} {fmt(tz)}"/>'
        )
    lines.append(" </build>")
    lines.append("</model>")
    model_xml = "\n".join(lines) + "\n"

    content_types = (
        '<?xml version="1.0" encoding="UTF-8"?>\n'
        '<Types xmlns="http://schemas.openxmlformats.org/package/2006/content-types">\n'
        ' <Default Extension="rels" '
        'ContentType="application/vnd.openxmlformats-package.relationships+xml"/>\n'
        ' <Default Extension="model" '
        'ContentType="application/vnd.ms-package.3dmanufacturing-3dmodel+xml"/>\n'
        "</Types>\n"
    )
    rels = (
        '<?xml version="1.0" encoding="UTF-8"?>\n'
        '<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships">\n'
        ' <Relationship Target="/3D/3dmodel.model" Id="rel0" '
        'Type="http://schemas.microsoft.com/3dmanufacturing/2013/01/3dmodel"/>\n'
        "</Relationships>\n"
    )

    path = Path(path)
    path.parent.mkdir(parents=True, exist_ok=True)
    with zipfile.ZipFile(path, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as zf:
        zf.writestr("[Content_Types].xml", content_types)
        zf.writestr("_rels/.rels", rels)
        zf.writestr("3D/3dmodel.model", model_xml)


def main():
    base = build_base()
    lid = build_lid()

    # Closed-position checks before moving the lid to its print orientation.
    overlap = (base ^ lid).volume()
    print(f"Base: volume={base.volume():.1f} mm^3, genus={base.genus()}, "
          f"parts={len(base.decompose())}, bounds={tuple(round(v, 3) for v in base.bounding_box())}")
    print(f"Lid:  volume={lid.volume():.1f} mm^3, genus={lid.genus()}, "
          f"parts={len(lid.decompose())}, bounds={tuple(round(v, 3) for v in lid.bounding_box())}")
    print(f"Closed base/lid overlap volume: {overlap:.6f} mm^3")
    if overlap > 1e-4:
        raise SystemExit("Base and lid intersect in the closed position")
    if len(base.decompose()) != 1 or len(lid.decompose()) != 1:
        raise SystemExit("Each half must be one connected solid")

    # Hand-snap estimate: cantilever strain at the root and total elastic force.
    l_eff = SNAP_EFFECTIVE_LENGTH
    strain = 1.5 * TONGUE_THICK * SNAP_DEFLECTION / (l_eff ** 2)
    force_one = (SNAP_YOUNG_PLA * TONGUE_WIDTH * TONGUE_THICK ** 3
                 * SNAP_DEFLECTION / (4.0 * l_eff ** 3))
    force_total = 4.0 * force_one
    print(f"Snap: effective length={l_eff:.2f} mm, root strain={strain * 100:.2f}% (PLA), "
          f"force about {force_total:.1f} N over 4 tongues")
    if strain > 0.02 or not 20.0 <= force_total <= 45.0:
        raise SystemExit("Snap tongue is outside the intended strain/force range")

    bv, bf = manifold_to_arrays(base)
    lv, lf = manifold_to_arrays(lid)

    # Flip the lid open-side up for printing: (x, y, z) -> (x, H - y, T - z).
    lv_print = np.column_stack([lv[:, 0], H - lv[:, 1], T - lv[:, 2]])

    # Place both halves on the bed with a 9 mm gap.
    base_xy = (10.0, 12.0)
    lid_xy = (10.0 + W + 9.0, 12.0)

    out = Path(__file__).with_name("gps_tracker_box.3mf")
    write_3mf(
        out,
        [
            (1, "Base", bv, bf),
            (2, "Lid", lv_print, lf),
        ],
        [
            (1, (base_xy[0], base_xy[1], 0.0)),
            (2, (lid_xy[0], lid_xy[1], 0.0)),
        ],
        "GPS tracker box - snap lid, 63.5 x 127 x 38.1 mm",
    )
    print(f"Wrote {out} ({out.stat().st_size} bytes)")
    print(f"Plate extents: X {base_xy[0]:.1f} to {lid_xy[0] + W:.1f} mm, "
          f"Y {base_xy[1]:.1f} to {base_xy[1] + H:.1f} mm "
          f"({lid_xy[0] + W - base_xy[0]:.1f} x {H:.1f} mm footprint)")


if __name__ == "__main__":
    main()
