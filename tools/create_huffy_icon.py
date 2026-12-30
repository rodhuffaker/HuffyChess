"""Build the multi-resolution Windows application icon from its master PNG."""

from pathlib import Path

from PIL import Image


ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / "assets" / "branding" / "huffy-icon.png"
OUTPUT = ROOT / "assets" / "branding" / "huffy-chess.ico"
SIZES = (16, 20, 24, 32, 40, 48, 64, 128, 256)


with Image.open(SOURCE) as source:
    icon = source.convert("RGBA")
    icon.save(OUTPUT, format="ICO", sizes=[(size, size) for size in SIZES])

print(OUTPUT)
