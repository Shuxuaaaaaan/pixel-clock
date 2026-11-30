"""
Parametric dimensions & manufacturing tolerances for the 8x32 WS2812 Pixel Clock Enclosure.
Target printer: Bambu Lab P1P (256 x 256 x 256 mm build volume, 0.4 mm nozzle, PLA).

Coordinate convention (Assembled Clock):
  - X: Horizontal width across 32 columns, centered at X = 0.
  - Y: Front-to-back thickness; Y = 0 is the front display face, +Y goes backward.
  - Z: Vertical height across 8 rows; Z = 0 sits flat on the desk / print bed, +Z goes upward.
"""

# ==============================================================================
# 1. LED Matrix Board (8x32 Flexible FPC) Specifications
# ==============================================================================
COLS = 32
ROWS = 8
LED_PITCH = 10.0          # Center-to-center pitch (mm)
LED_BODY_SIZE = 5.08      # 5050 SMD package width/height (mm)
LED_HEIGHT = 1.60         # 5050 SMD height above FPC front surface (mm)
CAP_HEIGHT = 1.00         # Decoupling capacitor height between columns (mm)
FPC_THICK = 0.40          # Flexible PCB thickness (mm)

# Board outer envelope (measured ~321-322 x 81-82 mm; pocket sized for 322.4 x 82.4)
POCKET_W = 322.4          # Inner pocket X width (mm)
POCKET_H = 82.4           # Inner pocket Z height (mm)
CRUSH_RIB_PROTRUSION = 0.40  # Soft centering bumps inside pocket (effective snug 321.6 x 81.6)

# ==============================================================================
# 2. Front Housing & Anti-Crosstalk Grid
# ==============================================================================
DIFFUSER_THK = 0.60       # Front diffuser thickness (0.6mm = 2 perimeters in Arachne)
GRID_DEPTH = 4.60         # Grid rib depth from diffuser inner face (Y = 0.6 .. 5.2)
FRONT_CLEARANCE = 1.40    # Air clearance behind grid to FPC front (Y = 5.2 .. 6.6)
                          # Clears 1.6mm LED (top at Y=5.0) & 1.0mm caps (Y=5.6..6.6)!
GRID_WALL_THK = 1.40      # Internal grid rib thickness (cell opening = 8.6 x 8.6 mm)

# Computed Y landmarks
Y_DIFFUSER_END = DIFFUSER_THK                       # 0.60
Y_GRID_END = Y_DIFFUSER_END + GRID_DEPTH            # 5.20
Y_FPC_FRONT = Y_GRID_END + FRONT_CLEARANCE          # 6.60
Y_FPC_BACK = Y_FPC_FRONT + FPC_THICK                # 7.00

# Rear cooling air plenum & backplate
REAR_PLENUM = 3.80        # Open convection air gap + wire routing behind FPC (Y = 7.0 .. 10.8)
Y_COVER_INNER = Y_FPC_BACK + REAR_PLENUM            # 10.80
BACK_COVER_THK = 2.60     # Flush snap-fit back cover thickness (Y = 10.8 .. 13.4)
T_TOTAL = Y_COVER_INNER + BACK_COVER_THK            # 13.40 mm ultra-thin total enclosure!

# Outer housing dimensions (symmetrical front bezel around 320 x 80 grid)
SIDE_WALL_THK = 3.60      # Side outer wall outside FPC pocket -> L_OUT = 322.4 + 7.2 = 329.6
L_OUT = POCKET_W + 2.0 * SIDE_WALL_THK              # 329.60 mm
BOTTOM_SOLID_H = 5.40     # Solid bottom wall below FPC pocket
TOP_SOLID_H = 5.40        # Solid top wall above FPC pocket
H_OUT = BOTTOM_SOLID_H + POCKET_H + TOP_SOLID_H     # 93.20 mm
Z_CENTER = H_OUT / 2.0                              # 46.60 mm

# Active pixel window boundary
GRID_WIN_X_HALF = (COLS - 1) * LED_PITCH / 2.0 + (LED_PITCH - GRID_WALL_THK) / 2.0  # 159.30 mm
GRID_WIN_Z_HALF = (ROWS - 1) * LED_PITCH / 2.0 + (LED_PITCH - GRID_WALL_THK) / 2.0  # 39.30 mm

# ==============================================================================
# 3. Back Cover Mating, Cooling Vents & Keyholes
# ==============================================================================
COVER_FIT_GAP = 0.25      # Radial perimeter clearance for PLA P1P fit
COVER_STEP = 0.80         # Rear rabbet step wider than FPC pocket
COVER_W = POCKET_W + 2.0 * COVER_STEP - 2.0 * COVER_FIT_GAP     # 323.50 mm
COVER_Z_MIN = BOTTOM_SOLID_H - COVER_STEP + COVER_FIT_GAP       # 4.85 mm
COVER_Z_MAX = BOTTOM_SOLID_H + POCKET_H + 3.40 - COVER_FIT_GAP  # 90.95 mm (tucks under 45-deg roof)

# Keyhole wall mounts (2x symmetric, outside backpack dock)
KEYHOLE_X = 104.0         # Center X (+-104 mm)
KEYHOLE_Z = 66.0          # Center of lower entry circle
KEYHOLE_ENTRY_R = 4.25    # 8.5 mm entry diameter
KEYHOLE_SLOT_W = 4.50     # Vertical shaft width
KEYHOLE_SLOT_L = 7.50     # Upward slide length

# ==============================================================================
# 4. Wire Exit & Controller "Backpack" Dock (小书包卡扣接口)
# ==============================================================================
WIRE_EXIT_W = 14.0        # Width of rear wire port
WIRE_EXIT_H = 8.0         # Height of wire port (before 45-deg gable peak)
WIRE_EXIT_Z = 18.0        # Centered at X = 0, Z = 18 mm (inside backpack footprint)

DOCK_RAIL_X_OFFSET = 27.0 # Left/right outer dovetail rail centers at X = +-27 mm
DOCK_RAIL_W = 5.0         # Base width of dovetail rail
DOCK_RAIL_DEPTH = 3.2     # Protrusion behind back cover (+Y)
DOCK_RAIL_Z_MIN = 11.0
DOCK_RAIL_Z_MAX = 43.0

# Starter Controller Backpack Box (slides down onto back cover dock, sits flush at Z=0!)
BP_OUT_W = 72.0           # Width (X)
BP_OUT_H = 50.0           # Height (Z = 0 .. 50 when seated!)
BP_OUT_D = 18.5           # Depth (+Y behind back cover)
BP_WALL = 2.2             # Shell wall thickness
BP_RAIL_TOL = 0.25        # Sliding dovetail clearance

# ==============================================================================
# 5. Bambu Lab P1P Build Volume & Anti-Diagonal Print Aids
# ==============================================================================
P1P_BED_SIZE = 256.0
P1P_EXCL_X = 18.0         # Front-left filament cutter exclusion X
P1P_EXCL_Y = 28.0         # Front-left filament cutter exclusion Y
MOUSE_EAR_R = 8.0         # Tear-off corner brim disc radius
MOUSE_EAR_THK = 0.40      # 2 layers at 0.2mm (or 2-3 layers at 0.16mm)
STAB_FOOT_LEN = 16.0      # Stabilizer foot Y span for thin back cover upright print
STAB_FOOT_WID = 8.0       # Stabilizer foot X span
STAB_FOOT_H = 1.6         # Height of foot pad
