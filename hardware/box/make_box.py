#!/usr/bin/env python3
"""Generate gps_tracker_box.3mf: a hinged, two-clasp box for the tracker.

Outer shells (without hinge and clasp finger tabs): 76.4 x 144.0 x 48.0 mm.
The base and lid have same-size outer shells, each 76.4 x 144.0 x 24.0 mm.
With the hinge and the finger tabs, the closed box spans 88.6 x 144.0 x 48.0 mm.
Inside size is 73.2 x 140.8 x 44.0 mm. That fits an item of 63.5 x 127 x 38.1 mm
(2.5 x 5 x 1.5 in) with room for a zip-tie layer on each side.

A 5-knuckle hinge on the back long side joins the base and lid with one
printed pin. Two easy clasps with finger tabs sit on the front long side.
There are 12 floor eyelets (6 per half) and 16 side eyelets (8 per half, in
pairs on both long walls). Every eyelet is the same tab with a 4.4 x 2.4 mm
slot, so ties can be threaded and cinched easily.

Print three parts open-side up with no supports: Base, Lid, and Hinge pin.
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
# Outside, inside, walls (mm)
# ---------------------------------------------------------------------------
W = 76.4                 # outside width (X) of each shell
H = 144.0                # outside length (Y)
T = 48.0                 # closed thickness (Z)
HALF = T / 2.0           # 24.0 mm for each outer shell

WALL = 1.6
FLOOR = 2.0
R_OUT = 6.0
R_IN = R_OUT - WALL      # 4.4 mm

IX0 = WALL
IX1 = W - WALL           # 74.8
IY0 = WALL
IY1 = H - WALL           # 142.4
W_IN = IX1 - IX0         # 73.2
H_IN = IY1 - IY0         # 140.8
T_IN = T - 2.0 * FLOOR   # 44.0

# Target item: 2.5 x 5 x 1.5 in = 63.5 x 127.0 x 38.1 mm
ITEM_W, ITEM_H, ITEM_T = 63.5, 127.0, 38.1
TIE_LAYER = 1.4          # one small zip-tie layer on each side
MIN_FIT_SPARE = 2.0      # keep at least 2 mm spare after the tie layer

# ---------------------------------------------------------------------------
# Zip-tie eyelets (same tab shape on the floor, ceiling, and side walls)
# ---------------------------------------------------------------------------
EYELET_W = 9.0           # tab width
EYELET_T = 2.4           # tab thickness
EYELET_H = 8.0           # tab height
EYELET_SLOT_W = 4.4
EYELET_SLOT_H = 2.4
EYELET_SLOT_Z0 = 3.8     # slot center 5.0 mm from the mounting surface
SIDE_EYELET_EMBED = 0.2
SIDE_EYELET_INTRUSION = EYELET_T - SIDE_EYELET_EMBED  # 2.2 mm into the cavity

# Floor eyelets: two rows of three, 2.0 mm from the end walls.
EYELET_WALL_GAP = 2.0
EYELET_XS = (IX0 + 11.4, W / 2.0, IX1 - 11.4)   # 13.0, 38.2, 63.4
EYELET_YS = (
    IY0 + EYELET_WALL_GAP + EYELET_T / 2.0,
    IY1 - EYELET_WALL_GAP - EYELET_T / 2.0,
)  # 4.8, 139.2

# Side eyelets: two pairs on each long wall of each half.
# Pair centers are 38 and 106 mm from the end; the two tabs in a pair are
# 12 mm apart center to center. Each pair lets one tie wrap around the item
# and come back out the same wall.
SIDE_SLOT_W = 4.4
SIDE_SLOT_H = 2.4
SIDE_SLOT_R = 1.0
SIDE_PAIR_CENTERS = (H / 2.0 - 34.0, H / 2.0 + 34.0)        # 38.0, 106.0
SIDE_PAIR_GAP = 12.0
SIDE_SLOT_YS = tuple(
    cy + d for cy in SIDE_PAIR_CENTERS for d in (-SIDE_PAIR_GAP / 2.0, SIDE_PAIR_GAP / 2.0)
)  # 32, 44, 100, 112
SIDE_SLOT_Z_BASE = FLOOR + 5.0               # 7.0, slot center
SIDE_SLOT_Z_LID = T - FLOOR - 5.0            # 41.0, slot center

# ---------------------------------------------------------------------------
# Hinge on the back long side (x = 0), with one printed pin
# ---------------------------------------------------------------------------
HINGE_X = -4.4
HINGE_R = 3.4
HINGE_OUT = abs(HINGE_X) + HINGE_R            # 7.8 mm past the back wall
HINGE_BORE_D = 3.0
HINGE_BORE_R = HINGE_BORE_D / 2.0             # 1.5 mm
HINGE_LUG_W = 8.0
HINGE_LUG_GAP = 0.6
HINGE_LUG_COUNT = 5
HINGE_SPAN = HINGE_LUG_COUNT * HINGE_LUG_W + (HINGE_LUG_COUNT - 1) * HINGE_LUG_GAP  # 42.4
HINGE_Y0 = H / 2.0 - HINGE_SPAN / 2.0         # 50.8
HINGE_BASE_LUGS = (0, 2, 4)
HINGE_LID_LUGS = (1, 3)
PIN_D = 2.6
PIN_R = PIN_D / 2.0                           # 1.3 mm, 0.2 mm radial clearance
PIN_HEAD_D = 5.4
PIN_HEAD_H = 2.4
PIN_SHAFT_L = HINGE_SPAN + 3.0                # 45.4 mm
PIN_TOTAL_H = PIN_HEAD_H + PIN_SHAFT_L        # 47.8 mm

# ---------------------------------------------------------------------------
# Front clasps (x = W long side), easy to open with finger tabs
# ---------------------------------------------------------------------------
CLASP_YS = (H / 2.0 - 34.0, H / 2.0 + 34.0)   # 38.0, 106.0
CLASP_WIDTH = 8.0
CLASP_THICK = 1.0
SNAP_GAP = 0.4
SNAP_OVERLAP = 0.25
CLASP_START = HALF - 0.8                      # 23.2, buried in the shelf
CLASP_TOP = HALF + 8.6                        # 32.6
CLASP_TONGUE_X0 = W + SNAP_GAP                # W + 0.4, inner face
CLASP_TONGUE_X1 = CLASP_TONGUE_X0 + CLASP_THICK  # W + 1.4, outer face
CLASP_SHELF_OUT = SNAP_GAP + CLASP_THICK      # 1.4
FINGER_TAB_OUT = 3.0                          # extra reach past the tongue
FINGER_TAB_H = 2.5
FINGER_WIDTH = 10.0
CLASP_EXTENT_X = W + CLASP_SHELF_OUT + FINGER_TAB_OUT  # W + 3.4
BUMP_Z0, BUMP_Z1, BUMP_ZC = HALF + 4.45, HALF + 5.85, HALF + 5.15
BUMP_WIDTH = 4.0
GROOVE_DEPTH = 0.6                           # leaves 1.0 mm of wall at the groove
GROOVE_Z0, GROOVE_Z1, GROOVE_ZC = HALF + 4.2, HALF + 6.1, HALF + 5.15
GROOVE_HALF_WIDTH = BUMP_WIDTH / 2.0 + 0.2   # 2.2
SHELF_DEPTH = 1.4
SHELF_EDGE_H = 1.4
SHELF_OVERLAP = 0.4
SHELF_Z_LOW = HALF - SHELF_EDGE_H - (SHELF_DEPTH + SHELF_OVERLAP)  # 20.8
SHELF_Z_MID = HALF - SHELF_EDGE_H             # 22.6
SHELF_HALF_Y = CLASP_WIDTH / 2.0 + 1.5        # 5.5

# Hand-snap estimate for PLA (E = 3000 MPa). PETG takes less force.
SNAP_YOUNG_PLA = 3000.0
SNAP_DEFLECTION = SNAP_OVERLAP
SNAP_EFFECTIVE_LENGTH = BUMP_ZC - HALF        # 5.15 mm
CLASP_COUNT = len(CLASP_YS)

# Derived counts for checks and messages.
FLOOR_EYELETS_PER_HALF = len(EYELET_XS) * len(EYELET_YS)       # 6
SIDE_EYELETS_PER_HALF = 2 * len(SIDE_SLOT_YS)                 # 8
EYELETS_PER_HALF = FLOOR_EYELETS_PER_HALF + SIDE_EYELETS_PER_HALF  # 14
SIDE_PAIRS_PER_HALF = 2 * len(SIDE_PAIR_CENTERS)              # 4
EYELETS_TOTAL = 2 * EYELETS_PER_HALF                           # 28
SIDE_PAIRS_TOTAL = 2 * SIDE_PAIRS_PER_HALF                     # 8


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


def extrude_xz_cs(cs, y0, y1):
    """Extrude an (x, z) cross-section along Y from y0 to y1 (proper rotation)."""
    return cs.extrude(y1 - y0).transform(
        [[1.0, 0.0, 0.0, 0.0], [0.0, 0.0, -1.0, y1], [0.0, 1.0, 0.0, 0.0]]
    )


def extrude_xz(points_xz, y0, y1):
    return extrude_xz_cs(m.CrossSection([ensure_ccw(points_xz)]), y0, y1)


def cylinder_y(radius, y0, y1, x, z, segments=64):
    """Cylinder with its axis along Y from y0 to y1, centered at (x, z)."""
    return (
        m.Manifold.cylinder(y1 - y0, radius, radius, segments)
        .rotate([-90.0, 0.0, 0.0])
        .translate([x, y0, z])
    )


def cylinder_z(radius, z0, z1, x=0.0, y=0.0, segments=64):
    return m.Manifold.cylinder(z1 - z0, radius, radius, segments).translate([x, y, z0])


def eyelet_profile():
    xz_outer = rounded_rect_cs(-EYELET_W / 2, -0.2, EYELET_W / 2, EYELET_H, 1.0)
    xz_slot = rounded_rect_cs(
        -EYELET_SLOT_W / 2,
        EYELET_SLOT_Z0,
        EYELET_SLOT_W / 2,
        EYELET_SLOT_Z0 + EYELET_SLOT_H,
        1.0,
    )
    return xz_outer - xz_slot


def make_floor_eyelet():
    """Eyelet for the floor: 9 mm along X, 2.4 mm thick in Y, slot runs along Y."""
    return extrude_xz_cs(eyelet_profile(), -EYELET_T / 2.0, EYELET_T / 2.0)


def make_side_eyelet():
    """Eyelet for a side wall: 9 mm along Y, 2.4 mm thick in X, slot runs along X.

    The slot is the same XZ profile rotated into the YZ plane.
    """
    profile = eyelet_profile()
    yz_outer = profile
    return extrude_yz_cs(yz_outer, -EYELET_T / 2.0, EYELET_T / 2.0)


def make_side_wall_cut(z_center):
    """Eight horizontal slots through the two long walls at one height."""
    cuts = []
    for cy in SIDE_SLOT_YS:
        slot_cs = rounded_rect_cs(
            cy - SIDE_SLOT_W / 2,
            z_center - SIDE_SLOT_H / 2,
            cy + SIDE_SLOT_W / 2,
            z_center + SIDE_SLOT_H / 2,
            SIDE_SLOT_R,
        )
        cuts.append(extrude_yz_cs(slot_cs, -1.0, WALL + 1.0))
        cuts.append(extrude_yz_cs(slot_cs, W - WALL - 1.0, W + 1.0))
    return m.Manifold.batch_boolean(cuts, m.OpType.Add)


def lug_y_range(index):
    y0 = HINGE_Y0 + index * (HINGE_LUG_W + HINGE_LUG_GAP)
    return y0, y0 + HINGE_LUG_W


def make_hinge_lug(index, for_lid):
    """One hinge lug: barrel around the pin, bore, and 45-degree support gusset."""
    y0, y1 = lug_y_range(index)
    if for_lid:
        gusset = [(SHELF_OVERLAP, HALF), (SHELF_OVERLAP, HALF + HINGE_OUT + SHELF_OVERLAP),
                  (-HINGE_OUT, HALF)]
    else:
        gusset = [(SHELF_OVERLAP, HALF), (SHELF_OVERLAP, HALF - HINGE_OUT - SHELF_OVERLAP),
                  (-HINGE_OUT, HALF)]
    lug = extrude_xz(gusset, y0, y1) + cylinder_y(HINGE_R, y0, y1, HINGE_X, HALF)
    lug = lug - cylinder_y(HINGE_BORE_R, y0 - 0.5, y1 + 0.5, HINGE_X, HALF)
    return lug


def make_hinge_pin_print_object():
    """Pin standing on its head for printing (head at z = 0)."""
    head = cylinder_z(PIN_HEAD_D / 2.0, 0.0, PIN_HEAD_H)
    shaft = cylinder_z(PIN_R, PIN_HEAD_H - 0.2, PIN_TOTAL_H)
    return head + shaft


# ---------------------------------------------------------------------------
# Base half
# ---------------------------------------------------------------------------
def build_base():
    outer = extrude_z(rounded_rect_cs(0, 0, W, H, R_OUT), 0, HALF)
    inner = extrude_z(rounded_rect_cs(IX0, IY0, IX1, IY1, R_IN), FLOOR, HALF + 10)
    base = outer - inner

    # Back hinge lugs (alternating along Y).
    for index in HINGE_BASE_LUGS:
        base = base + make_hinge_lug(index, for_lid=False)

    # Two front clasps with finger tabs.
    tongue_h = CLASP_TOP - CLASP_START
    for cy in CLASP_YS:
        # Shelf under the clasp tongue, with a 45-degree underside.
        shelf = extrude_xz(
            [(W - SHELF_OVERLAP, SHELF_Z_LOW), (W + CLASP_SHELF_OUT, SHELF_Z_MID),
             (W + CLASP_SHELF_OUT, HALF), (W - SHELF_OVERLAP, HALF)],
            cy - SHELF_HALF_Y,
            cy + SHELF_HALF_Y,
        )
        # Tongue outside the front wall.
        tongue = m.Manifold.cube([CLASP_THICK, CLASP_WIDTH, tongue_h]).translate(
            [CLASP_TONGUE_X0, cy - CLASP_WIDTH / 2.0, CLASP_START]
        )
        # Snap bump on the inner face of the tongue.
        bump = extrude_xz(
            [(CLASP_TONGUE_X0 + 0.2, BUMP_Z0), (W - SNAP_OVERLAP, BUMP_ZC),
             (CLASP_TONGUE_X0 + 0.2, BUMP_Z1)],
            cy - BUMP_WIDTH / 2.0,
            cy + BUMP_WIDTH / 2.0,
        )
        # Finger tab with a 45-degree underside so it prints with no support.
        finger = extrude_xz(
            [(CLASP_TONGUE_X1, CLASP_TOP - FINGER_TAB_H), (CLASP_TONGUE_X1, CLASP_TOP),
             (CLASP_TONGUE_X1 + FINGER_TAB_OUT, CLASP_TOP)],
            cy - FINGER_WIDTH / 2.0,
            cy + FINGER_WIDTH / 2.0,
        )
        base = base + shelf + tongue + bump + finger

    # Floor eyelets in the two end strips (same tab as the lid eyelets).
    floor_eye = make_floor_eyelet()
    for cy in EYELET_YS:
        for cx in EYELET_XS:
            base = base + floor_eye.translate([cx, cy, FLOOR])

    # Side eyelets on both inner long walls, flush to the wall with 0.2 mm embed.
    side_eye = make_side_eyelet()
    for cy in SIDE_SLOT_YS:
        base = base + side_eye.translate([IX0 + EYELET_T / 2.0 - SIDE_EYELET_EMBED, cy, FLOOR])
        base = base + side_eye.translate([IX1 - EYELET_T / 2.0 + SIDE_EYELET_EMBED, cy, FLOOR])

    # Cut the side wall openings that line up with the side eyelets.
    base = base - make_side_wall_cut(SIDE_SLOT_Z_BASE)
    return base


# ---------------------------------------------------------------------------
# Lid half
# ---------------------------------------------------------------------------
def build_lid():
    outer = extrude_z(rounded_rect_cs(0, 0, W, H, R_OUT), HALF, T)
    inner = extrude_z(rounded_rect_cs(IX0, IY0, IX1, IY1, R_IN), HALF - 2.0, T - FLOOR)
    lid = outer - inner

    # Back hinge lugs (alternating with the base lugs).
    for index in HINGE_LID_LUGS:
        lid = lid + make_hinge_lug(index, for_lid=True)

    # Two clasp grooves in the outer front face.
    for cy in CLASP_YS:
        groove = extrude_xz(
            [(W, GROOVE_Z0), (W - GROOVE_DEPTH, GROOVE_ZC), (W, GROOVE_Z1)],
            cy - GROOVE_HALF_WIDTH,
            cy + GROOVE_HALF_WIDTH,
        )
        lid = lid - groove

    # Floor eyelets on the lid, pointing down into the box when closed.
    floor_eye = make_floor_eyelet().rotate([180.0, 0.0, 0.0])
    for cy in EYELET_YS:
        for cx in EYELET_XS:
            lid = lid + floor_eye.translate([cx, cy, T - FLOOR])

    # Side eyelets hanging from the ceiling, against both inner long walls.
    side_eye = make_side_eyelet().rotate([180.0, 0.0, 0.0])
    for cy in SIDE_SLOT_YS:
        lid = lid + side_eye.translate([IX0 + EYELET_T / 2.0 - SIDE_EYELET_EMBED, cy, T - FLOOR])
        lid = lid + side_eye.translate([IX1 - EYELET_T / 2.0 + SIDE_EYELET_EMBED, cy, T - FLOOR])

    # Cut the side wall openings that line up with the side eyelets.
    lid = lid - make_side_wall_cut(SIDE_SLOT_Z_LID)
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
    """Write a core-spec 3MF with one mesh per object and placed build items."""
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
            lines.append(f'     <vertex x="{fmt(x)}" y="{fmt(y)}" z="{fmt(z)}"/>')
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
    pin = make_hinge_pin_print_object()

    # Closed-position checks before moving the lid to its print orientation.
    overlap = (base ^ lid).volume()
    print(f"Base: volume={base.volume():.1f} mm^3, genus={base.genus()}, "
          f"parts={len(base.decompose())}, bounds={tuple(round(v, 3) for v in base.bounding_box())}")
    print(f"Lid:  volume={lid.volume():.1f} mm^3, genus={lid.genus()}, "
          f"parts={len(lid.decompose())}, bounds={tuple(round(v, 3) for v in lid.bounding_box())}")
    print(f"Pin:  volume={pin.volume():.1f} mm^3, parts={len(pin.decompose())}, "
          f"bounds={tuple(round(v, 3) for v in pin.bounding_box())}")
    print(f"Closed base/lid overlap volume: {overlap:.6f} mm^3")
    if overlap > 1e-4:
        raise SystemExit("Base and lid intersect in the closed position")
    if len(base.decompose()) != 1 or len(lid.decompose()) != 1 or len(pin.decompose()) != 1:
        raise SystemExit("Each printed part must be one connected solid")
    if (base.genus() != EYELETS_PER_HALF + len(HINGE_BASE_LUGS)
            or lid.genus() != EYELETS_PER_HALF + len(HINGE_LID_LUGS)):
        raise SystemExit("Openings or hinge bores do not match the model counts")
    if EYELETS_PER_HALF != 14 or CLASP_COUNT != 2 or PIN_D >= HINGE_BORE_D:
        raise SystemExit("Unexpected eyelet, clasp, or hinge counts")

    # Item fit checks, including one zip-tie layer on each side.
    eyelet_span = EYELET_YS[1] - EYELET_YS[0] - EYELET_T
    fit_w = W_IN - 2.0 * SIDE_EYELET_INTRUSION - ITEM_W - 2.0 * TIE_LAYER
    fit_l = eyelet_span - ITEM_H - 2.0 * TIE_LAYER
    fit_t = T_IN - ITEM_T - 2.0 * TIE_LAYER
    if min(fit_w, fit_l, fit_t) < MIN_FIT_SPARE:
        raise SystemExit("Not enough room for the item plus zip-tie layers")
    print(f"Inside space: {W_IN:.1f} x {H_IN:.1f} x {T_IN:.1f} mm; "
          f"item {ITEM_W:.1f} x {ITEM_H:.1f} x {ITEM_T:.1f} mm")
    print(f"Fit spare with tie layer: width={fit_w:.1f}, length={fit_l:.1f}, "
          f"height={fit_t:.1f} mm (floor eyelet clear span={eyelet_span:.1f} mm)")

    # Hand-snap estimate for the two front clasps.
    l_eff = SNAP_EFFECTIVE_LENGTH
    strain = 1.5 * CLASP_THICK * SNAP_DEFLECTION / (l_eff ** 2)
    force_one = (SNAP_YOUNG_PLA * CLASP_WIDTH * CLASP_THICK ** 3
                 * SNAP_DEFLECTION / (4.0 * l_eff ** 3))
    force_total = CLASP_COUNT * force_one
    print(f"Clasps: {CLASP_COUNT} tongues, effective length={l_eff:.2f} mm, "
          f"root strain={strain * 100:.2f}% (PLA), force about {force_total:.1f} N")
    if strain > 0.02 or not 12.0 <= force_total <= 30.0:
        raise SystemExit("Clasp tongue is outside the intended strain/force range")
    print(f"Eyelets: {FLOOR_EYELETS_PER_HALF} floor + {SIDE_EYELETS_PER_HALF} side per half; "
          f"{EYELETS_TOTAL} total, {SIDE_PAIRS_TOTAL} side pairs")

    closed = (base + lid).bounding_box()
    closed_w = closed[3] - closed[0]
    print(f"Closed extents: {closed_w:.1f} x {closed[4] - closed[1]:.1f} "
          f"x {closed[5] - closed[2]:.1f} mm (including hinge and finger tabs)")

    bv, bf = manifold_to_arrays(base)
    lv, lf = manifold_to_arrays(lid)
    pv, pf = manifold_to_arrays(pin)

    # Flip the lid open-side up for printing: (x, y, z) -> (x, H - y, T - z).
    lv_print = np.column_stack([lv[:, 0], H - lv[:, 1], T - lv[:, 2]])

    # Plate layout: Base, Lid, and pin with 5 mm gaps.
    plate_margin = 8.0
    plate_gap = 5.0
    base_x0 = -HINGE_OUT
    lid_x0 = -HINGE_OUT
    lid_x1 = W
    base_xy = (plate_margin - base_x0, plate_margin)
    base_max_x = base_xy[0] + CLASP_EXTENT_X
    lid_xy = (base_max_x + plate_gap - lid_x0, plate_margin)
    lid_max_x = lid_xy[0] + lid_x1
    pin_xy = (lid_max_x + plate_gap + PIN_HEAD_D / 2.0, H / 2.0)
    plate_x0 = plate_margin
    plate_x1 = pin_xy[0] + PIN_HEAD_D / 2.0
    plate_y0 = plate_margin
    plate_y1 = plate_margin + H

    out = Path(__file__).with_name("gps_tracker_box.3mf")
    write_3mf(
        out,
        [
            (1, "Base", bv, bf),
            (2, "Lid", lv_print, lf),
            (3, "Hinge pin", pv, pf),
        ],
        [
            (1, (base_xy[0], base_xy[1], 0.0)),
            (2, (lid_xy[0], lid_xy[1], 0.0)),
            (3, (pin_xy[0], pin_xy[1], 0.0)),
        ],
        f"GPS tracker box - hinged lid, {closed_w:.1f} x {H:.1f} x {T:.1f} mm closed",
    )
    print(f"Wrote {out} ({out.stat().st_size} bytes)")
    print(f"Plate extents: X {plate_x0:.1f} to {plate_x1:.1f} mm, "
          f"Y {plate_y0:.1f} to {plate_y1:.1f} mm "
          f"({plate_x1 - plate_x0:.1f} x {H:.1f} mm footprint)")


if __name__ == "__main__":
    main()
