#!/bin/sh
# Makes platform/3ds/banner.bnr, the picture above the icon in the HOME menu, from icon.png.
# Run it again when the icon changes. Needs python3 with Pillow, and bannertool
# (https://github.com/carstene1ns/3ds-bannertool). Usage: ./make-banner.sh NotoSans-Regular.ttf
set -e
cd "$(dirname "$0")"
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT

python3 - "$1" "$TMP" <<'P'
import sys, wave
from PIL import Image, ImageDraw, ImageFont

font_file, out = sys.argv[1:]
banner = Image.new("RGBA", (256, 128))
icon = Image.open("icon.png").convert("RGBA").resize((72, 72), Image.LANCZOS)
banner.paste(icon, (92, 10), icon)
draw = ImageDraw.Draw(banner)
draw.text((128, 104), "Zalo 3DS", "#14202c", ImageFont.truetype(font_file, 28), "mm",
          stroke_width=3, stroke_fill="white")
banner.save(out + "/banner.png")

# A banner must have a sound. This one is silent.
with wave.open(out + "/silence.wav", "wb") as sound:
    sound.setnchannels(2)
    sound.setsampwidth(2)
    sound.setframerate(22050)
    sound.writeframes(bytes(4 * 2205))
P
"${BANNERTOOL:-bannertool}" makebanner -i "$TMP/banner.png" -a "$TMP/silence.wav" \
    -o platform/3ds/banner.bnr
