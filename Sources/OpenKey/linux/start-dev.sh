#!/bin/bash
# Dev: (DEBUG=1 ./start-dev.sh ghi log phím vào /tmp/ok_engine.log - log chứa mọi phím đã gõ, kể cả mật khẩu) build, tắt engine cũ, chạy engine mới nền (log: /tmp/ok_engine.log) và bật ibus engine openkey.
# Không đụng ~/.local/bin hay autostart. Tắt bằng ./stop-dev.sh.
set -e
cd "$(dirname "$0")"
./build.sh 2>&1 | grep -E "error" || true
./openkey-ibus --selftest
pkill -x openkey-ibus || true
(env ${DEBUG:+OPENKEY_DEBUG=1} setsid ./openkey-ibus 2>/tmp/ok_engine.log >/dev/null &)
sleep 2
pgrep -x openkey-ibus >/dev/null || { echo "Engine không chạy, xem /tmp/ok_engine.log"; exit 1; }
ibus engine openkey
echo "Đang chạy ($(ibus engine)). Log: tail -f /tmp/ok_engine.log. Tắt: ./stop-dev.sh"
