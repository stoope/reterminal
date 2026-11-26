#!/usr/bin/env bash
# Renders icons/*.svg to greyscale PNGs on white at the sizes the firmware uses.
# Needs macOS (qlmanage) and ESPHome installed (its Python has Pillow).
set -euo pipefail
cd "$(dirname "$0")"

work="$(mktemp -d)"
mkdir -p png

render() {
  local size=$1 name=$2
  mkdir -p "$work/$name-$size"
  qlmanage -t -s "$size" -o "$work/$name-$size" "$name.svg" >/dev/null 2>&1
  mv "$work/$name-$size/$name.svg.png" "png/$name-$size.png"
}

for name in sun moon partly-day partly-night cloud fog drizzle rain snow thunder; do
  for size in 168 80 38; do
    render "$size" "$name"
  done
done
for name in sunrise sunset; do
  render 34 "$name"
done

python="$(head -1 "$(command -v esphome)" | sed 's/^#!//')"
"$python" -I - png <<'EOF'
import pathlib
import sys

from PIL import Image, ImageOps

for path in sorted(pathlib.Path(sys.argv[1]).glob("*.png")):
    image = Image.open(path).convert("RGBA")
    background = Image.new("RGBA", image.size, (255, 255, 255, 255))
    background.alpha_composite(image)
    grey = background.convert("L")
    # The large "Outside now" icons are trimmed to their ink so the firmware
    # can line their right edge up with the text column.
    if path.name.endswith("-168.png"):
        grey = grey.crop(ImageOps.invert(grey).getbbox())
    grey.save(path)
EOF
echo "Rendered $(ls png | wc -l | tr -d ' ') icons into icons/png"
