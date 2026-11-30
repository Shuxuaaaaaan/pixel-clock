"""
Parametric CAD generator for the 8x32 WS2812 Pixel Clock Enclosure.
Target printer: Bambu Lab P1P (256 x 256 x 256 mm, 0.4 mm nozzle, PLA).

Generates:
  1. Assembled STEP models in hardware/step/
  2. Slice-ready STL files in hardware/stl/:
     - pixel_clock_front_body_p1p_ready.stl
     - pixel_clock_back_cover_p1p_ready.stl
     - pixel_clock_controller_backpack_body.stl
     - pixel_clock_controller_backpack_lid.stl
  3. Reference assembled STLs in hardware/stl/ (_ref_assembled_*.stl)
"""

from __future__ import annotations

from pathlib import Path
import sys

import build123d as bd
import trimesh

CAD_DIR = Path(__file__).resolve().parent
HW_DIR = CAD_DIR.parent
STL_DIR = HW_DIR / "stl"
STEP_DIR = HW_DIR / "step"
STL_DIR.mkdir(parents=True, exist_ok=True)
STEP_DIR.mkdir(parents=True, exist_ok=True)

sys.path.insert(0, str(CAD_DIR))
import config as C  # noqa: E402


# ---------------------------------------------------------------------------
# Helpers
# ---------------------------------------------------------------------------
def xz_plane(y: float) -> bd.Plane:
    """Plane parallel to X-Z at world Y = y; extrude(-d) extends in +Y."""
    return bd.Plane.XZ.offset(-y)


def box_xyz(x0: float, x1: float, y0: float, y1: float, z0: float, z1: float) -> bd.Part:
    """Axis-aligned solid box spanning [x0,x1] x [y0,y1] x [z0,z1]."""
    return bd.Box(x1 - x0, y1 - y0, z1 - z0).locate(
        bd.Pos((x0 + x1) / 2.0, (y0 + y1) / 2.0, (z0 + z1) / 2.0)
    )


def prism_yz_extrude_x(pts_yz: list[tuple[float, float]], x0: float, x1: float) -> bd.Part:
    """Extrude a 2D (Y, Z) polygon along +X from x0 to x1."""
    with bd.BuildPart() as p:
        with bd.BuildSketch(bd.Plane.YZ.offset(x0)):
            with bd.BuildLine():
                bd.Polyline(*pts_yz, close=True)
            bd.make_face()
        bd.extrude(amount=x1 - x0)
    return p.part


def prism_xz_extrude_y(pts_xz: list[tuple[float, float]], y0: float, y1: float) -> bd.Part:
    """Extrude a 2D (X, Z) polygon along +Y from y0 to y1."""
    with bd.BuildPart() as p:
        with bd.BuildSketch(xz_plane(y0)):
            with bd.BuildLine():
                bd.Polyline(*pts_xz, close=True)
            bd.make_face()
        bd.extrude(amount=-(y1 - y0))
    return p.part


def prism_xy_extrude_z(pts_xy: list[tuple[float, float]], z0: float, z1: float) -> bd.Part:
    """Extrude a 2D (X, Y) polygon along +Z from z0 to z1."""
    with bd.BuildPart() as p:
        with bd.BuildSketch(bd.Plane.XY.offset(z0)):
            with bd.BuildLine():
                bd.Polyline(*pts_xy, close=True)
            bd.make_face()
        bd.extrude(amount=z1 - z0)
    return p.part


def diamond_slot_xz(cx: float, z_bot: float, z_top: float, w: float, y0: float, y1: float) -> bd.Part:
    """Self-supporting vertical slot with 45-deg pointed top & bottom ends."""
    hw = w / 2.0
    pts = [
        (cx, z_bot),
        (cx + hw, z_bot + hw),
        (cx + hw, z_top - hw),
        (cx, z_top),
        (cx - hw, z_top - hw),
        (cx - hw, z_bot + hw),
    ]
    return prism_xz_extrude_y(pts, y0, y1)


def orient_p1p_antidiagonal(part: bd.Part, z_shift: float = 0.0) -> bd.Part:
    """
    Shift Z by z_shift so bottom sits at Z=0, rotate -45 deg around Z (anti-diagonal),
    and center XY bounding box at (128, 128) on the 256x256 P1P bed.
    """
    p = part.translate((0.0, 0.0, z_shift))
    p = p.rotate(bd.Axis.Z, -45.0)
    bb = p.bounding_box()
    cx = (bb.min.X + bb.max.X) / 2.0
    cy = (bb.min.Y + bb.max.Y) / 2.0
    return p.translate((C.P1P_BED_SIZE / 2.0 - cx, C.P1P_BED_SIZE / 2.0 - cy, -bb.min.Z))


# ---------------------------------------------------------------------------
# 1. Front Housing + Diffuser + 8x32 Grid
# ---------------------------------------------------------------------------
def build_front_body(add_print_aids: bool = False) -> bd.Part:
    hx = C.L_OUT / 2.0
    px = C.POCKET_W / 2.0
    pz_bot = C.BOTTOM_SOLID_H
    pz_top = C.BOTTOM_SOLID_H + C.POCKET_H
    rx = C.POCKET_W / 2.0 + C.COVER_STEP
    rz_bot = pz_bot - C.COVER_STEP
    rz_top_inner = 91.40  # 45-deg ramp from (Y=7.2, Z=87.8) -> (Y=10.8, Z=91.4)

    parts_add: list[bd.Part] = []
    parts_cut: list[bd.Part] = []

    # 1) Front translucent diffuser (Y = 0 .. 0.6)
    parts_add.append(box_xyz(-hx, hx, 0.0, C.Y_DIFFUSER_END, 0.0, C.H_OUT))

    # 2) 8x32 Anti-Crosstalk Grid (Y = 0.6 .. 5.2) via fast batch rib fusion
    y_g0, y_g1 = C.Y_DIFFUSER_END, C.Y_GRID_END
    grid_frame = box_xyz(-hx, hx, y_g0, y_g1, 0.0, C.H_OUT).cut(
        box_xyz(
            -C.GRID_WIN_X_HALF,
            C.GRID_WIN_X_HALF,
            y_g0 - 0.1,
            y_g1 + 0.1,
            C.Z_CENTER - C.GRID_WIN_Z_HALF,
            C.Z_CENTER + C.GRID_WIN_Z_HALF,
        )
    )
    parts_add.append(grid_frame)
    for i in range(1, C.COLS):
        rx_rib = (i - C.COLS / 2.0) * C.LED_PITCH
        parts_add.append(
            box_xyz(
                rx_rib - C.GRID_WALL_THK / 2.0,
                rx_rib + C.GRID_WALL_THK / 2.0,
                y_g0,
                y_g1,
                C.Z_CENTER - C.GRID_WIN_Z_HALF - 0.5,
                C.Z_CENTER + C.GRID_WIN_Z_HALF + 0.5,
            )
        )
    for j in range(1, C.ROWS):
        rz_rib = C.Z_CENTER + (j - C.ROWS / 2.0) * C.LED_PITCH
        parts_add.append(
            box_xyz(
                -C.GRID_WIN_X_HALF - 0.5,
                C.GRID_WIN_X_HALF + 0.5,
                y_g0,
                y_g1,
                rz_rib - C.GRID_WALL_THK / 2.0,
                rz_rib + C.GRID_WALL_THK / 2.0,
            )
        )

    # 3) Front LED & Capacitor clearance perimeter (Y = 5.2 .. 6.6)
    parts_add.append(
        box_xyz(-hx, hx, C.Y_GRID_END, C.Y_FPC_FRONT, 0.0, C.H_OUT).cut(
            box_xyz(
                -C.GRID_WIN_X_HALF,
                C.GRID_WIN_X_HALF,
                C.Y_GRID_END - 0.1,
                C.Y_FPC_FRONT + 0.1,
                C.Z_CENTER - C.GRID_WIN_Z_HALF,
                C.Z_CENTER + C.GRID_WIN_Z_HALF,
            )
        )
    )

    # 4) FPC pocket + cooling plenum outer wall (Y = 6.6 .. 10.8)
    parts_add.append(
        box_xyz(-hx, hx, C.Y_FPC_FRONT, C.Y_COVER_INNER, 0.0, C.H_OUT).cut(
            box_xyz(-px, px, C.Y_FPC_FRONT - 0.1, C.Y_COVER_INNER + 0.1, pz_bot, rz_top_inner)
        )
    )

    # 45-deg self-supporting top inner ceiling wedge (Y = 7.2..10.8, Z = 87.8..91.4)
    parts_add.append(
        prism_yz_extrude_x(
            [(7.2, rz_top_inner), (7.2, pz_top), (C.Y_COVER_INNER, rz_top_inner)],
            -px,
            px,
        )
    )

    # 5) Rear socket wall for flush Back Cover (Y = 10.8 .. 13.4)
    parts_add.append(
        box_xyz(-hx, hx, C.Y_COVER_INNER, C.T_TOTAL, 0.0, C.H_OUT).cut(
            box_xyz(-rx, rx, C.Y_COVER_INNER - 0.1, C.T_TOTAL + 0.1, rz_bot, rz_top_inner)
        )
    )

    # 6) Soft crush centering ribs inside FPC pocket (Y = 6.6 .. 7.0)
    rib_r = C.CRUSH_RIB_PROTRUSION
    for sx in (-1.0, 1.0):
        for z_pos in (24.0, 68.0):
            x0 = sx * px - (rib_r if sx > 0 else 0.0)
            x1 = sx * px + (0.0 if sx > 0 else rib_r)
            parts_add.append(box_xyz(x0, x1, C.Y_FPC_FRONT, C.Y_FPC_BACK, z_pos - 1.5, z_pos + 1.5))
    for x_pos in (-110.0, 0.0, 110.0):
        parts_add.append(box_xyz(x_pos - 2.0, x_pos + 2.0, C.Y_FPC_FRONT, C.Y_FPC_BACK, pz_bot, pz_bot + rib_r))
        parts_add.append(box_xyz(x_pos - 2.0, x_pos + 2.0, C.Y_FPC_FRONT, C.Y_FPC_BACK, pz_top - rib_r, pz_top))

    body = parts_add[0].fuse(*parts_add[1:])

    # 7) Top Cooling Chimney Exhaust Vents (open at Z = H_OUT, zero overhang)
    for cx in (-135.0, -105.0, -75.0, -45.0, -15.0, 15.0, 45.0, 75.0, 105.0, 135.0):
        parts_cut.append(box_xyz(cx - 10.0, cx + 10.0, 8.0, 10.6, 87.8, C.H_OUT + 0.5))

    # 8) Side Snap Latch Catch Pockets (45-deg top ramp) + rear fingernail pry notch
    for sx in (-1.0, 1.0):
        x_in = sx * rx
        x_out = sx * (rx + 1.05)
        x0, x1 = min(x_in, x_out), max(x_in, x_out)
        catch_pts = [
            (11.4, C.Z_CENTER - 5.5),
            (12.6, C.Z_CENTER - 5.5),
            (12.6, C.Z_CENTER + 5.5),
            (11.4, C.Z_CENTER + 6.7),
        ]
        parts_cut.append(prism_yz_extrude_x(catch_pts, x0, x1))
        pry_in = sx * (rx - 0.5)
        pry_out = sx * (rx + 1.4)
        px0, px1 = min(pry_in, pry_out), max(pry_in, pry_out)
        parts_cut.append(box_xyz(px0, px1, 12.6, C.T_TOTAL + 0.5, C.Z_CENTER - 3.0, C.Z_CENTER + 3.0))

    # 9) Top & Bottom Snap Detent Pockets (Y = 11.4 .. 12.6)
    for cx in (-115.0, -40.0, 40.0, 115.0):
        top_pts = [
            (cx - 5.4, rz_top_inner - 0.1),
            (cx + 5.4, rz_top_inner - 0.1),
            (cx + 4.5, rz_top_inner + 0.8),
            (cx - 4.5, rz_top_inner + 0.8),
        ]
        parts_cut.append(prism_xz_extrude_y(top_pts, 11.4, 12.6))
        bot_pts = [
            (cx - 5.4, rz_bot + 0.1),
            (cx + 5.4, rz_bot + 0.1),
            (cx + 4.5, rz_bot - 0.8),
            (cx - 4.5, rz_bot - 0.8),
        ]
        parts_cut.append(prism_xz_extrude_y(bot_pts, 11.4, 12.6))

    # 10) Bottom-back cable escape notch (45-deg roofed arch at X=0, Y=11.2..13.4)
    cable_arch = [
        (-4.0, -0.1),
        (4.0, -0.1),
        (4.0, 1.8),
        (0.0, 5.2),
        (-4.0, 1.8),
    ]
    parts_cut.append(prism_xz_extrude_y(cable_arch, 11.2, C.T_TOTAL + 0.5))

    # 11) Subtle 45-deg top outer corner bevels (keeps Z=0 base flat & sharp)
    for sx in (-1.0, 1.0):
        x_edge = sx * hx
        if sx > 0:
            pts = [(x_edge + 0.1, C.H_OUT + 0.1), (x_edge - 2.0, C.H_OUT + 0.1), (x_edge + 0.1, C.H_OUT - 2.0)]
        else:
            pts = [(x_edge - 0.1, C.H_OUT + 0.1), (x_edge - 0.1, C.H_OUT - 2.0), (x_edge + 2.0, C.H_OUT + 0.1)]
        parts_cut.append(prism_xz_extrude_y(pts, -0.5, C.T_TOTAL + 0.5))

    body = body.cut(*parts_cut)

    # 12) Integrated breakaway mouse ears on P1P print version (Z = 0 .. 0.40)
    if add_print_aids:
        ears: list[bd.Part] = []
        for ex in (-154.0, -90.0, 90.0, 154.0):
            for ey in (-3.5, C.T_TOTAL + 3.5):
                ears.append(
                    bd.Cylinder(C.MOUSE_EAR_R, C.MOUSE_EAR_THK).locate(
                        bd.Pos(ex, ey, C.MOUSE_EAR_THK / 2.0)
                    )
                )
        for ex in (-hx + 2.0, hx - 2.0):
            ears.append(
                bd.Cylinder(5.0, C.MOUSE_EAR_THK).locate(
                    bd.Pos(ex, C.T_TOTAL / 2.0, C.MOUSE_EAR_THK / 2.0)
                )
            )
        body = body.fuse(*ears)

    return body


# ---------------------------------------------------------------------------
# 2. Single-Piece Snap-Fit Back Cover
# ---------------------------------------------------------------------------
def build_back_cover(add_print_aids: bool = False) -> bd.Part:
    rx = C.POCKET_W / 2.0 + C.COVER_STEP
    rz_bot = C.BOTTOM_SOLID_H - C.COVER_STEP
    rz_top_inner = 91.40

    cx_half = rx - C.COVER_FIT_GAP           # 161.75
    cz_bot = rz_bot + C.COVER_FIT_GAP        # 4.85
    cz_top = rz_top_inner - C.COVER_FIT_GAP  # 91.15
    y0 = C.Y_COVER_INNER                     # 10.80
    y1 = C.T_TOTAL                           # 13.40

    parts_add: list[bd.Part] = []
    parts_cut: list[bd.Part] = []

    # 1) Main plate (Y = 10.8 .. 13.4)
    parts_add.append(box_xyz(-cx_half, cx_half, y0, y1, cz_bot, cz_top))

    # 2) Top & Bottom Snap Detent Bumps (Y-Z ramped wedges for smooth snap-in/out)
    for cx in (-115.0, -40.0, 40.0, 115.0):
        top_yz = [
            (11.45, cz_top - 0.1),
            (12.55, cz_top - 0.1),
            (12.15, cz_top + 0.65),
            (11.85, cz_top + 0.65),
        ]
        parts_add.append(prism_yz_extrude_x(top_yz, cx - 4.2, cx + 4.2))
        bot_yz = [
            (11.45, cz_bot + 0.1),
            (12.55, cz_bot + 0.1),
            (12.15, cz_bot - 0.65),
            (11.85, cz_bot - 0.65),
        ]
        parts_add.append(prism_yz_extrude_x(bot_yz, cx - 4.2, cx + 4.2))

    # 3) Left & Right XY-plane Side Latch Teeth (outward +-0.85 mm at Z_CENTER)
    for sx in (-1.0, 1.0):
        x_base = sx * cx_half
        x_tip = sx * (cx_half + 0.85)
        tooth_pts = [
            (x_base - sx * 0.2, C.Z_CENTER - 4.5),
            (x_tip, C.Z_CENTER - 3.5),
            (x_tip, C.Z_CENTER + 4.5),
            (x_base - sx * 0.2, C.Z_CENTER + 5.5),
        ]
        parts_add.append(prism_xz_extrude_y(tooth_pts, 11.45, 12.45))

    # 4) Narrow Vertical FPC Support Ribs (Y = 7.1 .. 10.8, 45-deg self-supporting bottom ramps)
    rib_y0 = C.Y_FPC_BACK + 0.10  # 7.10 mm
    rib_w = 1.60
    for rx_pos in (-152.0, -134.0, -118.0, -90.0, -74.0, -58.0, -42.0, 42.0, 58.0, 74.0, 90.0, 118.0, 134.0, 152.0):
        z_start = 8.5 if abs(rx_pos) >= 150.0 else 22.0
        ramp_h = y0 - rib_y0
        rib_yz = [
            (y0 + 0.1, z_start - ramp_h),
            (y0 + 0.1, 84.5),
            (rib_y0, 84.5),
            (rib_y0, z_start),
        ]
        parts_add.append(prism_yz_extrude_x(rib_yz, rx_pos - rib_w / 2.0, rx_pos + rib_w / 2.0))

    for rx_pos in (-18.0, 18.0):
        ramp_h = y0 - rib_y0
        rib_yz = [
            (y0 + 0.1, 48.0 - ramp_h),
            (y0 + 0.1, 84.5),
            (rib_y0, 84.5),
            (rib_y0, 48.0),
        ]
        parts_add.append(prism_yz_extrude_x(rib_yz, rx_pos - rib_w / 2.0, rx_pos + rib_w / 2.0))

    # 5) Keyhole Screw-Head Protective Pocket behind Keyholes (hollow Y = 8.05 .. 10.8, bridge at Y = 7.25 .. 8.05)
    for kx in (-C.KEYHOLE_X, C.KEYHOLE_X):
        # 0.8mm front protective shield at Y = 7.25 .. 8.05
        parts_add.append(box_xyz(kx - 8.2, kx + 8.2, 7.25, 8.05, 59.0, 78.5))
        # 45-deg self-supporting bottom shelf connecting shield to cover plate (Y = 7.25 .. 10.8)
        shelf_yz = [
            (y0 + 0.1, 55.4),
            (y0 + 0.1, 59.0),
            (7.25, 59.0),
        ]
        parts_add.append(prism_yz_extrude_x(shelf_yz, kx - 8.2, kx + 8.2))
        # Left/Right side walls sealing the screw-head pocket
        for sx in (-1.0, 1.0):
            cx_wall = kx + sx * 7.6
            parts_add.append(box_xyz(cx_wall - 0.6, cx_wall + 0.6, 7.25, y0 + 0.1, 59.0, 78.5))

    # 6) Controller Backpack Dovetail Rails on Rear Face (Y = 13.4 .. 16.6)
    for sx in (-1.0, 1.0):
        rx_c = sx * C.DOCK_RAIL_X_OFFSET
        hw_base = C.DOCK_RAIL_W / 2.0
        hw_top = hw_base + (C.DOCK_RAIL_DEPTH * 0.45)
        rail_xy = [
            (rx_c - hw_base, y1 - 0.1),
            (rx_c + hw_base, y1 - 0.1),
            (rx_c + hw_top, y1 + C.DOCK_RAIL_DEPTH),
            (rx_c - hw_top, y1 + C.DOCK_RAIL_DEPTH),
        ]
        rail_solid = prism_xy_extrude_z(rail_xy, C.DOCK_RAIL_Z_MIN - C.DOCK_RAIL_DEPTH, C.DOCK_RAIL_Z_MAX)
        ramp_cut = prism_yz_extrude_x(
            [
                (y1 - 0.1, C.DOCK_RAIL_Z_MIN - C.DOCK_RAIL_DEPTH - 0.5),
                (y1 + C.DOCK_RAIL_DEPTH + 0.5, C.DOCK_RAIL_Z_MIN - C.DOCK_RAIL_DEPTH - 0.5),
                (y1 + C.DOCK_RAIL_DEPTH + 0.5, C.DOCK_RAIL_Z_MIN),
                (y1 - 0.1, C.DOCK_RAIL_Z_MIN - C.DOCK_RAIL_DEPTH),
            ],
            rx_c - hw_top - 0.5,
            rx_c + hw_top + 0.5,
        )
        parts_add.append(rail_solid.cut(ramp_cut))

    # Dual bottom snap detents for Backpack Dock (X = +-14 mm, clear of center wire groove!)
    detent_yz = [
        (y1 - 0.1, 7.2),
        (y1 + 0.85, 8.2),
        (y1 + 0.85, 9.2),
        (y1 - 0.1, 10.2),
    ]
    for dx in (-14.0, 14.0):
        parts_add.append(prism_yz_extrude_x(detent_yz, dx - 3.5, dx + 3.5))

    cover = parts_add[0].fuse(*parts_add[1:])

    # 7) XY-Plane Flexible Beam Slots for Side Snap Latches
    for sx in (-1.0, 1.0):
        slot_x_c = sx * (cx_half - 1.2 - 0.8)
        parts_cut.append(diamond_slot_xz(slot_x_c, 30.6, 62.6, 1.60, y0 - 0.5, y1 + 0.5))

    # 8) Symmetric Teardrop Keyholes (through BackCover plate only)
    for kx in (-C.KEYHOLE_X, C.KEYHOLE_X):
        r = C.KEYHOLE_ENTRY_R
        hw = C.KEYHOLE_SLOT_W / 2.0
        z_shaft_top = C.KEYHOLE_Z + C.KEYHOLE_SLOT_L
        with bd.BuildPart() as kh_bp:
            with bd.BuildSketch(xz_plane(y0 - 0.5)):
                with bd.Locations((kx, C.KEYHOLE_Z)):
                    bd.Circle(r)
                with bd.BuildLine():
                    bd.Polyline(
                        (kx - hw, C.KEYHOLE_Z),
                        (kx + hw, C.KEYHOLE_Z),
                        (kx + hw, z_shaft_top),
                        (kx, z_shaft_top + hw),
                        (kx - hw, z_shaft_top),
                        close=True,
                    )
                bd.make_face()
            bd.extrude(amount=-(C.BACK_COVER_THK + 1.0))
        parts_cut.append(kh_bp.part)

    # 9) Vertical Diamond-Ended Cooling Louver Slots
    for cx in (-143.0, -126.0, -82.0, -66.0, -50.0, 50.0, 66.0, 82.0, 126.0, 143.0):
        parts_cut.append(diamond_slot_xz(cx, 8.5, 20.5, 3.2, y0 - 0.5, y1 + 0.5))
        parts_cut.append(diamond_slot_xz(cx, 24.5, 84.5, 3.2, y0 - 0.5, y1 + 0.5))

    for cx in (-32.0, -10.0, 10.0, 32.0):
        parts_cut.append(diamond_slot_xz(cx, 56.0, 84.5, 3.2, y0 - 0.5, y1 + 0.5))

    # 10) Wire Exit Port inside Backpack Dock (X=0, Z=18, 45-deg gable)
    hw_w = C.WIRE_EXIT_W / 2.0
    z_wb = C.WIRE_EXIT_Z - C.WIRE_EXIT_H / 2.0
    z_wt = C.WIRE_EXIT_Z + C.WIRE_EXIT_H / 2.0
    wire_pts = [
        (-hw_w, z_wb),
        (hw_w, z_wb),
        (hw_w, z_wt),
        (0.0, z_wt + hw_w),
        (-hw_w, z_wt),
    ]
    parts_cut.append(prism_xz_extrude_y(wire_pts, y0 - 0.5, y1 + 0.5))

    # Recessed bottom wire escape groove (for optional wall mount without backpack)
    parts_cut.append(box_xyz(-3.2, 3.2, y1 - 1.2, y1 + 0.5, cz_bot - 0.5, 15.0))

    cover = cover.cut(*parts_cut)

    # 11) Integrated Breakaway Stabilizer Feet + Mouse Ears (for P1P upright printing)
    if add_print_aids:
        aids: list[bd.Part] = []
        y_mid = (y0 + y1) / 2.0
        for fx in (-150.0, -80.0, 0.0, 80.0, 150.0):
            aids.append(
                box_xyz(
                    fx - C.STAB_FOOT_WID / 2.0,
                    fx + C.STAB_FOOT_WID / 2.0,
                    y_mid - C.STAB_FOOT_LEN / 2.0,
                    y_mid + C.STAB_FOOT_LEN / 2.0,
                    cz_bot,
                    cz_bot + 1.2,
                )
            )
            for sy in (-1.0, 1.0):
                y_face = y1 if sy > 0 else y0
                y_outer = y_mid + sy * (C.STAB_FOOT_LEN / 2.0 - 0.5)
                y_neck = y_face + sy * 0.45
                gusset = [
                    (y_outer, cz_bot + 1.2),
                    (y_face, cz_bot + 1.2),
                    (y_face, cz_bot + 7.5),
                    (y_neck, cz_bot + 7.5),
                ]
                aids.append(prism_yz_extrude_x(gusset, fx - 1.1, fx + 1.1))
                aids.append(
                    box_xyz(
                        fx - 0.8,
                        fx + 0.8,
                        min(y_face, y_neck) - 0.1,
                        max(y_face, y_neck) + 0.1,
                        cz_bot,
                        cz_bot + 6.5,
                    )
                )
        for ex in (-cx_half - 1.0, cx_half + 1.0):
            aids.append(
                bd.Cylinder(5.0, C.MOUSE_EAR_THK).locate(
                    bd.Pos(ex, y_mid, cz_bot + C.MOUSE_EAR_THK / 2.0)
                )
            )
        cover = cover.fuse(*aids)

    return cover


# ---------------------------------------------------------------------------
# 3. Clip-On Starter Controller "Backpack" Box + Snap Lid
# ---------------------------------------------------------------------------
def build_backpack_body() -> bd.Part:
    bx = C.BP_OUT_W / 2.0          # 36.0
    y_front = C.T_TOTAL            # 13.4
    y_back = y_front + C.BP_OUT_D  # 31.9
    z_bot = 0.0
    z_top = C.BP_OUT_H             # 50.0
    wall = C.BP_WALL               # 2.2
    front_wall = 4.6

    body = box_xyz(-bx, bx, y_front, y_back, z_bot, z_top)

    in_x = bx - wall
    in_z_bot = wall
    in_z_top = z_top - wall
    cuts: list[bd.Part] = [
        box_xyz(-in_x, in_x, y_front + front_wall, y_back + 0.5, in_z_bot, in_z_top)
    ]

    # Female dovetail slide sockets on front (-Y) face (open at bottom so slides DOWN)
    for sx in (-1.0, 1.0):
        rx_c = sx * C.DOCK_RAIL_X_OFFSET
        hw_base = C.DOCK_RAIL_W / 2.0 + C.BP_RAIL_TOL
        hw_top = hw_base + (C.DOCK_RAIL_DEPTH * 0.45)
        sock_xy = [
            (rx_c - hw_base, y_front - 0.5),
            (rx_c + hw_base, y_front - 0.5),
            (rx_c + hw_top, y_front + C.DOCK_RAIL_DEPTH + C.BP_RAIL_TOL),
            (rx_c - hw_top, y_front + C.DOCK_RAIL_DEPTH + C.BP_RAIL_TOL),
        ]
        cuts.append(prism_xy_extrude_z(sock_xy, -0.5, C.DOCK_RAIL_Z_MAX + 0.5))

    # Dual bottom detent catch recesses at X = +-14 mm, Z = 8.5 mm
    for dx in (-14.0, 14.0):
        cuts.append(box_xyz(dx - 3.8, dx + 3.8, y_front - 0.5, y_front + 1.05, 7.6, 9.6))

    # Wire pass-through window aligning with BackCover wire port
    cuts.append(box_xyz(-8.0, 8.0, y_front - 0.5, y_front + front_wall + 0.5, 13.5, 25.5))

    # USB-C / Power U-notch on right wall opening cleanly to rear lid edge (zero bridging!)
    cuts.append(box_xyz(in_x - 0.5, bx + 0.5, 22.0, y_back + 0.5, 6.0, 16.0))

    # Side cooling slots opening cleanly to rear lid edge (zero bridging!)
    for z_v in (24.0, 32.0, 40.0):
        cuts.append(box_xyz(-bx - 0.5, bx + 0.5, 23.0, y_back + 0.5, z_v - 1.4, z_v + 1.4))

    # Rear snap-lid detent pockets inside top & bottom walls
    for cx in (-18.0, 18.0):
        cuts.append(box_xyz(cx - 4.5, cx + 4.5, y_back - 3.0, y_back - 1.6, in_z_top - 0.2, in_z_top + 0.8))
        cuts.append(box_xyz(cx - 4.5, cx + 4.5, y_back - 3.0, y_back - 1.6, in_z_bot - 0.8, in_z_bot + 0.2))

    body = body.cut(*cuts)
    return body


def build_backpack_lid() -> bd.Part:
    bx = C.BP_OUT_W / 2.0
    wall = C.BP_WALL
    y_back = C.T_TOTAL + C.BP_OUT_D  # 31.9
    in_x = bx - wall - 0.25
    in_z_bot = wall + 0.25
    in_z_top = C.BP_OUT_H - wall - 0.25

    lid = box_xyz(-in_x, in_x, y_back - 3.4, y_back, in_z_bot, in_z_top)
    for cx in (-18.0, 18.0):
        lid = lid.fuse(box_xyz(cx - 4.0, cx + 4.0, y_back - 2.8, y_back - 1.8, in_z_top - 0.1, in_z_top + 0.65))
        lid = lid.fuse(box_xyz(cx - 4.0, cx + 4.0, y_back - 2.8, y_back - 1.8, in_z_bot - 0.65, in_z_bot + 0.1))

    for cx in (-20.0, -10.0, 0.0, 10.0, 20.0):
        lid = lid.cut(box_xyz(cx - 1.5, cx + 1.5, y_back - 4.0, y_back + 0.5, 10.0, 40.0))

    return lid


# ---------------------------------------------------------------------------
# Mesh Validation & Export
# ---------------------------------------------------------------------------
def verify_and_export(part: bd.Part, stl_path: Path, check_p1p_bed: bool = False) -> dict:
    bd.export_stl(part, str(stl_path), tolerance=0.02, angular_tolerance=0.1)
    mesh = trimesh.load(str(stl_path), force="mesh")
    bounds = mesh.bounds
    dims = bounds[1] - bounds[0]
    info = {
        "file": stl_path.name,
        "watertight": bool(mesh.is_watertight),
        "is_volume": bool(mesh.is_volume),
        "faces": int(len(mesh.faces)),
        "min": [round(float(v), 2) for v in bounds[0]],
        "max": [round(float(v), 2) for v in bounds[1]],
        "dims": [round(float(v), 2) for v in dims],
        "volume_cm3": round(float(mesh.volume) / 1000.0, 2),
    }
    if check_p1p_bed:
        eps = 1e-3
        fits_bed = (
            bounds[0][0] >= -eps
            and bounds[1][0] <= C.P1P_BED_SIZE + eps
            and bounds[0][1] >= -eps
            and bounds[1][1] <= C.P1P_BED_SIZE + eps
            and bounds[0][2] >= -eps
            and bounds[1][2] <= C.P1P_BED_SIZE + eps
        )
        verts = mesh.vertices
        in_excl = bool(((verts[:, 0] <= C.P1P_EXCL_X) & (verts[:, 1] <= C.P1P_EXCL_Y)).any())
        info["fits_p1p_256"] = bool(fits_bed)
        info["hits_excl_zone"] = in_excl
    return info


def main() -> None:
    print("Building Front Body (assembled)...")
    front_asm = build_front_body(add_print_aids=False)
    print("Building Front Body (P1P anti-diagonal upright + mouse ears)...")
    front_p1p = orient_p1p_antidiagonal(build_front_body(add_print_aids=True), z_shift=0.0)

    print("Building Back Cover (assembled)...")
    back_asm = build_back_cover(add_print_aids=False)
    print("Building Back Cover (P1P anti-diagonal upright + stabilizer feet)...")
    back_raw_print = build_back_cover(add_print_aids=True)
    back_p1p = orient_p1p_antidiagonal(back_raw_print, z_shift=-back_raw_print.bounding_box().min.Z)

    print("Building Controller Backpack Body & Lid...")
    bp_body_asm = build_backpack_body()
    bp_lid_asm = build_backpack_lid()

    # Backpack Body: rotate +90 around X so front face (-Y) sits on bed Z=0 & open rear (+Y) faces +Z!
    bp_body_flat = bp_body_asm.rotate(bd.Axis.X, 90.0)
    bb_b = bp_body_flat.bounding_box()
    bp_body_flat = bp_body_flat.translate(
        (
            C.P1P_BED_SIZE / 2.0 - (bb_b.min.X + bb_b.max.X) / 2.0,
            C.P1P_BED_SIZE / 2.0 - (bb_b.min.Y + bb_b.max.Y) / 2.0,
            -bb_b.min.Z,
        )
    )

    # Backpack Lid: rotate -90 around X so flat rear face (+Y) sits on bed Z=0 & bumps point +Z!
    bp_lid_flat = bp_lid_asm.rotate(bd.Axis.X, -90.0)
    bb_l = bp_lid_flat.bounding_box()
    bp_lid_flat = bp_lid_flat.translate(
        (
            C.P1P_BED_SIZE / 2.0 - (bb_l.min.X + bb_l.max.X) / 2.0,
            C.P1P_BED_SIZE / 2.0 - (bb_l.min.Y + bb_l.max.Y) / 2.0,
            -bb_l.min.Z,
        )
    )

    # Export STEP files (assembled coordinates)
    bd.export_step(front_asm, str(STEP_DIR / "pixel_clock_front_body.step"))
    bd.export_step(back_asm, str(STEP_DIR / "pixel_clock_back_cover.step"))
    bd.export_step(bp_body_asm, str(STEP_DIR / "pixel_clock_controller_backpack_body.step"))
    bd.export_step(bp_lid_asm, str(STEP_DIR / "pixel_clock_controller_backpack_lid.step"))

    # Export STLs & verify
    results = [
        verify_and_export(front_p1p, STL_DIR / "pixel_clock_front_body_p1p_ready.stl", check_p1p_bed=True),
        verify_and_export(back_p1p, STL_DIR / "pixel_clock_back_cover_p1p_ready.stl", check_p1p_bed=True),
        verify_and_export(bp_body_flat, STL_DIR / "pixel_clock_controller_backpack_body.stl", check_p1p_bed=True),
        verify_and_export(bp_lid_flat, STL_DIR / "pixel_clock_controller_backpack_lid.stl", check_p1p_bed=True),
        verify_and_export(front_asm, STL_DIR / "_ref_assembled_front_body.stl", check_p1p_bed=False),
        verify_and_export(back_asm, STL_DIR / "_ref_assembled_back_cover.stl", check_p1p_bed=False),
        verify_and_export(bp_body_asm, STL_DIR / "_ref_assembled_backpack_body.stl", check_p1p_bed=False),
        verify_and_export(bp_lid_asm, STL_DIR / "_ref_assembled_backpack_lid.stl", check_p1p_bed=False),
    ]

    print("\n=== Export & Mesh Verification Summary ===")
    for r in results:
        print(r)


if __name__ == "__main__":
    main()
