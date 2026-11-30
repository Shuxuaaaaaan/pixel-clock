"""
Multi-angle 3D preview & engineering verification renderer for the 8x32 Pixel Clock.
Reads the actual exported STLs from hardware/stl/ and generates:
  1. hardware/renders/01_assembled_multi_angle.png   (Front, Rear, Exploded, Side-Profile)
  2. hardware/renders/02_cross_section_details.png   (True STL Y-Z & X-Y geometric sections)
  3. hardware/renders/03_p1p_bed_layout.png          (Bambu P1P 256x256x256 bed placement check)
  4. hardware/renders/04_key_details_closeup.png     (Internal grid, ribs, snaps & print aids)
"""

from __future__ import annotations

from pathlib import Path
import sys

import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
import matplotlib.patches as patches
from matplotlib.collections import LineCollection
import numpy as np
from PIL import Image
import pyvista as pv
import trimesh

CAD_DIR = Path(__file__).resolve().parent
HW_DIR = CAD_DIR.parent
STL_DIR = HW_DIR / "stl"
RENDER_DIR = HW_DIR / "renders"
RENDER_DIR.mkdir(parents=True, exist_ok=True)

sys.path.insert(0, str(CAD_DIR))
import config as C  # noqa: E402

pv.OFF_SCREEN = True

plt.rcParams["font.sans-serif"] = ["Microsoft YaHei", "SimHei", "DejaVu Sans"]
plt.rcParams["axes.unicode_minus"] = False

# Simple 8x32 demo pixel art ("12:34") for translucent diffuser visualization
FONT_3X5 = {
    "1": ["010", "110", "010", "010", "111"],
    "2": ["111", "001", "111", "100", "111"],
    "3": ["111", "001", "111", "001", "111"],
    "4": ["101", "101", "111", "001", "001"],
    ":": ["0", "1", "0", "1", "0"],
}


def build_virtual_fpc_mesh() -> pv.PolyData:
    fpc = pv.Cube(
        center=(0.0, (C.Y_FPC_FRONT + C.Y_FPC_BACK) / 2.0, C.Z_CENTER),
        x_length=321.5,
        y_length=C.FPC_THICK,
        z_length=81.5,
    )
    blocks = [fpc]
    for i in range(C.COLS):
        cx = (i - (C.COLS - 1) / 2.0) * C.LED_PITCH
        for j in range(C.ROWS):
            cz = C.Z_CENTER + (j - (C.ROWS - 1) / 2.0) * C.LED_PITCH
            blocks.append(
                pv.Cube(
                    center=(cx, C.Y_FPC_FRONT - C.LED_HEIGHT / 2.0, cz),
                    x_length=C.LED_BODY_SIZE,
                    y_length=C.LED_HEIGHT,
                    z_length=C.LED_BODY_SIZE,
                )
            )
    return pv.MultiBlock(blocks).combine().extract_surface(algorithm="dataset_surface")


def build_lit_pixel_mask() -> set[tuple[int, int]]:
    lit: set[tuple[int, int]] = set()
    # Place "12:34" starting at col 7, rows 1..5 (top-to-bottom row 6 down to 2)
    tokens = [("1", 6), ("2", 10), (":", 15), ("3", 18), ("4", 22)]
    for ch, c0 in tokens:
        pat = FONT_3X5[ch]
        for r_idx, row_str in enumerate(pat):
            z_row = 6 - r_idx
            for c_idx, val in enumerate(row_str):
                if val == "1":
                    lit.add((c0 + c_idx, z_row))
    return lit


def render_pv_panel(
    meshes: list[tuple[pv.DataSet, str, float]],
    camera_pos: tuple[tuple[float, float, float], tuple[float, float, float], tuple[float, float, float]],
    title: str,
    window_size: tuple[int, int] = (1400, 950),
    show_clock_glow: bool = False,
) -> np.ndarray:
    pl = pv.Plotter(off_screen=True, window_size=window_size)
    pl.set_background("#F5F7FA", top="#E6ECF2")
    pl.enable_anti_aliasing("msaa")
    pl.enable_ssao(radius=10, bias=0.2)

    for ds, color, opacity in meshes:
        pl.add_mesh(
            ds,
            color=color,
            opacity=opacity,
            smooth_shading=False,
            specular=0.16,
            specular_power=25,
            diffuse=0.84,
            ambient=0.26,
        )

    if show_clock_glow:
        lit = build_lit_pixel_mask()
        for i in range(C.COLS):
            cx = (i - (C.COLS - 1) / 2.0) * C.LED_PITCH
            for j in range(C.ROWS):
                cz = C.Z_CENTER + (j - (C.ROWS - 1) / 2.0) * C.LED_PITCH
                if (i, j) in lit:
                    px_box = pv.Cube(center=(cx, 1.2, cz), x_length=8.2, y_length=1.0, z_length=8.2)
                    pl.add_mesh(px_box, color="#FF9F1C", opacity=0.95)
                else:
                    # Subtle cell shadow hint behind diffuser
                    px_box = pv.Cube(center=(cx, 1.2, cz), x_length=8.2, y_length=0.8, z_length=8.2)
                    pl.add_mesh(px_box, color="#CBD5E1", opacity=0.28)

    pl.camera_position = camera_pos
    pl.add_text(title, position="upper_left", font_size=13, color="#1F2937", font="arial")
    img = pl.screenshot(return_img=True)
    pl.close()
    return img


def make_grid_collage(images: list[np.ndarray], out_path: Path, ncols: int = 2) -> None:
    h, w, _ = images[0].shape
    nrows = (len(images) + ncols - 1) // ncols
    pad = 16
    canvas = Image.new("RGB", (ncols * w + (ncols + 1) * pad, nrows * h + (nrows + 1) * pad), (235, 240, 245))
    for idx, arr in enumerate(images):
        r, c = divmod(idx, ncols)
        canvas.paste(Image.fromarray(arr), (pad + c * (w + pad), pad + r * (h + pad)))
    canvas.save(out_path)


# ---------------------------------------------------------------------------
# 1. Multi-Angle & Exploded 3D Renders
# ---------------------------------------------------------------------------
def render_multi_angle() -> None:
    front = pv.read(str(STL_DIR / "_ref_assembled_front_body.stl"))
    back = pv.read(str(STL_DIR / "_ref_assembled_back_cover.stl"))
    bp_body = pv.read(str(STL_DIR / "_ref_assembled_backpack_body.stl"))
    bp_lid = pv.read(str(STL_DIR / "_ref_assembled_backpack_lid.stl"))
    fpc = build_virtual_fpc_mesh()

    img1 = render_pv_panel(
        [
            (front, "#F4F5F2", 0.72),
            (back, "#DCE2E8", 1.0),
            (bp_body, "#CBD5E1", 1.0),
            (bp_lid, "#B8C4D0", 1.0),
        ],
        camera_pos=((185.0, -325.0, 135.0), (0.0, 4.0, C.Z_CENTER), (0.0, 0.0, 1.0)),
        title="1. Front 3/4 View (0.6mm Translucent White PLA Diffuser + 8x32 Grid Glow)",
        show_clock_glow=True,
    )

    img2 = render_pv_panel(
        [
            (front, "#F4F4F0", 1.0),
            (back, "#E3E8EE", 1.0),
            (bp_body, "#D2DCE6", 1.0),
            (bp_lid, "#B6C4D2", 1.0),
        ],
        camera_pos=((-210.0, 320.0, 155.0), (0.0, 14.0, C.Z_CENTER), (0.0, 0.0, 1.0)),
        title="2. Rear 3/4 View (Cooling Louvers, Dual Keyholes & Clip-On Backpack)",
    )

    fpc_exp = fpc.translate((0.0, 42.0, 0.0), inplace=False)
    back_exp = back.translate((0.0, 92.0, 0.0), inplace=False)
    bp_body_exp = bp_body.translate((0.0, 142.0, 0.0), inplace=False)
    bp_lid_exp = bp_lid.translate((0.0, 185.0, 0.0), inplace=False)
    img3 = render_pv_panel(
        [
            (front, "#F4F4F0", 0.94),
            (fpc_exp, "#24292F", 1.0),
            (back_exp, "#DCE4EC", 1.0),
            (bp_body_exp, "#C5D2DF", 1.0),
            (bp_lid_exp, "#AEBFCF", 1.0),
        ],
        camera_pos=((290.0, 220.0, 165.0), (0.0, 90.0, C.Z_CENTER), (0.0, 0.0, 1.0)),
        title="3. Exploded Stack (Front Grid -> 8x32 FPC -> Back Cover -> Backpack + Lid)",
    )

    img4 = render_pv_panel(
        [
            (front, "#F4F4F0", 1.0),
            (back, "#DCE2E8", 1.0),
            (bp_body, "#CBD5E1", 1.0),
            (bp_lid, "#B8C4D0", 1.0),
        ],
        camera_pos=((255.0, 130.0, 125.0), (15.0, 15.0, C.Z_CENTER), (0.0, 0.0, 1.0)),
        title="4. Side Profile (13.4mm Body + Flush L-Foot Backpack + Top Chimney Vents)",
    )

    make_grid_collage([img1, img2, img3, img4], RENDER_DIR / "01_assembled_multi_angle.png", ncols=2)


# ---------------------------------------------------------------------------
# 2. True STL Cross-Sections (Y-Z and X-Y)
# ---------------------------------------------------------------------------
def slice_2d_segments(
    mesh: trimesh.Trimesh,
    normal: tuple[float, float, float],
    origin: tuple[float, float, float],
    axis_u: int,
    axis_v: int,
) -> list[list[tuple[float, float]]]:
    sec = mesh.section(plane_origin=origin, plane_normal=normal)
    if sec is None:
        return []
    segs = []
    for entity in sec.entities:
        pts = sec.vertices[entity.points]
        for k in range(len(pts) - 1):
            segs.append([(pts[k, axis_u], pts[k, axis_v]), (pts[k + 1, axis_u], pts[k + 1, axis_v])])
    return segs


def render_cross_sections() -> None:
    m_front = trimesh.load(str(STL_DIR / "_ref_assembled_front_body.stl"), force="mesh")
    m_back = trimesh.load(str(STL_DIR / "_ref_assembled_back_cover.stl"), force="mesh")
    m_bp = trimesh.load(str(STL_DIR / "_ref_assembled_backpack_body.stl"), force="mesh")
    m_lid = trimesh.load(str(STL_DIR / "_ref_assembled_backpack_lid.stl"), force="mesh")

    fig, axes = plt.subplots(1, 2, figsize=(17, 8.0), dpi=160, gridspec_kw={"width_ratios": [1.0, 1.45]})
    fig.patch.set_facecolor("#F8FAFC")

    # Left Panel: Vertical Y-Z Section at X = 5.0 mm
    ax = axes[0]
    ax.set_facecolor("#FFFFFF")
    for m, col, lw, lbl in [
        (m_front, "#1D4ED8", 1.8, "主壳体+透光面板+防串光格栅"),
        (m_back, "#0F766E", 1.8, "一体卡扣散热后盖"),
        (m_bp, "#B45309", 1.6, "控制盒小书包主体"),
        (m_lid, "#7C3AED", 1.6, "小书包后盖"),
    ]:
        segs = slice_2d_segments(m, (1.0, 0.0, 0.0), (5.0, 0.0, 0.0), axis_u=1, axis_v=2)
        if segs:
            ax.add_collection(LineCollection(segs, colors=col, linewidths=lw, label=lbl))

    ax.add_patch(
        patches.Rectangle((C.Y_FPC_FRONT, 5.6), C.FPC_THICK, 82.0, facecolor="#111827", alpha=0.85, label="8×32 FPC 软板 (0.4mm)")
    )
    for j in range(C.ROWS):
        cz = C.Z_CENTER + (j - 3.5) * C.LED_PITCH
        ax.add_patch(
            patches.Rectangle((C.Y_FPC_FRONT - C.LED_HEIGHT, cz - 2.54), C.LED_HEIGHT, 5.08, facecolor="#F59E0B", edgecolor="#92400E", lw=0.6)
        )

    ax.set_xlim(-6.0, 42.0)
    ax.set_ylim(-5.0, 108.0)
    ax.set_aspect("equal")
    ax.grid(True, linestyle="--", alpha=0.35)
    ax.set_xlabel("厚度方向 Y (mm)  [0=前面板]", fontsize=10)
    ax.set_ylabel("高度方向 Z (mm)  [0=桌面/打印底面]", fontsize=10)
    ax.set_title("A. 垂直剖面 (X=5mm 灯珠中心线)", fontsize=11, fontweight="bold")

    ax.annotate("0.6mm前扩散面板", xy=(0.3, 36.6), xytext=(-5.2, 102.0), fontsize=8.5, arrowprops=dict(arrowstyle="->", color="#374151"))
    ax.annotate("1.4mm 电容/灯珠避让间隙", xy=(5.9, 51.6), xytext=(15.5, 62.0), fontsize=8.5, arrowprops=dict(arrowstyle="->", color="#B45309"))
    ax.annotate("45°自支撑斜顶\n+ 顶部排气口", xy=(9.0, 90.0), xytext=(17.0, 82.0), fontsize=8.5, arrowprops=dict(arrowstyle="->", color="#1D4ED8"))
    ax.annotate("3.8mm 背部对流散热腔\n(局部肋条不压死灯板)", xy=(9.2, 30.0), xytext=(16.0, 32.0), fontsize=8.5, arrowprops=dict(arrowstyle="->", color="#0F766E"))
    ax.annotate("背部出线孔\n直通小书包", xy=(12.2, 18.0), xytext=(20.0, 11.0), fontsize=8.5, arrowprops=dict(arrowstyle="->", color="#B45309"))
    ax.legend(loc="upper right", fontsize=7.8, framealpha=0.95)

    # Right Panel: Horizontal X-Y Section at Z = 46.6 mm
    ax2 = axes[1]
    ax2.set_facecolor("#FFFFFF")
    for m, col, lw in [
        (m_front, "#1D4ED8", 1.8),
        (m_back, "#0F766E", 1.8),
        (m_bp, "#B45309", 1.6),
    ]:
        segs = slice_2d_segments(m, (0.0, 0.0, 1.0), (0.0, 0.0, C.Z_CENTER), axis_u=0, axis_v=1)
        if segs:
            ax2.add_collection(LineCollection(segs, colors=col, linewidths=lw))

    ax2.set_xlim(-175.0, 175.0)
    ax2.set_ylim(-4.0, 36.0)
    ax2.grid(True, linestyle="--", alpha=0.35)
    ax2.set_xlabel("长度方向 X (mm)", fontsize=10)
    ax2.set_ylabel("厚度方向 Y (mm)", fontsize=10)
    ax2.set_title("B. 水平剖面 (Z=46.6mm 中心高度): 格栅 / 侧向水平卡扣 / 燕尾小书包", fontsize=11, fontweight="bold")
    ax2.annotate("XY平面侧向弹性卡扣\n(平行层纹不易断)", xy=(162.0, 12.0), xytext=(100.0, 24.0), fontsize=8.5, arrowprops=dict(arrowstyle="->", color="#0F766E"))
    ax2.annotate("小书包燕尾滑轨接口", xy=(27.0, 15.0), xytext=(55.0, 28.0), fontsize=8.5, arrowprops=dict(arrowstyle="->", color="#B45309"))
    ax2.annotate("8×32 防串光格栅\n(壁厚1.4mm / 窗8.6mm)", xy=(-75.0, 3.0), xytext=(-142.0, 22.0), fontsize=8.5, arrowprops=dict(arrowstyle="->", color="#1D4ED8"))
    ax2.annotate("3.8mm散热腔 + 窄支撑肋\n(留足风道与线材空间)", xy=(-90.0, 9.0), xytext=(-148.0, 29.0), fontsize=8.5, arrowprops=dict(arrowstyle="->", color="#0F766E"))

    plt.tight_layout()
    plt.savefig(RENDER_DIR / "02_cross_section_details.png", dpi=160)
    plt.close(fig)


# ---------------------------------------------------------------------------
# 3. Bambu Lab P1P 256x256x256 Bed Placement Verification (True Mesh Edge Projection)
# ---------------------------------------------------------------------------
def draw_mesh_xy_projection(ax, mesh: trimesh.Trimesh, color: str, alpha: float = 0.25) -> None:
    """Draw projected mesh triangle edges in XY so actual shape/mouse-ears/feet are razor clear."""
    pts = mesh.vertices[mesh.faces][:, :, :2]  # (F, 3, 2)
    # Build edges for faces that are not purely vertical or keep subset of horizontal/all edges
    e0 = pts[:, [0, 1], :]
    e1 = pts[:, [1, 2], :]
    e2 = pts[:, [2, 0], :]
    edges = np.concatenate([e0, e1, e2], axis=0)
    # Deduplicate roughly by sampling if huge, or draw directly (our meshes <= 8000 faces)
    lc = LineCollection(edges, colors=color, linewidths=0.35, alpha=alpha, rasterized=True)
    ax.add_collection(lc)


def plot_bed_plate(ax, stl_items: list[tuple[Path, str, str, tuple[float, float]]], title: str) -> None:
    ax.set_facecolor("#FFFFFF")
    ax.add_patch(patches.Rectangle((0, 0), 256, 256, facecolor="#F8FAFC", edgecolor="#1E293B", linewidth=2.0))
    ax.add_patch(
        patches.Rectangle((0, 0), C.P1P_EXCL_X, C.P1P_EXCL_Y, facecolor="#FEE2E2", edgecolor="#DC2626", hatch="///", linewidth=1.2)
    )

    info_lines = []
    for path, col, name, shift_xy in stl_items:
        m = trimesh.load(str(path), force="mesh").copy()
        if shift_xy != (0.0, 0.0):
            m.apply_translation([shift_xy[0], shift_xy[1], 0.0])
        draw_mesh_xy_projection(ax, m, col, alpha=0.45)
        bb = m.bounds
        dims = bb[1] - bb[0]
        rect = patches.Rectangle((bb[0, 0], bb[0, 1]), dims[0], dims[1], fill=False, edgecolor=col, linestyle="--", linewidth=1.0)
        ax.add_patch(rect)
        info_lines.append(
            f"{name}:\n  X:[{bb[0,0]:.1f}, {bb[1,0]:.1f}]  Y:[{bb[0,1]:.1f}, {bb[1,1]:.1f}]  Z:[{bb[0,2]:.1f}, {bb[1,2]:.1f}]\n  尺寸: {dims[0]:.1f}×{dims[1]:.1f}×{dims[2]:.1f} mm"
        )

    ax.set_xlim(-8, 264)
    ax.set_ylim(-8, 264)
    ax.set_aspect("equal")
    ax.set_xticks([0, 64, 128, 192, 256])
    ax.set_yticks([0, 64, 128, 192, 256])
    ax.grid(True, linestyle=":", alpha=0.5)
    ax.set_xlabel("X (mm)", fontsize=9)
    ax.set_ylabel("Y (mm)", fontsize=9)
    ax.set_title(title, fontsize=10, fontweight="bold")
    ax.text(
        6,
        248,
        "\n".join(info_lines),
        va="top",
        ha="left",
        fontsize=7.8,
        bbox=dict(boxstyle="round,pad=0.35", facecolor="#FFFFFF", edgecolor="#CBD5E1", alpha=0.94),
    )


def render_p1p_bed() -> None:
    fig, axes = plt.subplots(1, 3, figsize=(17.5, 6.2), dpi=160)
    fig.patch.set_facecolor("#F1F5F9")

    plot_bed_plate(
        axes[0],
        [(STL_DIR / "pixel_clock_front_body_p1p_ready.stl", "#2563EB", "前壳体+面板+格栅 (含防翘鼠耳)", (0.0, 0.0))],
        "Plate 1: 主体外壳 (45°副对角线侧立, 零支撑)",
    )
    plot_bed_plate(
        axes[1],
        [(STL_DIR / "pixel_clock_back_cover_p1p_ready.stl", "#0D9488", "散热后盖 (含5组防晃底座)", (0.0, 0.0))],
        "Plate 2: 一体散热后盖 (45°副对角线侧立, 零支撑)",
    )
    plot_bed_plate(
        axes[2],
        [
            (STL_DIR / "pixel_clock_controller_backpack_body.stl", "#D97706", "控制盒主体 (平放)", (-45.0, 0.0)),
            (STL_DIR / "pixel_clock_controller_backpack_lid.stl", "#7C3AED", "控制盒后盖 (平放)", (45.0, 0.0)),
        ],
        "Plate 3: 控制盒小书包 + 盒盖 (同盘平放打印)",
    )

    plt.tight_layout()
    plt.savefig(RENDER_DIR / "03_p1p_bed_layout.png", dpi=160)
    plt.close(fig)


# ---------------------------------------------------------------------------
# 4. Key Engineering Details Close-Up
# ---------------------------------------------------------------------------
def render_closeups() -> None:
    front_asm = pv.read(str(STL_DIR / "_ref_assembled_front_body.stl"))
    back_asm = pv.read(str(STL_DIR / "_ref_assembled_back_cover.stl"))
    front_p1p = pv.read(str(STL_DIR / "pixel_clock_front_body_p1p_ready.stl"))
    back_p1p = pv.read(str(STL_DIR / "pixel_clock_back_cover_p1p_ready.stl"))

    c1 = render_pv_panel(
        [(front_asm, "#F1F5F9", 1.0)],
        camera_pos=((120.0, 95.0, 88.0), (135.0, 5.0, 50.0), (0.0, 0.0, 1.0)),
        title="A. FrontBody Interior (8x32 Grid, 1.4mm Cap Clearance, 45-deg Roof & Side Catch)",
    )

    c2 = render_pv_panel(
        [(back_asm, "#DCE4EC", 1.0)],
        camera_pos=((-85.0, -90.0, 75.0), (-95.0, 10.0, 52.0), (0.0, 0.0, 1.0)),
        title="B. BackCover Inner Face (FPC Ribs, Keyhole Screw Baffle & XY Flex Snap)",
    )

    c3 = render_pv_panel(
        [(back_asm, "#E2E8F0", 1.0)],
        camera_pos=((55.0, 85.0, 48.0), (0.0, 14.0, 26.0), (0.0, 0.0, 1.0)),
        title="C. Backpack Dock (Dovetail Rails, Dual Detents, Wire Exit & Escape Groove)",
    )

    # Show P1P print orientation feet & mouse ears on Plate 1 & Plate 2 side-by-side
    front_vis = front_p1p.translate((-142.0, -142.0, 0.0), inplace=False)
    back_vis = back_p1p.translate((-108.0, -108.0, 0.0), inplace=False)
    c4 = render_pv_panel(
        [(front_vis, "#DBEAFE", 1.0), (back_vis, "#CCFBF1", 1.0)],
        camera_pos=((175.0, -145.0, 48.0), (20.0, -10.0, 10.0), (0.0, 0.0, 1.0)),
        title="D. P1P Upright Print Aids (Mouse Ears & Breakaway Backplate Stabilizer Feet)",
    )

    make_grid_collage([c1, c2, c3, c4], RENDER_DIR / "04_key_details_closeup.png", ncols=2)


def main() -> None:
    print("Rendering 3D multi-angle views...")
    render_multi_angle()
    print("Rendering cross-sections...")
    render_cross_sections()
    print("Rendering P1P bed layout verification...")
    render_p1p_bed()
    print("Rendering key details close-ups...")
    render_closeups()
    print("All renders saved to:", RENDER_DIR)


if __name__ == "__main__":
    main()
