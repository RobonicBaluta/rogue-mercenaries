"""The drone's texture atlas and names, shared by the geometry (drone_geometry.py) and the textures (make_textures.py).

Rects are image-space pixels of the 512 x 512 colour texture: (x0, y0, x1, y1), y down from the top row (the DDS's first
row, which the game samples at v = 0). The normal and mask maps use the same layout at their own size.
"""

TEX = 512

# Paths inside rmDrone.arc (no extension, backslashes, as the archive and the model's 64-byte fields hold them).
FOLDER = "pawn\\wp\\rm\\drone\\model"
MODEL_PATH = FOLDER + "\\drone00"
TEXTURE_PATHS = {"BM": MODEL_PATH + "_BM", "NM": MODEL_PATH + "_NM", "MM": MODEL_PATH + "_MM"}
ARCHIVE_NAME = "rmDrone.arc"

# Base model (the hand grenade), read only from the game's archive.
BASE_ARCHIVE = "uWp06.arc"
BASE_MODEL_PATH = "pawn\\wp\\wp06\\model\\wp0600"

# Duct strip: the full width is once around a duct; its rows are the cross-section's faces, top to bottom of this list.
DUCT = (0, 0, 512, 128)
DUCT_BANDS = {  # band name -> (y0, y1) rows inside the strip
    "bottom": (2, 12),
    "outer": (14, 62),
    "flare": (64, 74),
    "lip": (76, 88),
    "top": (90, 98),
    "inner": (100, 126),
}

FRAME = (0, 128, 256, 256)      # dark gunmetal carbon plate: arms, plates, camera cage, buckle
BATTERY = (256, 128, 512, 256)  # olive drab battery: its two long sides (labels) and the rest
BATTERY_LABEL_R = (262, 134, 376, 176)  # the +x side (10.8 x 3.6 cm at 10 px/cm, 3 px margin)
BATTERY_LABEL_L = (262, 182, 376, 224)  # the -x side
BATTERY_REST = (382, 134, 508, 252)     # ends, bottom and chamfers
PROP = (0, 256, 128, 384)       # blurred spinning propeller disc (a circle in the square)
DECAL = (128, 256, 256, 384)    # the battery's top: olive with a gold chevron and "RM"
STRAP = (256, 256, 320, 384)    # rust webbing strap (x across the strap, y along its loop)
STACK = (320, 256, 448, 320)    # flight-controller stack between the plates
CAMERA = (320, 320, 448, 384)   # black camera housing
DARK = (448, 256, 512, 384)     # black rubber / plastic: antenna tube, lens barrel
MOTOR = (0, 384, 256, 448)      # motor bell side (x once around)
GOLD = (256, 384, 384, 512)     # worn gold metal: rims' accent parts, standoffs, nuts, antenna cap, plug
MOTOR_TOP = (0, 448, 64, 512)   # motor bell top (a circle)
LENS = (64, 448, 128, 512)      # camera lens glass with its gold ring (a circle)
SPARE_A = (128, 448, 256, 512)  # filled with frame texture
SPARE_B = (384, 384, 512, 512)  # filled with dark texture

# Mod palette (Kijuju Heat) and the drone's colours, sRGB 0-255.
PANEL = (28, 18, 11)
ACCENT = (240, 138, 36)
DUST = (233, 193, 112)
RUST = (106, 68, 48)
OLIVE = (84, 88, 50)
GUNMETAL = (46, 40, 35)
