#!/bin/bash
# Draws every screen on your computer using live forecast data.
#   pio run -e sim && tools/preview.sh
# Images land in preview/ (PNG on a Mac, BMP elsewhere).
set -e
cd "$(dirname "$0")/.."
SIM=.pio/build/sim/program
if [ ! -x "$SIM" ]; then
  echo "Build the preview first: pio run -e sim" >&2
  exit 1
fi
mkdir -p preview/data
i=0
for url in $("$SIM" urls); do
  name=$(echo "marine weather tides" | cut -d' ' -f$((i + 1)))
  curl -s --max-time 30 "$url" -o "preview/data/$name.json"
  i=$((i + 1))
done
"$SIM" render preview/data preview
if command -v sips >/dev/null 2>&1; then
  for f in preview/*.bmp; do
    sips -s format png "$f" --out "${f%.bmp}.png" >/dev/null && rm "$f"
  done
fi
echo "Screens written to preview/"
