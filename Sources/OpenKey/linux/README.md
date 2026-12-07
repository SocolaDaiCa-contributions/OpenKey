# OpenKey for Linux (IBus engine)

Gõ tiếng Việt không bị gạch chân: engine không dùng preedit, chỉ gửi BackSpace (XTest) rồi `commit_text`.
Hiện hỗ trợ X11 + IBus, Telex + Unicode, đã kiểm thử trên VSCode (Ubuntu 22.04). Wayland, macro, UI cài đặt: chưa có.

```bash
./build.sh                       # cần libibus-1.0-dev, libglib2.0-dev (hoặc SYSROOT=<dpkg -x các .deb>)
./openkey-ibus --selftest        # kiểm tra nhanh engine
./install.sh                     # cài vào ~/.local/bin + autostart, chạy engine
ibus engine openkey              # bật; quay lại: ibus engine xkb:us::eng
```
Debug: `OPENKEY_DEBUG=1`. Thử chế độ gõ ký tự bằng XTest (chậm hơn trên VSCode): `OPENKEY_MODE=xtest`.

## Chạy chế độ dev (không cài)

```bash
./start-dev.sh    # build + selftest + chạy engine nền + bật openkey (log: /tmp/ok_engine.log)
./stop-dev.sh     # tắt engine, quay về xkb:us
```

Cần `sudo apt install libibus-1.0-dev libglib2.0-dev libx11-dev libxtst-dev`. Sửa code xong chỉ cần chạy lại `./start-dev.sh`.

## Tắt engine khi test (nếu gõ bị kẹt / lỗi)

Thử theo thứ tự, từ nhẹ đến mạnh:

```bash
ibus engine xkb:us::eng          # 1. quay về bàn phím thường (engine vẫn chạy, không xử lý phím)
pkill -x openkey-ibus            # 2. tắt tiến trình engine (ibus tự trả về bộ gõ mặc định)
pkill -9 -x openkey-ibus         # 3. nếu vẫn treo
ibus restart                     # 4. khởi động lại cả ibus-daemon nếu gõ vẫn lỗi
```

Tắt hẳn, không tự chạy lại sau khi đăng nhập: `rm ~/.config/autostart/openkey-ibus.desktop`.
Bật lại: `./install.sh && ibus engine openkey`.

Nếu không gõ được lệnh (bàn phím đang kẹt): chuyển sang TTY bằng `Ctrl+Alt+F3`, đăng nhập rồi chạy `pkill -9 -x openkey-ibus`; quay lại giao diện bằng `Ctrl+Alt+F2`.
Lưu ý: GNOME tự đặt lại bộ gõ về `xkb:us` sau khi engine bị tắt, nên sau khi test cần chạy lại `ibus engine openkey`.
