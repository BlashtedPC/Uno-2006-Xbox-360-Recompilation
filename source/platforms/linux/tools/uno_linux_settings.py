#!/usr/bin/env python3
"""Edit UNO's shared settings or open a game folder on SteamOS."""
import argparse
import decimal
import fcntl
import json
import math
import os
import re
import stat
import subprocess
import sys
import tempfile
import tomllib
from pathlib import Path
from uno_linux import DATA, BUNDLE, SETTINGS, DLC_MODS

MAX_BYTES = 1024 * 1024
KEY = re.compile(r"[A-Za-z0-9_.-]{1,80}/[A-Za-z0-9_-]{1,80}\Z")
TOK = r'''(?:"(?:[^"\\\r\n]|\\.)*"|'[^'\r\n]*'|[^# \t\r\n]+)'''
FOLDERS = {"settings": SETTINGS, "avatars": DATA/"Avatars", "dlc": DLC_MODS,
           "music": DATA/"Music", "logs": DATA/"logs", "saves": DATA/"userdata"}

def literal(raw):
    if not isinstance(raw, str) or len(raw) > 4096 or any(c in raw for c in "\r\n\x00"):
        raise ValueError("Invalid setting value.")
    if re.fullmatch(TOK, raw) is None:
        raise ValueError("Only a single setting value is allowed.")
    value = tomllib.loads("v=" + raw)["v"]
    if type(value) not in (str, bool, int, float) or (type(value) is float and not math.isfinite(value)):
        raise ValueError("Invalid setting value.")
    return value

def read(path):
    try:
        fd = os.open(path, os.O_RDONLY | os.O_CLOEXEC | os.O_NOFOLLOW | os.O_NONBLOCK)
    except FileNotFoundError:
        return None
    with os.fdopen(fd, "rb") as file:
        if not stat.S_ISREG(os.fstat(file.fileno()).st_mode):
            raise ValueError("The UNO profile is not a regular file.")
        content = file.read(MAX_BYTES+1)
    if len(content)>MAX_BYTES:
        raise ValueError("The UNO profile is too large.")
    return content

def parse(data):
    tree=tomllib.loads((data or b"").decode("utf-8-sig"));out={}
    def walk(node,scope=""):
        for k,v in node.items():
            if isinstance(v,dict):walk(v,scope+"."+k if scope else k)
            elif type(v) in (str,bool,int,float):out[scope+"/"+k if scope else k]=v
    walk(tree);return out

def candidate(snapshot,changes):
    import copy
    text=(snapshot or b"").decode("utf-8-sig"); eol="\r\n" if "\r\n" in text else "\n"
    tree=tomllib.loads(text);wanted=copy.deepcopy(tree)
    for full,raw in changes.items():
        if not KEY.fullmatch(full):raise ValueError("Invalid scoped setting key.")
        scope,key=full.split("/",1);value=literal(raw);node=wanted
        for part in scope.split("."):
            node=node.setdefault(part,{})
            if not isinstance(node,dict):raise ValueError("Setting scope collides with a scalar.")
        if key in node and type(node[key]) not in (str,bool,int,float):raise ValueError("Setting is not a scalar.")
        node[key]=value
        # Change one complete scalar line only; prove no unrelated parsed value changed.
        current=tomllib.loads(text);expected=copy.deepcopy(current);d=expected
        for part in scope.split("."):d=d.setdefault(part,{})
        if key in d and type(d[key]) is type(value) and d[key]==value:continue
        old=key in d;d[key]=value
        if old:
            pattern=re.compile(rf"(?m)^[ \t]*{re.escape(key)}[ \t]*=[ \t]*(?P<value>{TOK})[ \t]*(?:#[^\r\n]*)?(?=\r?$)")
            for match in pattern.finditer(text):
                a,b=match.span("value");changed=text[:a]+raw+text[b:]
                try:match_ok=tomllib.loads(changed)==expected
                except tomllib.TOMLDecodeError:match_ok=False
                if match_ok:text=changed;break
            else:raise ValueError(f"Could not safely replace {full}.")
        else:
            header=re.compile(r"(?m)^\s*\["+re.escape(scope)+r"\][ \t]*(?:#[^\r\n]*)?\r?$")
            h=header.search(text)
            if h:
                following=re.search(r"(?m)^[ \t]*\[",text[h.end():]);pos=h.end()+following.start() if following else len(text)
                text=text[:pos].rstrip("\r\n")+eol+f"{key} = {raw}"+eol+text[pos:]
            else:text=text.rstrip("\r\n")+eol+eol+f"[{scope}]"+eol+f"{key} = {raw}"+eol
            if tomllib.loads(text)!=expected:raise ValueError(f"Could not safely add {full}.")
    if tomllib.loads(text)!=wanted:raise ValueError("Scoped settings verification failed.")
    return text.encode("utf-8")

def save(path, snapshot, changes):
    if not changes:
        return
    replacement = candidate(snapshot, changes)
    path.parent.mkdir(parents=True, exist_ok=True)
    fd = os.open(path.parent/"settings-v2.lock",
                 os.O_CREAT | os.O_RDWR | os.O_NOFOLLOW | os.O_CLOEXEC | os.O_NONBLOCK, 0o600)
    with os.fdopen(fd, "rb+") as lock:
        if not stat.S_ISREG(os.fstat(lock.fileno()).st_mode):
            raise ValueError("The UNO profile lock is not a regular file.")
        try:
            fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
        except BlockingIOError:
            raise ValueError("Another UNO settings editor is saving. Try again.") from None
        if read(path) != snapshot:
            raise ValueError("Settings changed in another editor. Reopen UNO Settings and try again.")
        if replacement == snapshot:
            return
        with tempfile.NamedTemporaryFile("wb", dir=path.parent, prefix=".uno-settings-", delete=False) as tmp:
            staging = Path(tmp.name)
            try:
                tmp.write(replacement)
                tmp.flush()
                os.fsync(tmp.fileno())
                os.replace(staging, path)
            finally:
                staging.unlink(missing_ok=True)
        parent_fd = os.open(path.parent, os.O_DIRECTORY | os.O_RDONLY | os.O_CLOEXEC)
        try:
            os.fsync(parent_fd)
        finally:
            os.close(parent_fd)

def definitions():
    return json.loads((BUNDLE/"recomplauncher.json").read_text(encoding="utf-8"))["settings"]

def defaults_for(row):
    if "bindings" in row:
        return {key: json.dumps(value, ensure_ascii=False) for key,value in row["defaults"].items()}
    return row["defaults"].copy()

def scalar(raw):
    return json.dumps(raw, ensure_ascii=False) if isinstance(raw,str) else json.dumps(raw, allow_nan=False)

def available(row, draft):
    return all(key in draft and literal(draft[key]) == literal(condition)
               for key,condition in row.get("when",{}).items())

def edits_for(row, value):
    if "choices" in row:
        match = [c for i,c in enumerate(row["choices"],1)
                 if value.casefold() == c["label"].casefold() or value == str(i)]
        if len(match) != 1: raise ValueError("Choose one of the listed options.")
        return match[0]["set"]
    if "slider" in row:
        slider = row["slider"]
        try:
            v = decimal.Decimal(value); lo = decimal.Decimal(str(slider["min"]))
            hi = decimal.Decimal(str(slider["max"])); step=decimal.Decimal(str(slider["step"]))
            good = v.is_finite() and lo<=v<=hi and (v-lo)%step==0
        except decimal.DecimalException:
            good = False
        if not good:
            raise ValueError(f"Enter a number from {slider['min']} to {slider['max']} in steps of {slider['step']}.")
        return {slider["key"]:format(v,"f")}
    raise ValueError("Use --binding KEY KEYS for keyboard and mouse bindings.")

def binding_for(row, key, keys):
    bind=row["bindings"]; sep=bind["separator"]
    tokens=[s.strip() for s in keys.split(sep)] if keys.strip() else []
    if (len(tokens)>bind["max"] or len(set(tokens))!=len(tokens)
            or any(not re.fullmatch(r"[A-Za-z0-9 _+.\-/]{1,35}", tok) for tok in tokens)):
        raise ValueError(f"Enter up to {bind['max']} distinct key names, separated by {sep!r}.")
    return {key:json.dumps(sep.join(tokens))}

def changed(draft, initial):
    return {key:val for key,val in draft.items()
            if literal(val)!=literal(initial[key]) or type(literal(val)) is not type(literal(initial[key]))}

def open_folder(name):
    p=FOLDERS[name]
    if name=="settings":
        p.parent.mkdir(parents=True,exist_ok=True)
        try: p.touch(mode=0o600,exist_ok=False)
        except FileExistsError: pass
    else: p.mkdir(parents=True,exist_ok=True)
    subprocess.run(["xdg-open",str(p)],check=True)

def describe(row, draft):
    existing = {k:literal(draft[k]) for k in defaults_for(row)}
    for choice in row.get("choices",[]):
        if all(existing[k]==literal(v) for k,v in choice["set"].items()):
            return choice["label"]
    return "; ".join(f"{k}={v}" for k,v in existing.items())

def interactive(rows, draft, initial, defaults):
    while True:
        entries=[row for row in rows if available(row,draft)]
        print("\nUNO Settings")
        for i,row in enumerate(entries,1):
            print(f"{i:2}  {row['label']}: {describe(row,draft)}")
        print("S  Save settings   D  Restore defaults   F  Open folders   Q  Quit without saving")
        answer=input("> ").strip().casefold()
        if answer=="q": return False
        if answer=="s": return True
        if answer=="d":
            draft.update(defaults); print("Defaults selected. Save to apply.")
        elif answer=="f":
            print("Folders: " + ", ".join(FOLDERS))
            selected=input("Open which folder? ").strip().casefold()
            if selected in FOLDERS: open_folder(selected)
        elif answer.isdecimal() and 1<=int(answer)<=len(entries):
            row=entries[int(answer)-1]
            print(row.get("help",""))
            try:
                if "bindings" in row:
                    actions=row["bindings"]["actions"]
                    for i,action in enumerate(actions,1):
                        print(f"{i}  {action['label']}: {literal(draft[action['key']])}")
                    a=input("Action number (blank to cancel): ").strip()
                    if a.isdecimal() and 1<=int(a)<=len(actions):
                        k=actions[int(a)-1]["key"]
                        draft.update(binding_for(row,k,input("Key names, comma-separated (empty clears): ")))
                else:
                    for i,c in enumerate(row.get("choices",[]),1):
                        print(f"{i}  {c['label']}")
                    v=input("New value (blank to cancel): ").strip()
                    if v: draft.update(edits_for(row,v))
            except ValueError as e:
                print(e)

def restart_labels(rows, updates):
    return [row["label"].removesuffix(" (restart required)") for row in rows
            if row["label"].endswith(" (restart required)") and updates.keys() & row["defaults"].keys()]

def graphical(rows, draft, initial, defaults, snapshot):
    """Return False for no display (use terminal), True if a window was used."""
    if not os.environ.get("DISPLAY"):
        return False
    try:
        import tkinter as tk
        from tkinter import ttk,messagebox
    except ImportError:
        return False
    try:
        root=tk.Tk()
    except tk.TclError:
        return False
    root.title("UNO Settings")
    root.minsize(600,460)
    top=ttk.Frame(root,padding=12)
    top.pack(fill=tk.BOTH,expand=True)
    tabs=ttk.Notebook(top)
    tabs.pack(fill=tk.BOTH,expand=True)
    groups={}
    content={}
    pieces=[]
    for row in rows:
        group=row["group"]
        if group in content: continue
        outer=ttk.Frame(tabs)
        tabs.add(outer,text=group)
        canvas=tk.Canvas(outer,highlightthickness=0)
        scroll=ttk.Scrollbar(outer,orient=tk.VERTICAL,command=canvas.yview)
        canvas.configure(yscrollcommand=scroll.set)
        scroll.pack(side=tk.RIGHT,fill=tk.Y)
        canvas.pack(side=tk.LEFT,fill=tk.BOTH,expand=True)
        inner=ttk.Frame(canvas,padding=12)
        box_id=canvas.create_window((0,0),window=inner,anchor=tk.NW)
        inner.bind("<Configure>",lambda e,c=canvas: c.configure(scrollregion=c.bbox("all")))
        canvas.bind("<Configure>",lambda e,c=canvas,w=box_id: c.itemconfigure(w,width=e.width))
        canvas.bind("<MouseWheel>",lambda e,c=canvas: c.yview_scroll(-1 if e.delta>0 else 1,"units"))
        content[group]=inner
        groups[group]=[]
    status=tk.StringVar(value="Settings marked restart required take effect after reopening UNO.")
    def refresh_visibility():
        for row,block,variable,kind in pieces:
            if available(row,draft): block.grid()
            else: block.grid_remove()
    def apply_choice(row,index):
        if index<0:return
        draft.update(row["choices"][index]["set"])
        refresh_visibility()
    for row in rows:
        parent=content[row["group"]]
        slot=len(groups[row["group"]])
        groups[row["group"]].append(row["id"])
        parent.columnconfigure(0,weight=1)
        block=ttk.Frame(parent,padding=(0,8))
        block.grid(row=slot,column=0,sticky="ew")
        block.columnconfigure(0,weight=1)
        ttk.Label(block,text=row["label"]).grid(row=0,column=0,sticky="w")
        if row.get("help"):
            ttk.Label(block,text=row["help"],wraplength=440).grid(row=1,column=0,sticky="w",pady=(2,4))
        if "choices" in row:
            var=tk.StringVar(value=describe(row,draft))
            control=ttk.Combobox(block,textvariable=var,state="readonly",width=36,
                                values=[c["label"] for c in row["choices"]])
            control.grid(row=2,column=0,sticky="w")
            control.bind("<<ComboboxSelected>>",lambda e,r=row,c=control:apply_choice(r,c.current()))
            pieces.append((row,block,var,"choice"))
        elif "slider" in row:
            d=row["slider"]
            var=tk.StringVar(value=str(literal(draft[d["key"]])))
            ttk.Spinbox(block,textvariable=var,width=14,from_=d["min"],to=d["max"],
                        increment=d["step"]).grid(row=2,column=0,sticky="w")
            pieces.append((row,block,var,"slider"))
        else:
            keys={}
            for idx,action in enumerate(row["bindings"]["actions"],2):
                rr=ttk.Frame(block)
                rr.grid(row=idx,column=0,sticky="ew",pady=2)
                ttk.Label(rr,text=action["label"],width=25).pack(side=tk.LEFT)
                key=action["key"]
                keys[key]=tk.StringVar(value=literal(draft[key]))
                ttk.Entry(rr,textvariable=keys[key],width=25).pack(side=tk.LEFT)
            pieces.append((row,block,keys,"binding"))
    refresh_visibility()
    def restore():
        draft.update(defaults)
        for row,_block,var,kind in pieces:
            if kind=="choice": var.set(describe(row,draft))
            elif kind=="slider": var.set(str(literal(draft[row["slider"]["key"]])))
            else:
                for key,widget in var.items(): widget.set(literal(draft[key]))
        refresh_visibility()
        status.set("Defaults selected. Save Settings to keep them.")
    def commit():
        try:
            pending=draft.copy()
            for row,_block,var,kind in pieces:
                if not available(row,pending): continue
                if kind=="slider": pending.update(edits_for(row,var.get()))
                elif kind=="binding":
                    for key,widget in var.items(): pending.update(binding_for(row,key,widget.get()))
            updates=changed(pending,initial)
            restart=restart_labels(rows,updates)
            if restart and not messagebox.askyesno("Restart required",
                  "These settings take effect after you restart UNO:\n\n"+"\n".join(restart)+
                  "\n\nSave them now?",parent=root): return
            save(SETTINGS,snapshot,updates)
        except (ValueError,OSError) as error:
            messagebox.showerror("Settings were not saved",str(error),parent=root)
            return
        root.destroy()
    footer=ttk.Frame(top,padding=(0,10,0,0))
    footer.pack(fill=tk.X)
    ttk.Label(footer,textvariable=status).pack(fill=tk.X,pady=(0,8))
    folder=ttk.Menubutton(footer,text="Open Folder")
    submenu=tk.Menu(folder,tearoff=False)
    def open_folder_ui(name):
        try: open_folder(name)
        except (OSError,subprocess.SubprocessError):
            messagebox.showerror("Could not open folder",str(FOLDERS[name]),parent=root)
    for key in ("avatars","dlc","music","logs","saves"):
        submenu.add_command(label="DLC/Mods" if key == "dlc" else key.capitalize(),command=lambda name=key:open_folder_ui(name))
    folder.configure(menu=submenu);folder.pack(side=tk.LEFT)
    ttk.Button(footer,text="Restore Defaults",command=restore).pack(side=tk.LEFT,padx=8)
    ttk.Button(footer,text="Save Settings",command=commit).pack(side=tk.RIGHT)
    ttk.Button(footer,text="Cancel",command=root.destroy).pack(side=tk.RIGHT,padx=8)
    root.mainloop()
    return True

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    folders=tuple(FOLDERS)
    parser.add_argument("--open", choices=folders)
    parser.add_argument("--path", choices=folders)
    parser.add_argument("--list", action="store_true")
    parser.add_argument("--set", metavar=("ID","CHOICE"), nargs=2, action="append", default=[])
    parser.add_argument("--binding", metavar=("KEY","KEYS"), nargs=2, action="append", default=[])
    parser.add_argument("--defaults",action="store_true")
    parser.add_argument("--accept-restart",action="store_true",
                        help="Acknowledge that all marked changes take effect after restarting UNO.")
    args=parser.parse_args()
    if args.path: print(FOLDERS[args.path]); return
    if args.open: open_folder(args.open); return
    rows=definitions()
    defaults={k:v for row in rows for k,v in defaults_for(row).items()}
    snapshot=read(SETTINGS)
    saved=parse(snapshot)
    initial={k:(scalar(saved[k]) if k in saved else v) for k,v in defaults.items()}
    draft=initial.copy()
    by_id={row["id"]:row for row in rows}
    by_binding={a["key"]:row for row in rows if "bindings" in row for a in row["bindings"]["actions"]}
    if args.defaults or args.set or args.binding:
        if args.defaults: draft.update(defaults)
        for id_,val in args.set:
            row=by_id.get(id_)
            if not row or not available(row,draft): raise ValueError(f"Setting {id_!r} is not available.")
            draft.update(edits_for(row,val))
        for key,keys in args.binding:
            row=by_binding.get(key)
            if not row or not available(row,draft): raise ValueError(f"Binding {key!r} is not available.")
            draft.update(binding_for(row,key,keys))
    elif not args.list and graphical(rows,draft,initial,defaults,snapshot):
        return
    elif args.list or not sys.stdin.isatty():
        for row in rows:
            if available(row,draft): print(f"{row['id']}: {row['label']}: {describe(row,draft)}")
        return
    elif not interactive(rows,draft,initial,defaults):
        return
    updates=changed(draft,initial)
    restart=restart_labels(rows,updates)
    if restart and not args.accept_restart:
        print("Restart required for: " + ", ".join(restart), file=sys.stderr)
        if not sys.stdin.isatty():
            raise ValueError("Nothing was saved. Use --accept-restart to acknowledge.")
        if input("Save these changes anyway? [y/N] ").strip().lower() not in ("y","yes"):
            print("No changes saved.");return
    save(SETTINGS,snapshot,updates)
    print("Settings saved." if updates else "No changes to save.")

if __name__=="__main__":
    try: main()
    except EOFError: sys.exit("UNO Settings: No changes saved.")
    except (OSError, ValueError, subprocess.CalledProcessError) as error:
        sys.exit(f"UNO Settings: {error}")
