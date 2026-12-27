"""Use file pickers already provided by the Linux desktop. No installer."""
import os
import shutil
import subprocess
from pathlib import Path

class PickerCancelled(Exception):
    pass

def ensure_setup_tk(bundle,args,*,environ=None,load=None,replace=os.execve):
    """Find Tk lazily for a genuine graphical setup; never for ready play."""
    import importlib
    env=dict(os.environ if environ is None else environ)
    # The explicit terminal repair command has always supported prompt /
    # console progress without Tk, including offline repairs.
    if args and args[0]!="play":return False
    if not env.get("DISPLAY") or env.get("UNO_REQUIRE_TK")=="1":return False
    if load is None:load=importlib.import_module
    try:
        load("tkinter")
        return False
    except (ImportError,OSError):
        pass
    # On X11/XWayland, the existing hash-pinned interpreter helper can
    # provide Tk. The flag makes this a one-time handoff, never a loop.
    env["UNO_REQUIRE_TK"]="1"
    tools=Path(bundle)/"tools"
    replace("/bin/sh",["/bin/sh",str(tools/"uno-python"),str(tools/"uno_linux.py"),*args],env)
    return True  # test-only; real execve never returns

def desktop_picker():
    if not (os.environ.get("DISPLAY") or os.environ.get("WAYLAND_DISPLAY")):
        return None
    order=("kdialog","zenity") if "kde" in os.environ.get("XDG_CURRENT_DESKTOP","").casefold() else ("zenity","kdialog")
    for name in order:
        p=shutil.which(name)
        if p:
            return (name,p)
    return None

def run_dialog(args):
    result=subprocess.run(args,check=False,stdout=subprocess.PIPE,stderr=subprocess.PIPE)
    if result.returncode == 1:
        raise PickerCancelled()
    if result.returncode!=0:
        raise RuntimeError("The desktop file picker could not start. Run Start UNO.sh from a terminal and pass the two paths.")
    return os.fsdecode(result.stdout.rstrip(b"\r\n"))

def choose_with_bundled_tk():
    # The packaged Tk uses X11 (including XWayland). On a genuinely
    # display-less system leave terminal setup available.
    if not os.environ.get("DISPLAY"):
        return None
    try:
        import tkinter as tk
        from tkinter import filedialog, messagebox
    except ImportError:
        return None
    try:
        window=tk.Tk()
    except tk.TclError:
        return None
    try:
        window.withdraw()
        paths=[]
        for label in ("your original UNO copy","Title Update 5"):
            pick=messagebox.askyesnocancel("UNO (2006) Easy Setup",
                f"Select {label}.\n\nYes: a file\nNo: an extracted folder",
                parent=window)
            if pick is None:
                raise PickerCancelled()
            function=filedialog.askopenfilename if pick else filedialog.askdirectory
            selected=function(title=f"Select {label}",parent=window)
            if not selected: raise PickerCancelled()
            path=Path(selected)
            if not path.is_absolute() or not path.exists():
                raise RuntimeError("The selected UNO or TU5 path does not exist.")
            paths.append(path)
        return tuple(paths)
    finally:
        window.destroy()

def select_inputs():
    selected=desktop_picker()
    if not selected:
        return choose_with_bundled_tk()
    name, program=selected
    title="UNO (2006) Easy Setup"
    dest=[]
    for label in ("UNO (your original game)","Title Update 5"):
        if name=="kdialog":
            relation=run_dialog([program,"--title",title,"--menu",f"Choose how to select {label}:",
                                 "file","Select a file","folder","Select an extracted folder"])
            if relation not in ("file","folder"):
                raise RuntimeError("The desktop file picker returned an unknown selection.")
            option="--getexistingdirectory" if relation=="folder" else "--getopenfilename"
            chosen=run_dialog([program,"--title",f"Select {label}",option,":uno-recomp-import"])
        else:
            relation=run_dialog([program,"--list","--title",title,"--text",f"Choose how to select {label}:",
                     "--column=Source","File","Extracted folder"])
            if relation not in ("File","Extracted folder"):
                raise RuntimeError("The desktop file picker returned an unknown selection.")
            args=[program,"--file-selection","--title",f"Select {label}"]
            if relation=="Extracted folder":
                args.append("--directory")
            chosen=run_dialog(args)
        path=Path(chosen)
        if not path.is_absolute() or not path.exists():
            raise RuntimeError("The selected UNO or TU5 path does not exist.")
        dest.append(path)
    return tuple(dest)

def parse_progress(line):
    if not line.startswith("progress "):
        return None
    try:
        _,fraction,label=line.split(" ",2)
        value=float(fraction)
    except ValueError:
        return None
    if not 0<=value<=1:
        return None
    return value,label.strip()

def setup_with_progress(script, game, tu5, logfile):
    """Return True/False when handling setup, or None on a headless host."""
    if not os.environ.get("DISPLAY"):
        return None
    import queue
    import signal
    import sys
    import threading
    try:
        import tkinter as tk
        from tkinter import ttk,messagebox
    except ImportError:
        return None
    try:
        window=tk.Tk()
    except tk.TclError:
        return None
    logfile.parent.mkdir(parents=True,exist_ok=True)
    env={**os.environ,"UNO_STANDALONE_PROGRESS":"1"}
    try:
        child=subprocess.Popen([sys.executable,str(script),"setup","--game",str(game),"--tu5",str(tu5)],
                               stdout=subprocess.PIPE,stderr=subprocess.STDOUT,env=env,
                               text=True,errors="replace",bufsize=1,start_new_session=True)
    except OSError:
        window.destroy()
        raise
    window.title("UNO (2006) Easy Setup")
    window.resizable(False,False)
    body=ttk.Frame(window,padding=20); body.grid(sticky="nsew")
    ttk.Label(body,text="Setting up UNO (2006)").grid(row=0,column=0,sticky="w")
    status=tk.StringVar(value="Getting the Linux build tools ready…")
    ttk.Label(body,textvariable=status,wraplength=430).grid(row=1,column=0,sticky="w",pady=(10,8))
    bar=ttk.Progressbar(body,orient="horizontal",length=430,mode="determinate",maximum=100)
    bar.grid(row=2,column=0,pady=(0,10))
    ttk.Label(body,text="Building your copy may take a few minutes.").grid(row=3,column=0,sticky="w")
    events=queue.SimpleQueue()
    stopped=False
    result=False

    def push_lines():
        try:
            with logfile.open("w",encoding="utf-8") as log:
                for line in child.stdout:
                    log.write(line)
                    parsed=parse_progress(line)
                    if parsed: events.put(("progress",parsed))
        except OSError as error:
            events.put(("log_error",str(error)))
            try:
                # If the local log cannot be recorded, still drain stdout
                # so the setup process cannot hang on a full pipe.
                for line in child.stdout:
                    parsed=parse_progress(line)
                    if parsed: events.put(("progress",parsed))
            except OSError:
                pass
        finally:
            child.stdout.close()
            events.put(("exit",child.wait()))
    threading.Thread(target=push_lines,daemon=True).start()
 
    def stop():
        nonlocal stopped
        if child.poll() is None and not stopped and messagebox.askyesno(
            "Cancel UNO setup?", "Your current UNO installation will stay unchanged.",parent=window):
            stopped=True
            status.set("Canceling safely…")
            cancel.configure(state="disabled")
            try:
                os.killpg(child.pid,signal.SIGTERM)
            except ProcessLookupError:
                pass
    cancel=ttk.Button(body,text="Cancel",command=stop)
    cancel.grid(row=4,column=0,sticky="e",pady=(12,0))
    window.protocol("WM_DELETE_WINDOW",stop)

    def tick():
        nonlocal result
        while True:
            try: kind,value=events.get_nowait()
            except queue.Empty: break
            if kind=="progress" and not stopped:
                fraction,label=value
                bar["value"]=fraction*100
                status.set(label)
            if kind=="exit":
                result=value==0 and not stopped
                if not result and not stopped:
                    messagebox.showerror("UNO setup could not finish",
                        "The current installation was not changed. For more details, see:\n"+str(logfile),
                        parent=window)
                window.destroy()
                return
        window.after(100,tick)
    window.after(100,tick)
    window.mainloop()
    return result
