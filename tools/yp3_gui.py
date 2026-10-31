#!/usr/bin/env python3
"""YP3 player tool: device status, firmware flashing (through flash.sh) and file sync, in one window.

    python3 tools/yp3_gui.py

Tabs
  Device    live USB status (update mode 301a:2800 / card mode 301a:2801), how to enter update mode,
            one-time USB permission (installs 99-smartlink.rules via pkexec), info and backup.
  Firmware  pick an image (home build, Alarm build, stock, other), rebuild it with sdk/build.py, flash or verify.
            Flashing runs tools/flash.sh unchanged in its safety logic (backup, sector diff, no sector 0, settings
            kept, full readback); the GUI only answers its YES prompt after showing the sector list.
  Sync      card mode: copy a music folder (audio + .lrc lyrics) to the card with rsync, copy the Vault file,
            free space, safe eject (udisksctl).
Settings are kept in ~/.config/yp3-gui.json. Standard library + Tk only."""
import json, os, queue, re, shutil, subprocess, threading, time
import tkinter as tk
from tkinter import ttk, filedialog, messagebox

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)                               # mp3-player/
SDK = os.path.join(ROOT, "sdk")
FLASH = os.path.join(HERE, "flash.sh")
RULES = os.path.join(HERE, "99-smartlink.rules")
RULES_DST = "/etc/udev/rules.d/99-smartlink.rules"
VAULT = os.path.join(HERE, "vault.bin")
CFG = os.path.expanduser("~/.config/yp3-gui.json")
VID, PID_UPDATE, PID_CARD = "301a", "2800", "2801"
AUDIO_EXT = ("mp3", "wav", "flac", "wma", "aac", "m4a", "ogg", "ape", "lrc")

IMAGES = [   # label, image, build.py arguments (None: not buildable)
    ("Home screen + all apps (recommended)", os.path.join(SDK, "build-home", "home_fw.bin"),
     ["apps/home", "--home", "--build-dir", "build-home"]),
    ("Classic: apps inside Alarm", os.path.join(SDK, "build", "toolbox_fw.bin"), ["apps/toolbox"]),
    ("Stock firmware 2.0.40 (restore)", os.path.join(ROOT, "firmware", "stock_yp3_2.0.40.bin"), None),
]


# ------------------------------------------------------------------ device detection (sysfs, no root)

def usb_devices():
    """[(sysfs dir name, product id, dev node)] of Smartlink players."""
    out = []
    base = "/sys/bus/usb/devices"
    for name in os.listdir(base):
        d = os.path.join(base, name)
        try:
            if open(os.path.join(d, "idVendor")).read().strip() != VID: continue
            pid = open(os.path.join(d, "idProduct")).read().strip()
            bus = int(open(os.path.join(d, "busnum")).read()); dev = int(open(os.path.join(d, "devnum")).read())
            out.append((name, pid, f"/dev/bus/usb/{bus:03d}/{dev:03d}"))
        except OSError:
            continue
    return out


def card_partitions(usb_name):
    """Block partitions (e.g. /dev/sdb1, or /dev/sdb without a table) that belong to the USB device."""
    parts = []
    for blk in os.listdir("/sys/block"):
        real = os.path.realpath(os.path.join("/sys/block", blk))
        if f"/{usb_name}/" not in real: continue
        subs = sorted(p for p in os.listdir(real) if p.startswith(blk))
        parts += [f"/dev/{p}" for p in subs] or [f"/dev/{blk}"]
    return parts


def mountpoint(devnode):
    try:
        for line in open("/proc/mounts"):
            f = line.split()
            if f[0] == devnode: return f[1].replace("\\040", " ")
    except OSError:
        pass
    return None


def state():
    """dict: mode ('none' | 'update' | 'card'), access (update mode node writable), part, mount."""
    s = {"mode": "none", "access": False, "part": None, "mount": None}
    for name, pid, node in usb_devices():
        if pid == PID_UPDATE:
            s.update(mode="update", access=os.access(node, os.W_OK))
        elif pid == PID_CARD and s["mode"] == "none":
            s["mode"] = "card"
            for p in card_partitions(name):
                s["part"] = s["part"] or p
                m = mountpoint(p)
                if m: s.update(part=p, mount=m); break
    return s


# ------------------------------------------------------------------ the window

class App:
    def __init__(self, root):
        self.root = root
        root.title("YP3 Player Tool")
        root.geometry("640x620")
        root.minsize(560, 520)
        self.cfg = self.load_cfg()
        self.q = queue.Queue()
        self.busy = False
        self.proc = None
        self.dev = state()
        self.sectors = []

        style = ttk.Style()
        style.configure("Big.TLabel", font=("TkDefaultFont", 14, "bold"))
        style.configure("Accent.TButton", font=("TkDefaultFont", 11, "bold"))

        top = ttk.Frame(root, padding=(12, 10, 12, 4)); top.pack(fill="x")
        self.lamp = tk.Canvas(top, width=22, height=22, highlightthickness=0); self.lamp.pack(side="left")
        self.lamp_dot = self.lamp.create_oval(3, 3, 19, 19, fill="#888", outline="")
        self.status = ttk.Label(top, text="", style="Big.TLabel"); self.status.pack(side="left", padx=8)

        nb = ttk.Notebook(root); nb.pack(fill="both", expand=False, padx=10)
        self.tab_device(nb); self.tab_firmware(nb); self.tab_sync(nb)

        bottom = ttk.Frame(root, padding=(10, 6, 10, 10)); bottom.pack(fill="both", expand=True)
        self.progress = ttk.Progressbar(bottom, mode="determinate"); self.progress.pack(fill="x")
        self.log = tk.Text(bottom, height=10, wrap="word", bg="#10141c", fg="#d6dde8", insertbackground="#fff",
                           font=("TkFixedFont", 9), relief="flat")
        self.log.pack(fill="both", expand=True, pady=(6, 0))
        self.log.tag_configure("err", foreground="#ff7b72"); self.log.tag_configure("ok", foreground="#7ee787")
        self.log.tag_configure("cmd", foreground="#79c0ff")

        self.refresh_device()
        self.root.after(100, self.pump)

    # ---- settings
    def load_cfg(self):
        try: return json.load(open(CFG))
        except (OSError, ValueError): return {}

    def save_cfg(self):
        os.makedirs(os.path.dirname(CFG), exist_ok=True)
        json.dump(self.cfg, open(CFG, "w"), indent=1)

    # ---- tabs
    def tab_device(self, nb):
        f = ttk.Frame(nb, padding=12); nb.add(f, text="Device")
        self.guide = ttk.Label(f, justify="left", wraplength=580); self.guide.pack(anchor="w")
        row = ttk.Frame(f); row.pack(anchor="w", pady=(12, 0))
        self.btn_access = ttk.Button(row, text="Allow USB access (one-time)", command=self.install_rules)
        self.btn_access.pack(side="left")
        self.btn_info = ttk.Button(row, text="Device info", command=lambda: self.run_flash(["info"]))
        self.btn_info.pack(side="left", padx=6)
        self.btn_backup = ttk.Button(row, text="Back up flash", command=lambda: self.run_flash(["backup"]))
        self.btn_backup.pack(side="left")
        ttk.Label(f, text="Backups go to mp3-player/backups/.", foreground="#777").pack(anchor="w", pady=(6, 0))

    def tab_firmware(self, nb):
        f = ttk.Frame(nb, padding=12); nb.add(f, text="Firmware")
        self.img_var = tk.IntVar(value=self.cfg.get("image", 0))
        self.img_info = []
        for i, (label, path, _) in enumerate(IMAGES):
            r = ttk.Frame(f); r.pack(fill="x", anchor="w")
            ttk.Radiobutton(r, text=label, variable=self.img_var, value=i, command=self.img_changed).pack(side="left")
            info = ttk.Label(r, foreground="#777"); info.pack(side="left", padx=8); self.img_info.append(info)
        r = ttk.Frame(f); r.pack(fill="x", anchor="w")
        ttk.Radiobutton(r, text="Other file...", variable=self.img_var, value=len(IMAGES), command=self.pick_other).pack(side="left")
        self.other_label = ttk.Label(r, foreground="#777", text=os.path.basename(self.cfg.get("other", "")))
        self.other_label.pack(side="left", padx=8)
        row = ttk.Frame(f); row.pack(anchor="w", pady=(12, 0))
        self.btn_flash = ttk.Button(row, text="Flash to player", style="Accent.TButton", command=self.flash)
        self.btn_flash.pack(side="left")
        self.btn_verify = ttk.Button(row, text="Verify", command=lambda: self.run_flash(["verify", self.image()]))
        self.btn_verify.pack(side="left", padx=6)
        self.btn_build = ttk.Button(row, text="Rebuild", command=self.build)
        self.btn_build.pack(side="left")
        ttk.Label(f, foreground="#777", wraplength=580, justify="left", text=(
            "Only the 4 KiB sectors that differ are written. The player's settings are kept, the boot sector is "
            "never written, and the whole flash is read back afterwards. A backup is taken first.")).pack(anchor="w", pady=(8, 0))
        self.update_img_info()

    def tab_sync(self, nb):
        f = ttk.Frame(nb, padding=12); nb.add(f, text="Sync files")
        self.card_label = ttk.Label(f, justify="left"); self.card_label.pack(anchor="w")
        r = ttk.Frame(f); r.pack(fill="x", pady=(10, 0))
        ttk.Label(r, text="Music folder on this PC:").pack(side="left")
        self.src_var = tk.StringVar(value=self.cfg.get("music_src", os.path.expanduser("~/Music")))
        ttk.Entry(r, textvariable=self.src_var).pack(side="left", fill="x", expand=True, padx=6)
        ttk.Button(r, text="Browse...", command=self.pick_src).pack(side="left")
        r = ttk.Frame(f); r.pack(fill="x", pady=(6, 0))
        ttk.Label(r, text="Folder on the card:").pack(side="left")
        self.dst_var = tk.StringVar(value=self.cfg.get("music_dst", "MUSIC"))
        ttk.Entry(r, textvariable=self.dst_var, width=16).pack(side="left", padx=6)
        self.del_var = tk.BooleanVar(value=False)
        ttk.Checkbutton(r, text="Also delete songs that are no longer on the PC", variable=self.del_var).pack(side="left", padx=8)
        row = ttk.Frame(f); row.pack(anchor="w", pady=(12, 0))
        self.btn_sync = ttk.Button(row, text="Sync music + lyrics", style="Accent.TButton", command=self.sync_music)
        self.btn_sync.pack(side="left")
        self.btn_vault = ttk.Button(row, text="Copy vault.bin", command=self.copy_vault); self.btn_vault.pack(side="left", padx=6)
        self.btn_open = ttk.Button(row, text="Open card", command=self.open_card); self.btn_open.pack(side="left")
        self.btn_mount = ttk.Button(row, text="Mount", command=self.mount); self.btn_mount.pack(side="left", padx=6)
        self.btn_eject = ttk.Button(row, text="Eject safely", command=self.eject); self.btn_eject.pack(side="left")
        ttk.Label(f, foreground="#777", wraplength=580, justify="left", text=(
            "Lyrics: put Song.lrc next to Song.mp3 in the music folder. The player rescans its library after you "
            "eject and unplug it.")).pack(anchor="w", pady=(8, 0))

    # ---- device status
    def refresh_device(self):
        if not self.busy: self.dev = state()
        d = self.dev
        color, text = {"none": ("#888", "Player not connected"),
                       "update": ("#2ea043", "Update mode: ready to flash"),
                       "card": ("#1f6feb", "Card mode: files")}[d["mode"]]
        if d["mode"] == "update" and not d["access"]: color, text = "#d29922", "Update mode: needs USB access"
        if d["mode"] == "card": text += f" ({d['mount']})" if d["mount"] else " (not mounted)"
        self.lamp.itemconfigure(self.lamp_dot, fill=color); self.status.configure(text=text)
        self.guide.configure(text=(
            "To flash firmware the player must be in UPDATE MODE:\n"
            "  1. Unplug the USB cable and switch the player fully off.\n"
            "  2. Hold the boot key, then plug the USB cable into this PC.\n"
            "  3. The lamp above turns green. Release the key.\n\n"
            "To copy files, plug it in normally (switched on): it shows up as a card reader (blue lamp).\n"
            "After flashing, unplug and switch it on."))
        installed = os.path.exists(RULES_DST)
        self.btn_access.configure(state="disabled" if installed or self.busy else "normal",
                                  text="USB access: allowed" if installed else "Allow USB access (one-time)")
        upd = d["mode"] == "update" and d["access"] and not self.busy
        for b in (self.btn_info, self.btn_backup, self.btn_flash, self.btn_verify):
            b.configure(state="normal" if upd else "disabled")
        self.btn_build.configure(state="disabled" if self.busy or self.img_var.get() >= len(IMAGES) or
                                 not IMAGES[self.img_var.get()][2] else "normal")
        card = d["mode"] == "card" and d["mount"] and not self.busy
        for b in (self.btn_sync, self.btn_vault, self.btn_open, self.btn_eject):
            b.configure(state="normal" if card else "disabled")
        self.btn_mount.configure(state="normal" if d["mode"] == "card" and not d["mount"] and d["part"] and not self.busy else "disabled")
        if d["mode"] == "card" and d["mount"]:
            u = shutil.disk_usage(d["mount"])
            vault = os.path.join(d["mount"], "vault.bin")
            vt = time.strftime("%Y-%m-%d %H:%M", time.localtime(os.path.getmtime(vault))) if os.path.exists(vault) else "none"
            self.card_label.configure(text=f"Card: {d['mount']}   free {u.free / 2**30:.1f} of {u.total / 2**30:.1f} GiB   vault.bin on card: {vt}")
        else:
            self.card_label.configure(text="Plug the player in normally (switched on) to sync files.")
        self.root.after(1000, self.refresh_device)

    # ---- images
    def image(self):
        i = self.img_var.get()
        return IMAGES[i][1] if i < len(IMAGES) else self.cfg.get("other", "")

    def img_changed(self):
        self.cfg["image"] = self.img_var.get(); self.save_cfg()

    def pick_other(self):
        p = filedialog.askopenfilename(title="Firmware image (2 MiB .bin)", initialdir=SDK,
                                       filetypes=[("Firmware", "*.bin"), ("All files", "*")])
        if p:
            self.cfg["other"] = p; self.other_label.configure(text=os.path.basename(p))
        self.img_changed()

    def update_img_info(self):
        for (label, path, _), info in zip(IMAGES, self.img_info):
            info.configure(text=time.strftime("built %Y-%m-%d %H:%M", time.localtime(os.path.getmtime(path)))
                           if os.path.exists(path) else "not built")

    # ---- running commands
    def say(self, text, tag=None):
        self.log.insert("end", text + "\n", tag); self.log.see("end")

    def start(self, argv, cwd=ROOT, on_line=None, on_done=None, stdin=False):
        if self.busy: return
        self.busy = True
        self.progress.configure(value=0)
        self.say("$ " + " ".join(os.path.relpath(a, ROOT) if a.startswith(ROOT) else a for a in argv), "cmd")

        def worker():
            try:
                p = subprocess.Popen(argv, cwd=cwd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                     stdin=subprocess.PIPE if stdin else subprocess.DEVNULL, text=True, bufsize=1)
                self.proc = p
                for line in p.stdout: self.q.put(("line", line.rstrip("\n"), on_line))
                rc = p.wait()
            except OSError as e:
                self.q.put(("line", f"error: {e}", None)); rc = -1
            self.q.put(("done", rc, on_done))
        threading.Thread(target=worker, daemon=True).start()

    def pump(self):
        try:
            while True:
                kind, val, cb = self.q.get_nowait()
                if kind == "line":
                    tag = "err" if re.search(r"error|FAILED|differ", val, re.I) else "ok" if re.search(r"verified|matches|saved|backup:", val) else None
                    self.say(val, tag)
                    if cb: cb(val)
                else:
                    self.busy = False; self.proc = None
                    self.say("done" if val == 0 else f"failed (exit {val})", "ok" if val == 0 else "err")
                    if val == 0: self.progress.configure(value=100)
                    if cb: cb(val)
                    self.update_img_info()
        except queue.Empty:
            pass
        self.root.after(80, self.pump)

    def run_flash(self, args):
        self.start(["bash", FLASH] + args)

    # ---- firmware
    def build(self):
        args = IMAGES[self.img_var.get()][2]
        self.start(["python3", "-I", os.path.join(SDK, "build.py")] + args, cwd=SDK)

    def flash(self):
        img = self.image()
        if not img or not os.path.exists(img):
            messagebox.showerror("Flash", "Pick a firmware image first (or Rebuild it)."); return
        self.sectors = []

        def on_line(line):
            m = re.match(r"\s+(0x[0-9a-f]+)$", line)
            if m: self.sectors.append(m.group(1))
            if line.startswith("writing ") and self.sectors:   # ~90 % for the writes, the rest is the readback
                self.progress.step(90 / len(self.sectors))
            if line.startswith("CONFIRM:"):
                ok = messagebox.askyesno("Write to the player?",
                                         f"{os.path.basename(img)}\n\n{len(self.sectors)} sector(s) of 4 KiB will be written:\n"
                                         + " ".join(self.sectors[:24]) + (" ..." if len(self.sectors) > 24 else "")
                                         + "\n\nDon't unplug the player until it says verified.")
                try:
                    self.proc.stdin.write("YES\n" if ok else "no\n"); self.proc.stdin.flush()
                except (OSError, AttributeError):
                    pass

        def on_done(rc):
            if rc == 0: messagebox.showinfo("Flash", "Done and verified.\nUnplug the player and switch it on.")
        self.start(["bash", FLASH, "write", img], on_line=on_line, on_done=on_done, stdin=True)

    def install_rules(self):
        cmd = f"install -m 644 '{RULES}' {RULES_DST} && udevadm control --reload && udevadm trigger --subsystem-match=usb"
        self.start(["pkexec", "sh", "-c", cmd])

    # ---- sync
    def pick_src(self):
        p = filedialog.askdirectory(title="Music folder", initialdir=self.src_var.get())
        if p: self.src_var.set(p)

    def sync_music(self):
        src, mount = self.src_var.get().rstrip("/"), self.dev["mount"]
        dst = os.path.join(mount, self.dst_var.get().strip("/\\") or "MUSIC")
        if not os.path.isdir(src):
            messagebox.showerror("Sync", f"Music folder not found:\n{src}"); return
        self.cfg.update(music_src=src, music_dst=self.dst_var.get()); self.save_cfg()
        os.makedirs(dst, exist_ok=True)
        argv = ["rsync", "-rt", "--modify-window=2", "--info=progress2", "--no-inc-recursive", "-m",
                "--include=*/"] + [f"--include=*.{e}" for e in AUDIO_EXT] + [f"--include=*.{e.upper()}" for e in AUDIO_EXT] + ["--exclude=*"]
        if self.del_var.get(): argv.append("--delete")
        argv += [src + "/", dst + "/"]

        def on_line(line):
            m = re.search(r"(\d+)%", line)
            if m: self.progress.configure(value=int(m.group(1)))
        self.start(argv, on_line=on_line, on_done=lambda rc: rc == 0 and self.start(["sync"]))

    def copy_vault(self):
        if not os.path.exists(VAULT):
            messagebox.showerror("Vault", "tools/vault.bin not found. Create it with: python3 tools/vault.py create"); return
        self.start(["cp", VAULT, os.path.join(self.dev["mount"], "vault.bin")], on_done=lambda rc: rc == 0 and self.start(["sync"]))

    def open_card(self):
        subprocess.Popen(["xdg-open", self.dev["mount"]])

    def mount(self):
        self.start(["udisksctl", "mount", "-b", self.dev["part"]])

    def eject(self):
        part = self.dev["part"]
        disk = re.sub(r"\d+$", "", part)
        self.start(["sh", "-c", f"sync && udisksctl unmount -b {part} && udisksctl power-off -b {disk}"],
                   on_done=lambda rc: rc == 0 and messagebox.showinfo("Eject", "Safe to unplug the player."))


def main():
    root = tk.Tk()
    App(root)
    root.mainloop()


if __name__ == "__main__":
    main()
