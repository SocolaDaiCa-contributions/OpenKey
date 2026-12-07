#!/usr/bin/python3
# Cửa sổ cài đặt OpenKey (bố cục giống bản Windows). Ghi ~/.config/openkey/config.ini; engine tự nạp lại.
import os, subprocess
import gi
gi.require_version("Gtk", "3.0")
from gi.repository import Gtk

PATH = os.path.join(os.environ.get("XDG_CONFIG_HOME", os.path.expanduser("~/.config")), "openkey", "config.ini")
DEFAULTS = dict(input_type=0, spelling=1, modern=0, restore=1, zfwj=0, quick_telex=0, free_mark=0,
                caps_first=0, language=1, sw_ctrl=1, sw_alt=0, sw_super=0, sw_shift=1)

def load():
    cfg = dict(DEFAULTS)
    try:
        for line in open(PATH):
            k, _, v = line.strip().partition("=")
            if k in cfg and v.lstrip("-").isdigit(): cfg[k] = int(v)
    except OSError:
        pass
    return cfg

def save(cfg):
    os.makedirs(os.path.dirname(PATH), exist_ok=True)
    with open(PATH, "w") as f:
        f.writelines("%s=%d\n" % kv for kv in cfg.items())

class Win(Gtk.Window):
    def __init__(self):
        super().__init__(title="OpenKey - Bộ gõ Tiếng Việt")
        self.set_border_width(10); self.set_resizable(False); self.set_position(Gtk.WindowPosition.CENTER)
        self.cfg = load(); self.building = True
        box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=8); self.add(box)

        ctl = Gtk.Frame(label="Điều khiển"); g = Gtk.Grid(row_spacing=6, column_spacing=10, margin=8); ctl.add(g); box.add(ctl)
        g.attach(Gtk.Label(label="Kiểu gõ:", xalign=0), 0, 0, 1, 1)
        combo = Gtk.ComboBoxText()
        for t in ("Telex", "VNI", "Simple Telex 1", "Simple Telex 2"): combo.append_text(t)
        combo.set_active(self.cfg["input_type"]); combo.connect("changed", lambda c: self.set("input_type", c.get_active()))
        g.attach(combo, 1, 0, 4, 1)
        g.attach(Gtk.Label(label="Bảng mã:", xalign=0), 0, 1, 1, 1)
        code = Gtk.ComboBoxText(); code.append_text("Unicode"); code.set_active(0); g.attach(code, 1, 1, 4, 1)
        g.attach(Gtk.Label(label="Phím chuyển:", xalign=0), 0, 2, 1, 1)
        for i, (k, t) in enumerate((("sw_ctrl", "Ctrl"), ("sw_alt", "Alt"), ("sw_super", "Win"), ("sw_shift", "Shift"))):
            g.attach(self.check(k, t), 1 + i, 2, 1, 1)
        g.attach(Gtk.Label(label="Chế độ gõ:", xalign=0), 0, 3, 1, 1)
        vi = Gtk.RadioButton.new_with_label_from_widget(None, "Tiếng Việt")
        en = Gtk.RadioButton.new_with_label_from_widget(vi, "Tiếng Anh")
        (vi if self.cfg["language"] else en).set_active(True)
        vi.connect("toggled", lambda b: self.set("language", int(b.get_active())))
        g.attach(vi, 1, 3, 2, 1); g.attach(en, 3, 3, 2, 1)

        opt = Gtk.Frame(label="Tùy chọn"); og = Gtk.Grid(row_spacing=6, column_spacing=20, margin=8); opt.add(og); box.add(opt)
        items = (("modern", "Đặt dấu oà, uý (thay vì òa, úy)"), ("spelling", "Kiểm tra chính tả"),
                 ("restore", "Tự khôi phục phím với từ sai"), ("zfwj", 'Cho phép "z w j f" làm phụ âm đầu'),
                 ("quick_telex", "Gõ nhanh (cc→ch, gg→gi, ...)"), ("free_mark", "Bỏ dấu tự do"),
                 ("caps_first", "Viết hoa chữ cái đầu câu"))
        for i, (k, t) in enumerate(items): og.attach(self.check(k, t), i % 2, i // 2, 1, 1)

        bar = Gtk.Box(spacing=8); box.add(bar)
        for label, fn in (("Tắt OpenKey", self.quit_engine), ("Cài đặt gốc", self.reset), ("Đóng", lambda *_: self.destroy())):
            b = Gtk.Button(label=label); b.connect("clicked", fn); bar.pack_start(b, True, True, 0)
        self.connect("destroy", Gtk.main_quit); self.building = False; self.show_all()

    def check(self, key, text):
        c = Gtk.CheckButton(label=text); c.set_active(bool(self.cfg[key]))
        c.connect("toggled", lambda b: self.set(key, int(b.get_active()))); return c

    def set(self, key, val):
        if self.building: return
        self.cfg[key] = val; save(self.cfg)

    def reset(self, *_):
        save(dict(DEFAULTS, language=self.cfg["language"])); self.destroy(); os.execv(__file__, [__file__])

    def quit_engine(self, *_):
        subprocess.call(["pkill", "-x", "openkey-ibus"]); self.destroy()

Win(); Gtk.main()
