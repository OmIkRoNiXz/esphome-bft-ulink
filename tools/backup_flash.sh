#!/usr/bin/env bash
# Back up the full 16 MB flash of the B-Eba Wi-Fi EVO module before flashing ESPHome.
#
# Reads the flash in 256 KB chunks and retries any chunk that fails. Some
# USB-UART adapters (CH340 on macOS in particular) drop bytes on long reads;
# chunking works around that.
#
# Usage: tools/backup_flash.sh <serial-port> [output-file]
#   e.g. tools/backup_flash.sh /dev/ttyUSB0 bft-stock-backup.bin
#
# The backup contains device-unique credentials (certificate, private key,
# your Wi-Fi settings). Keep it private and never commit or upload it.

set -euo pipefail

PORT="${1:?usage: $0 <serial-port> [output-file]}"
OUT="${2:-bft-stock-backup.bin}"
BAUD=115200
CHUNK=$((0x40000))   # 256 KB
END=$((0x1000000))   # 16 MB

ESPTOOL="$(command -v esptool || command -v esptool.py || true)"
if [[ -z "$ESPTOOL" ]]; then
  echo "esptool not found (pip install esptool)" >&2
  exit 1
fi

TMP="$(mktemp)"
trap 'rm -f "$TMP"' EXIT
: > "$OUT"

for ((addr = 0; addr < END; addr += CHUNK)); do
  hex=$(printf '0x%06x' "$addr")
  until "$ESPTOOL" --port "$PORT" --baud "$BAUD" read_flash "$addr" "$CHUNK" "$TMP" > /dev/null 2>&1; do
    echo "retry $hex"
  done
  cat "$TMP" >> "$OUT"
  echo "ok    $hex"
done

size=$(wc -c < "$OUT" | tr -d ' ')
echo "Done: $OUT ($size bytes)"
if [[ "$size" -ne "$END" ]]; then
  echo "WARNING: expected $END bytes" >&2
  exit 1
fi
