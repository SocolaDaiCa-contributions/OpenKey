#!/bin/bash
# Tắt engine dev và quay về bàn phím thường.
ibus engine xkb:us::eng 2>/dev/null || true
pkill -x openkey-ibus || true
pkill -9 -x openkey-ibus 2>/dev/null || true
echo "Đã tắt openkey-ibus."
