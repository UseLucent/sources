import os
import sys
import subprocess
import urllib.request
import threading
import ctypes
import tkinter as tk
from tkinter import ttk, scrolledtext, messagebox

# Make stdout/stderr visible for debugging
sys.stdout = open(os.path.join(os.path.dirname(__file__), "install.log"), "w", buffering=1)
sys.stderr = sys.stdout

BASE_DIR = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
REDIST_DIR = os.path.join(os.path.dirname(__file__), "redist")
REQUIREMENTS = os.path.join(BASE_DIR, "requirements.txt")

PYTHON_EXE = sys.executable

VC_REDIST_URL = "https://aka.ms/vs/17/release/vc_redist.x64.exe"
VC_REDIST_FILE = os.path.join(REDIST_DIR, "vc_redist.x64.exe")

VIGEM_URL = "https://github.com/nefarius/ViGEmBus/releases/download/v1.22.0/ViGEmBus_1.22.0_x64_x86_arm64.exe"
VIGEM_FILE = os.path.join(REDIST_DIR, "ViGEmBus_1.22.0.exe")

os.makedirs(REDIST_DIR, exist_ok=True)


def is_admin():
    try:
        return ctypes.windll.shell32.IsUserAnAdmin()
    except Exception:
        return False


def run_cmd(cmd, shell=False, cwd=None):
    """Run a command and return (returncode, stdout, stderr)."""
    try:
        proc = subprocess.run(
            cmd,
            shell=shell,
            cwd=cwd,
            capture_output=True,
            text=True,
            check=False,
        )
        return proc.returncode, proc.stdout or "", proc.stderr or ""
    except Exception as e:
        return -1, "", str(e)


def vc_redist_installed():
    """Check if VC++ 2015-2022 x64 redist is installed."""
    keys = [
        r"HKLM\SOFTWARE\Microsoft\VisualStudio\14.0\VC\Runtimes\x64",
        r"HKLM\SOFTWARE\WOW6432Node\Microsoft\VisualStudio\14.0\VC\Runtimes\x64",
    ]
    for key in keys:
        rc, out, _ = run_cmd(["reg", "query", key, "/v", "Installed"], shell=False)
        if rc == 0 and "0x1" in out:
            return True
    return False


def vigem_installed():
    path = r"C:\Program Files\Nefarius Software Solutions\ViGEm Bus Driver\ViGEmBus.sys"
    return os.path.exists(path)


def download_file(url, dest, progress_callback=None):
    def reporthook(block_num, block_size, total_size):
        if total_size > 0 and progress_callback:
            pct = min(100, int(block_num * block_size * 100 / total_size))
            progress_callback(pct)

    urllib.request.urlretrieve(url, dest, reporthook)
    if progress_callback:
        progress_callback(100)


class InstallerGUI:
    def __init__(self, root):
        self.root = root
        self.root.title("Clarity V3")
        self.root.geometry("700x600")
        self.root.resizable(False, False)
        self.root.configure(bg="#0d0d0d")

        # Dark theme styling
        self.bg = "#0d0d0d"
        self.fg = "#e0e0e0"
        self.accent = "#8b5cf6"
        self.secondary = "#161616"
        self.success = "#22c55e"
        self.error = "#ef4444"
        self.warning = "#f59e0b"

        self.root.option_add("*Font", "Arial 10")
        self.root.option_add("*Background", self.bg)
        self.root.option_add("*Foreground", self.fg)

        # Header
        header = tk.Frame(root, bg=self.bg, height=90)
        header.pack(fill="x", padx=0, pady=0)
        header.pack_propagate(False)

        tk.Label(header, text="Clarity V3", font="Arial 28 bold",
                 bg=self.bg, fg=self.accent).pack(side="left", padx=25, pady=20)

        # Status
        self.status_var = tk.StringVar(value="Ready")
        self.status_label = tk.Label(root, textvariable=self.status_var, font="Arial 10 bold",
                                     bg=self.bg, fg=self.accent)
        self.status_label.pack(pady=8)

        # Progress
        self.progress_frame = tk.Frame(root, bg=self.bg)
        self.progress_frame.pack(fill="x", padx=25, pady=10)
        self.progress = ttk.Progressbar(self.progress_frame, length=650, mode="determinate")
        self.progress.pack(fill="x")
        self.progress["value"] = 0

        # Steps
        self.steps_frame = tk.Frame(root, bg=self.bg)
        self.steps_frame.pack(fill="x", padx=25, pady=(0, 10))
        self.step_labels = []
        step_names = ["Python Runtime", "System Libraries", "Dependencies"]
        for i, name in enumerate(step_names):
            lbl = tk.Label(self.steps_frame, text=f"  {i+1}. {name}", font="Arial 9",
                           bg=self.bg, fg="#666666", anchor="w")
            lbl.pack(fill="x", pady=2)
            self.step_labels.append(lbl)

        # Log
        self.log = scrolledtext.ScrolledText(root, width=80, height=18, state="disabled",
                                               bg=self.secondary, fg=self.fg,
                                               insertbackground=self.fg,
                                               font="Consolas 9")
        self.log.pack(pady=10, padx=25, fill="both", expand=True)

        # Accent line above buttons
        accent_line = tk.Frame(root, bg=self.accent, height=2)
        accent_line.pack(fill="x", padx=25, pady=(0, 15))

        # Buttons
        self.btn_frame = tk.Frame(root, bg=self.bg)
        self.btn_frame.pack(fill="x", padx=25, pady=(0, 20))

        self.install_btn = tk.Button(self.btn_frame, text="Install", command=self.start_install,
                                     bg=self.accent, fg="white", font="Arial 10 bold",
                                     activebackground="#7c3aed", activeforeground="white",
                                     relief="flat", padx=35, pady=10, cursor="hand2",
                                     highlightthickness=0, bd=0)
        self.install_btn.pack(side="right")

        self.close_btn = tk.Button(self.btn_frame, text="Cancel", command=self.root.destroy,
                                   bg=self.bg, fg=self.fg, font="Arial 10",
                                   activebackground="#222222", activeforeground="white",
                                   relief="flat", padx=25, pady=10,
                                   highlightthickness=0, bd=0)
        self.close_btn.pack(side="left")

        self.cancelled = False
        self._current_step = -1

    def log_msg(self, msg, level="info"):
        color = self.fg
        if level == "error":
            color = self.error
        elif level == "warning":
            color = self.warning
        elif level == "success":
            color = self.success
        self.log.configure(state="normal")
        self.log.insert(tk.END, msg + "\n", (level,))
        self.log.tag_config(level, foreground=color)
        self.log.see(tk.END)
        self.log.configure(state="disabled")

    def set_status(self, text, level="info"):
        self.status_var.set(text)
        color = self.accent
        if level == "error":
            color = self.error
        elif level == "warning":
            color = self.warning
        elif level == "success":
            color = self.success
        self.status_label.configure(fg=color)
        self.root.update_idletasks()

    def set_progress(self, value):
        self.progress["value"] = value
        self.root.update_idletasks()

    def set_step(self, index, status="active"):
        for i, lbl in enumerate(self.step_labels):
            if i < index:
                lbl.configure(text=f"  {i+1}. {lbl.cget('text').split('. ', 1)[1]}  ✓", fg=self.success)
            elif i == index:
                lbl.configure(text=f"  {i+1}. {lbl.cget('text').split('. ', 1)[1]}  →", fg=self.accent)
            else:
                lbl.configure(text=f"  {i+1}. {lbl.cget('text').split('. ', 1)[1]}", fg="#666666")
        self.root.update_idletasks()

    def start_install(self):
        self.install_btn.configure(state="disabled", text="Installing...")
        thread = threading.Thread(target=self.run_install, daemon=True)
        thread.start()

    def run_install(self):
        try:
            if not is_admin():
                self.log_msg("WARNING: Not running as administrator. Some components may fail.", "warning")
                self.set_status("Warning: run as administrator for best results", "warning")
            else:
                self.log_msg("Running as administrator. Good.", "success")

            self.step_check_python()
            self.step_install_vc_redist()
            self.step_install_pip_requirements()
            self.step_install_vigem()

            self.set_step(2, "done")
            self.set_status("Installation complete", "success")
            self.set_progress(100)
            self.log_msg("✓ All done. You can close this window and run Clarity V3.", "success")
            self.root.after(0, lambda: self.install_btn.configure(state="normal", text="Done", bg=self.success))
            messagebox.showinfo("Clarity V3", "Installation completed successfully.")
        except Exception as e:
            self.set_status("Installation failed", "error")
            self.log_msg(f"✗ Installation failed: {e}", "error")
            self.root.after(0, lambda: self.install_btn.configure(state="normal", text="Retry", bg=self.error))
            messagebox.showerror("Clarity V3", f"Installation failed:\n{e}")

    def step_check_python(self):
        self.set_step(0)
        self.set_status("Verifying Python 3.10...")
        self.log_msg(f"Using Python: {PYTHON_EXE}")
        version = subprocess.run([PYTHON_EXE, "--version"], capture_output=True, text=True)
        self.log_msg(version.stdout.strip() or version.stderr.strip())

    def step_install_vc_redist(self):
        self.set_step(1)
        self.set_status("Checking Visual C++ Redistributable...")
        self.log_msg("Checking Visual C++ Redistributable 2015-2022 x64...")

        if vc_redist_installed():
            self.log_msg("✓ VC++ Redist already installed.", "success")
            self.set_progress(25)
            return

        self.log_msg("VC++ Redist not found. Downloading...")
        if not os.path.exists(VC_REDIST_FILE):
            download_file(VC_REDIST_URL, VC_REDIST_FILE, lambda p: self.set_progress(p * 0.2))
        self.log_msg("✓ Downloaded VC++ Redist.", "success")

        self.log_msg("Installing VC++ Redist silently...")
        rc, out, err = run_cmd([VC_REDIST_FILE, "/quiet", "/norestart"])
        if rc != 0:
            raise RuntimeError(f"VC++ Redist install failed: {err or out}")
        self.log_msg("✓ VC++ Redist installed.", "success")
        self.set_progress(25)

    def step_install_pip_requirements(self):
        self.set_step(2)
        self.set_status("Installing Python packages...")
        self.log_msg("Upgrading pip...")
        rc, out, err = run_cmd([PYTHON_EXE, "-m", "pip", "install", "--upgrade", "pip"])
        self.log_msg(out)
        if rc != 0:
            self.log_msg(err, "warning")

        if os.path.exists(REQUIREMENTS):
            self.log_msg("Installing requirements.txt...")
            rc, out, err = run_cmd([PYTHON_EXE, "-m", "pip", "install", "-r", REQUIREMENTS])
            self.log_msg(out)
            if rc != 0:
                raise RuntimeError(f"pip install failed: {err or out}")
            self.log_msg("✓ Requirements installed.", "success")
        else:
            self.log_msg("requirements.txt not found. Skipping.", "warning")

        self.set_progress(70)

    def step_install_vigem(self):
        self.set_status("Checking controller driver...")
        self.log_msg("Checking controller driver...")

        if vigem_installed():
            self.log_msg("✓ Controller driver ready.", "success")
            self.set_progress(100)
            return

        self.log_msg("Controller driver not found. Downloading...")
        try:
            if not os.path.exists(VIGEM_FILE):
                download_file(VIGEM_URL, VIGEM_FILE, lambda p: self.set_progress(70 + p * 0.2))
            self.log_msg("✓ Downloaded controller driver.", "success")
        except Exception as e:
            self.log_msg(f"✗ Failed to download controller driver: {e}", "error")
            self.log_msg("Continuing without controller support.", "warning")
            self.set_progress(100)
            return

        self.log_msg("Installing controller driver silently...")
        rc, out, err = run_cmd([VIGEM_FILE, "/quiet", "/norestart"])
        if rc != 0:
            self.log_msg(f"✗ Controller driver install failed: {err or out}", "error")
            self.log_msg("Continuing without controller support.", "warning")
        else:
            self.log_msg("✓ Controller driver installed.", "success")

        self.set_progress(100)


def main():
    root = tk.Tk()
    app = InstallerGUI(root)
    root.mainloop()


if __name__ == "__main__":
    main()
