"""Spud Builder: a window that turns your decompiled Brotato into the 3DS version.

GitHub packs this into SpudBuilder.exe together with spud.3dsx, so the computer
it runs on needs no Python and no devkitPro. It contains nothing from Brotato.

Without a window:
    builder.py --build BROTATO_FOLDER RESULT_FOLDER
    builder.py --check RESULT.txt       (is everything packed in, and does the window open?)
"""
import json
import os
import queue
import shutil
import sys
import threading
import traceback

import convert
from converter.extract import ITEM_SERVICE

HERE = os.path.dirname(os.path.abspath(__file__))       # inside the exe, this is where its files are unpacked
BESIDE = os.path.dirname(sys.executable) if getattr(sys, "frozen", False) else HERE
PARTS = {"spud.3dsx": ("payload/spud.3dsx", "app/spud.3dsx"), "spud.cia": ("payload/spud.cia", "shortcut/spud.cia")}
DETAILS = "spud details"
DECOMPILE = ("Brotato has to be decompiled first. Open GDRE Tools, choose \"Recover project\", "
             "and pick your own copy of the game. Then choose the folder it made.")


def part(name):
    """Finds a file that was packed in with this program."""
    for place in PARTS[name]:
        path = os.path.join(HERE, *place.split("/"))
        if os.path.isfile(path) and os.path.getsize(path) > 1000:
            return path
    raise convert.Problem("%s is missing from this copy of Spud Builder. Download it again." % name)


def version():
    try:
        with open(os.path.join(HERE, "payload", "version.txt"), encoding="utf-8") as handle:
            return handle.read().strip()
    except OSError:
        return "not packed"


def settings_file():
    """A settings.ini next to the exe wins, so numbers can be changed without a new exe."""
    own = os.path.join(BESIDE, "settings.ini")
    return own if os.path.isfile(own) else os.path.join(HERE, "settings.ini")


def find_project(folder):
    """Accepts the decompiled folder, or the folder it sits in. Says what's wrong otherwise."""
    if not folder or not os.path.isdir(folder):
        raise convert.Problem("Choose the folder with your decompiled Brotato first.")
    inside = os.path.join(*ITEM_SERVICE.replace("res://", "").split("/"))
    try:
        names = sorted(os.listdir(folder))
    except OSError as problem:
        raise convert.Problem("Can't open that folder: %s" % problem)
    found = [p for p in [folder] + [os.path.join(folder, n) for n in names] if os.path.isfile(os.path.join(p, inside))]
    if len(found) > 1 and found[0] != folder:
        raise convert.Problem("There is more than one decompiled Brotato in there. Choose the one you want.")
    if found:
        return os.path.abspath(found[0])
    if any(n.lower().endswith((".pck", ".exe")) for n in names):
        raise convert.Problem("That folder holds the game itself. " + DECOMPILE)
    raise convert.Problem("There is no decompiled Brotato in that folder. " + DECOMPILE)


def within(path, folder):
    path, folder = (os.path.normcase(os.path.realpath(p)) for p in (path, folder))
    try:
        return os.path.commonpath([path, folder]) == folder
    except ValueError:              # on different drives
        return False


def make(folder, result, say=print):
    """Makes everything the SD card needs. Saved runs and options in result are left alone."""
    project = find_project(folder)
    if not result:
        raise convert.Problem("Choose where to put the 3DS files first.")
    if within(result, project):
        raise convert.Problem("Put the 3DS files somewhere outside the decompiled Brotato folder.")
    program, shortcut = part("spud.3dsx"), part("spud.cia")
    if settings_file() != os.path.join(HERE, "settings.ini"):
        say("Using the settings.ini next to this program")
    place = os.path.join(result, "3ds", "spud")
    os.makedirs(place, exist_ok=True)
    convert.convert(project, os.path.join(result, DETAILS), os.path.join(place, "data.pak"), settings=settings_file(), say=say)
    shutil.copyfile(program, os.path.join(place, "spud.3dsx"))
    shutil.copyfile(shortcut, os.path.join(result, "spud.cia"))
    say("Added spud.3dsx and spud.cia")


def explain(problem):
    """What to show for something that went wrong."""
    if isinstance(problem, convert.Problem):
        return str(problem)
    if isinstance(problem, PermissionError):
        return "Windows won't let me write there. Choose another folder, or close programs that use it.\n\n%s" % problem
    if isinstance(problem, OSError) and problem.errno == 28:
        return "The disk is full. The 3DS files need about 80 MB."
    return "Something went wrong that I didn't expect:\n%s: %s" % (type(problem).__name__, problem)


# ---- what you chose last time -------------------------------------------------

def memory_file():
    return os.path.join(os.environ.get("APPDATA") or os.path.expanduser("~"), "SpudBuilder", "folders.json")


def recall():
    try:
        with open(memory_file(), encoding="utf-8") as handle:
            saved = json.load(handle)
        return str(saved["project"]), str(saved["result"])
    except (OSError, ValueError, KeyError, TypeError):
        return "", os.path.join(BESIDE, "Spud for 3DS")


def remember(project, result):
    try:
        os.makedirs(os.path.dirname(memory_file()), exist_ok=True)
        with open(memory_file(), "w", encoding="utf-8") as handle:
            json.dump({"project": project, "result": result}, handle)
    except OSError:
        pass                        # only a convenience


# ---- the window ----------------------------------------------------------------

class Window:
    def __init__(self, root):
        import tkinter as tk
        from tkinter import ttk
        self.root, self.news, self.busy = root, queue.Queue(), False
        root.title("Spud Builder (%s)" % version())
        root.minsize(620, 460)
        root.protocol("WM_DELETE_WINDOW", self.close)
        box = ttk.Frame(root, padding=16)
        box.pack(fill="both", expand=True)
        box.columnconfigure(0, weight=1)
        box.rowconfigure(8, weight=1)
        project, result = recall()
        self.project, self.result = tk.StringVar(value=project), tk.StringVar(value=result)
        self.controls = []
        self.row(ttk, box, 0, "1. Your decompiled Brotato folder", self.project)
        self.row(ttk, box, 2, "2. Where to put the 3DS files (your SD card works too)", self.result)
        self.start = ttk.Button(box, text="Build", command=self.build)
        self.start.grid(row=4, column=0, columnspan=2, sticky="ew", pady=(16, 8), ipady=4)
        self.bar = ttk.Progressbar(box, mode="indeterminate")
        self.bar.grid(row=5, column=0, columnspan=2, sticky="ew")
        self.status = ttk.Label(box, text="Choose both folders, then press Build.", wraplength=580, justify="left")
        self.status.grid(row=6, column=0, columnspan=2, sticky="w", pady=8)
        self.open = ttk.Button(box, text="Open the folder with the 3DS files", command=self.show_result)
        self.log = tk.Text(box, height=10, wrap="word", state="disabled", relief="solid", borderwidth=1, font="TkFixedFont")
        self.log.grid(row=8, column=0, sticky="nsew")
        slide = ttk.Scrollbar(box, command=self.log.yview)
        slide.grid(row=8, column=1, sticky="nsw")
        self.log.configure(yscrollcommand=slide.set)
        root.after(100, self.listen)

    def row(self, ttk, box, at, title, value):
        ttk.Label(box, text=title).grid(row=at, column=0, sticky="w", pady=(8, 2))
        entry = ttk.Entry(box, textvariable=value)
        entry.grid(row=at + 1, column=0, sticky="ew")
        button = ttk.Button(box, text="Choose...", command=lambda: self.choose(title[3:], value))
        button.grid(row=at + 1, column=1, padx=(8, 0))
        self.controls += [entry, button]

    def choose(self, title, value):
        from tkinter import filedialog
        start = value.get() if os.path.isdir(value.get()) else os.path.expanduser("~")
        folder = filedialog.askdirectory(parent=self.root, title=title, initialdir=start)
        if folder:
            value.set(os.path.normpath(folder))

    def write(self, text):
        self.log.configure(state="normal")
        self.log.insert("end", text + "\n")
        self.log.see("end")
        self.log.configure(state="disabled")

    def set_busy(self, busy):
        self.busy = busy
        for control in self.controls + [self.start]:
            control.configure(state="disabled" if busy else "normal")
        if busy:
            self.bar.start(15)
        else:
            self.bar.stop()

    def build(self):
        project, result = self.project.get().strip(), self.result.get().strip()
        self.log.configure(state="normal")
        self.log.delete("1.0", "end")
        self.log.configure(state="disabled")
        self.open.grid_remove()
        self.status.configure(text="Working. This can take a few minutes.")
        self.set_busy(True)
        threading.Thread(target=self.work, args=(project, result), daemon=True).start()

    def work(self, project, result):
        """Runs beside the window, and only talks to it through self.news."""
        try:
            make(project, result, lambda text: self.news.put(("log", text)))
            remember(project, result)
            self.news.put(("done", ""))
        except Exception as problem:
            if not isinstance(problem, convert.Problem):
                self.news.put(("log", traceback.format_exc()))
            self.news.put(("failed", explain(problem)))

    def listen(self):
        try:
            while True:
                kind, text = self.news.get_nowait()
                if kind == "log":
                    self.write(text)
                    continue
                self.set_busy(False)
                if kind == "done":
                    self.status.configure(text="Done. Copy the \"3ds\" folder to the root of your SD card. "
                                               "spud.cia is the HOME Menu shortcut, and only needs installing once.")
                    self.open.grid(row=7, column=0, columnspan=2, sticky="w", pady=(0, 8))
                else:
                    self.status.configure(text=text)
        except queue.Empty:
            pass
        self.root.after(100, self.listen)

    def show_result(self):
        if hasattr(os, "startfile"):
            os.startfile(self.result.get().strip())

    def close(self):
        from tkinter import messagebox
        if not self.busy or messagebox.askokcancel("Spud Builder", "It's still building. Stop and close?", parent=self.root):
            self.root.destroy()


def check(path):
    """GitHub runs this on the finished exe, so a broken one is never published."""
    lines, good = ["version %s" % version()], True
    try:
        for name, start in (("spud.3dsx", b"3DSX"), ("spud.cia", b"\x20\x20\x00\x00")):
            with open(part(name), "rb") as handle:
                if handle.read(4) != start:
                    raise convert.Problem("%s is damaged" % name)
            lines.append("%s ok" % name)
        import configparser
        with open(settings_file(), encoding="utf-8-sig") as handle:
            configparser.ConfigParser().read_file(handle)
        lines.append("settings ok")
        import tkinter
        root = tkinter.Tk()
        Window(root)
        root.update()
        root.destroy()
        lines.append("window ok")
    except Exception:
        lines.append(traceback.format_exc())
        good = False
    with open(path, "w", encoding="utf-8") as handle:
        handle.write("\n".join(lines) + "\n")
    return 0 if good else 1


def main():
    words = sys.argv[1:]
    if sys.stdout is None:          # an exe with a window has nowhere to print to
        sys.stdout = sys.stderr = open(os.devnull, "w", encoding="utf-8")
    if len(words) == 2 and words[0] == "--check":
        return check(words[1])
    if len(words) == 3 and words[0] == "--build":
        try:
            make(words[1], words[2])
        except Exception as problem:
            print(explain(problem))
            return 1
        return 0
    import tkinter
    root = tkinter.Tk()
    Window(root)
    root.mainloop()
    return 0


if __name__ == "__main__":
    sys.exit(main())
