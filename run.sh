#!/usr/bin/env bash
# Compile and upload dashboardclient, then open the serial monitor.
# Requires arduino-cli on PATH; install it from GitHub:
#   curl -fsSL https://raw.githubusercontent.com/arduino/arduino-cli/master/install.sh | BIN_DIR="$HOME/.local/bin" sh
# or grab a release binary from https://github.com/arduino/arduino-cli/releases
set -euo pipefail

PORT="${PORT:-/dev/ttyUSB0}"
BAUD="${BAUD:-115200}"
FQBN="esp32:esp32:XIAO_ESP32S3"
BOARD_OPTIONS="CDCOnBoot=cdc" # USB CDC On Boot: Disabled -> Serial is UART0 (CH340)
SKETCH_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
BUILD_DIR="$SKETCH_DIR/build"
BUILD_BIN="$BUILD_DIR/dashboardclient.ino.bin"

if ! command -v arduino-cli >/dev/null 2>&1; then
  cat >&2 <<'EOF'
arduino-cli not found. Install it from GitHub:
  curl -fsSL https://raw.githubusercontent.com/arduino/arduino-cli/master/install.sh | BIN_DIR="$HOME/.local/bin" sh
or download a release from https://github.com/arduino/arduino-cli/releases
and make sure it is on PATH.
EOF
  exit 1
fi

# The IDE's serial monitor holds the port exclusively; stop it before uploading.
for pid in $(fuser "$PORT" 2>/dev/null); do
  if [ "$(ps -o comm= -p "$pid")" = "serial-monitor" ]; then
    kill "$pid"
  fi
done
for _ in $(seq 1 20); do
  fuser "$PORT" >/dev/null 2>&1 || break
  sleep 0.1
done
if fuser "$PORT" >/dev/null 2>&1; then
  echo "Port $PORT is busy:" >&2
  fuser -v "$PORT" >&2
  exit 1
fi

# Compile only if there is no build or a sketch source is newer than the binary.
needs_compile=false
if [ ! -f "$BUILD_BIN" ]; then
  needs_compile=true
elif [ -n "$(find "$SKETCH_DIR" -maxdepth 1 -type f \
    \( -name '*.ino' -o -name '*.h' -o -name '*.cpp' -o -name '*.c' \) \
    -newer "$BUILD_BIN" -print -quit)" ]; then
  needs_compile=true
fi

if [ "$needs_compile" = true ]; then
  echo "Compiling..."
  arduino-cli compile --fqbn "$FQBN" --board-options "$BOARD_OPTIONS" \
    --build-path "$BUILD_DIR" "$SKETCH_DIR"
else
  echo "Build is up to date; skipping compile."
fi

arduino-cli upload -p "$PORT" --fqbn "$FQBN" --board-options "$BOARD_OPTIONS" \
  --input-dir "$BUILD_DIR" "$SKETCH_DIR"

exec arduino-cli monitor -p "$PORT" --no-color -c baudrate="$BAUD"
