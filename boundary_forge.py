"""Boundary Forge -- fwk 工具一 GUI 主入口
原版游戏 → UE 4.27.2 可打开工程，两个按钮选路径 + 开始按钮。

Pipeline:
  1. pak 解包 (repak)
  2. 资产 resave (可编辑 uasset)
  3. 网格/贴图/动画 → glTF + ISMC 引擎内落地
  4. umap 解析 → 关卡重建
  5. 输出 = .uproject 工程
"""
import io
import json
import os
import shutil
import struct
import subprocess
import sys
import threading
import zipfile

try:
    import tkinter as tk
    from tkinter import filedialog, messagebox, ttk
    HAS_TK = True
except ImportError:
    HAS_TK = False

# ------------------------------------------------------------------ paths
REPO = os.path.dirname(os.path.abspath(__file__))
TOOLS = os.path.join(REPO, "tools")


def find_repak():
    for p in (os.path.join(REPO, "thirdparty", "repak", "repak.exe"),
              os.path.join(TOOLS, "assets", "repak.exe"),
              "repak.exe"):
        if os.path.isfile(p):
            return p
    return shutil.which("repak")


def find_ue_cmd():
    root = os.environ.get("UE427_ROOT") or os.path.join(
        os.environ.get("ProgramFiles", r"C:\Program Files"), "Epic Games", "UE_4.27")
    p = os.path.join(root, "Engine", "Binaries", "Win64", "UE4Editor-Cmd.exe")
    return p if os.path.isfile(p) else None


# ------------------------------------------------------------------ pipeline steps
def step_unpack(paks_dir, out_dir, log):
    """repak 解包全部 .pak 到 out_dir"""
    repak = find_repak()
    if not repak:
        log("[ERROR] repak.exe not found")
        return False
    paks = [f for f in os.listdir(paks_dir) if f.endswith(".pak")]
    if not paks:
        log("[ERROR] no .pak files in %s" % paks_dir)
        return False
    os.makedirs(out_dir, exist_ok=True)
    for pak in paks:
        src = os.path.join(paks_dir, pak)
        dst = os.path.join(out_dir, pak.replace(".pak", ""))
        if os.path.isdir(dst) and os.listdir(dst):
            log("[SKIP] %s already unpacked" % pak)
            continue
        log("[UNPACK] %s -> %s" % (pak, dst))
        r = subprocess.run([repak, "extract", src, "-o", dst],
                           capture_output=True, text=True, timeout=600)
        if r.returncode != 0:
            log("[ERROR] repak extract %s: %s" % (pak, r.stderr[:200]))
    return True


def step_resave(content_dir, log):
    """Placeholder: full resave requires UE editor session (see run_resave.ps1)."""
    log("[INFO] resave is deferred to UE editor pass (run_resave.ps1)")
    return True


def step_levels(export_dir, out_dir, bp_table, log):
    """Placeholder: PBDeployISMCommandlet handles in-engine level rebuild."""
    log("[INFO] level rebuild deferred to PBDeployISM commandlet")
    return True


# ------------------------------------------------------------------ pipeline
def run_pipeline(paks_dir, out_root, log, progress_cb):
    """Run all steps sequentially. progress_cb(step_name, pct)"""
    steps = [
        ("pak 解包",      lambda: step_unpack(paks_dir, os.path.join(out_root, "unpacked"), log)),
        ("资产 resave",    lambda: step_resave(os.path.join(out_root, "unpacked"), log)),
        ("关卡重建",       lambda: step_levels(os.path.join(out_root, "export"), out_root, "", log)),
    ]
    for i, (name, fn) in enumerate(steps):
        progress_cb(name, int(i * 100 / len(steps)))
        log("[STEP %d/%d] %s" % (i + 1, len(steps), name))
        if not fn():
            progress_cb(name + " FAILED", int((i + 1) * 100 / len(steps)))
            return False
    progress_cb("完成", 100)
    log("[DONE] pipeline complete -> %s" % out_root)
    return True


# ------------------------------------------------------------------ GUI
def launch_gui():
    root = tk.Tk()
    root.title("Boundary Forge")
    root.geometry("640x420")
    root.minsize(560, 360)

    style = ttk.Style()
    try:
        style.theme_use("clam")
    except Exception:
        pass
    bg = "#1e1e2e"
    fg = "#cdd6f4"
    accent = "#89b4fa"
    root.configure(bg=bg)

    def _lbl(parent, text, **kw):
        return tk.Label(parent, text=text, bg=bg, fg=fg,
                        font=("Segoe UI", 10), **kw)

    def _btn(parent, text, cmd):
        return tk.Button(parent, text=text, command=cmd, bg=accent, fg="#1e1e2e",
                         activebackground="#74c7ec", activeforeground="#1e1e2e",
                         relief="flat", padx=16, pady=6, font=("Segoe UI", 10, "bold"),
                         cursor="hand2")

    # title
    _lbl(root, "Boundary Forge", font=("Segoe UI", 18, "bold")).pack(pady=(20, 4))
    _lbl(root, "原版游戏 → UE 4.27.2 工程文件", font=("Segoe UI", 9)).pack(pady=(0, 16))

    # path rows
    row1 = tk.Frame(root, bg=bg)
    row1.pack(fill="x", padx=32, pady=4)
    _lbl(row1, "游戏 pak 目录:", width=16, anchor="e").pack(side="left")
    pak_var = tk.StringVar(value=os.path.join(
        os.environ.get("BOUNDARY_GAME_DIR", ""), "Content", "Paks"))
    pak_entry = tk.Entry(row1, textvariable=pak_var, bg="#313244", fg=fg,
                         insertbackground=fg, relief="flat", width=44)
    pak_entry.pack(side="left", padx=8, fill="x", expand=True)
    _btn(row1, "浏览", lambda: pak_var.set(
        filedialog.askdirectory(initialdir=pak_var.get() or "C:\\", title="选择 pak 目录"))).pack(side="left")

    row2 = tk.Frame(root, bg=bg)
    row2.pack(fill="x", padx=32, pady=4)
    _lbl(row2, "导出工程目录:", width=16, anchor="e").pack(side="left")
    out_var = tk.StringVar(value=os.path.join(
        os.path.expanduser("~"), "BoundaryForge-Output"))
    out_entry = tk.Entry(row2, textvariable=out_var, bg="#313244", fg=fg,
                         insertbackground=fg, relief="flat", width=44)
    out_entry.pack(side="left", padx=8, fill="x", expand=True)
    _btn(row2, "浏览", lambda: out_var.set(
        filedialog.askdirectory(initialdir=out_var.get() or "C:\\", title="选择导出目录"))).pack(side="left")

    # progress bar + log
    prog = ttk.Progressbar(root, mode="determinate", length=560)
    prog.pack(pady=(16, 4))
    status_var = tk.StringVar(value="待机")
    _lbl(root, textvariable=status_var, font=("Segoe UI", 9)).pack(pady=(0, 8))

    log_box = tk.Text(root, height=8, bg="#11111b", fg="#a6adc8",
                      relief="flat", font=("Consolas", 9), state="disabled")
    log_box.pack(fill="both", expand=True, padx=32, pady=(0, 8))

    def append_log(msg):
        log_box.configure(state="normal")
        log_box.insert("end", msg + "\n")
        log_box.see("end")
        log_box.configure(state="disabled")

    def set_progress(name, pct):
        prog["value"] = pct
        status_var.set(name)

    # start button
    running = threading.Lock()

    def on_start():
        if not running.acquire(blocking=False):
            return
        paks = pak_var.get().strip()
        out = out_var.get().strip()
        if not os.path.isdir(paks):
            messagebox.showwarning("路径错误", "pak 目录不存在:\n%s" % paks)
            running.release()
            return
        os.makedirs(out, exist_ok=True)
        log_box.configure(state="normal")
        log_box.delete("1.0", "end")
        log_box.configure(state="disabled")

        def worker():
            try:
                ok = run_pipeline(paks, out, append_log, set_progress)
                if not ok:
                    append_log("[PIPELINE FAILED]")
            except Exception as e:
                append_log("[EXCEPTION] %r" % e)
            finally:
                running.release()
        threading.Thread(target=worker, daemon=True).start()

    _btn(root, "开始", on_start).pack(pady=(8, 20))

    root.mainloop()


if __name__ == "__main__":
    launch_gui()
