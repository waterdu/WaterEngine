"""Trusted local bridge from an explicit Animation Workspace Edit click.

The game and authoring registry supply only paths/data. No executable project
module or scene-embedded script is evaluated. Export never edits bindings;
a separate explicit confirmation in the Workspace is required to apply it.
"""
from hashlib import sha256
import json
import os
from pathlib import Path
import re
import runpy
import subprocess
import sys
import uuid

import bpy

TOOLS=Path(__file__).resolve().parent


def inside(root,user_path,suffix):
    rel=Path(user_path)
    if rel.is_absolute() or rel.drive or ".." in rel.parts or rel.suffix!=suffix:
        raise ValueError("Expected a project-relative "+suffix+" path.")
    p=(root/rel).resolve()
    if not p.is_relative_to(root) or not p.is_file():
        raise ValueError("Project file is missing or outside the project.")
    return p


def safe_folder(p):
    if p.is_symlink() or p.resolve()!=p:
        raise ValueError("Workspace output path must not be redirected.")
    p.mkdir(parents=True,exist_ok=True)
    return p


def document(path):
    def strict(items):
        result={}
        for k,v in items:
            if k in result:raise ValueError("Duplicate JSON key: "+k)
            result[k]=v
        return result
    if path.stat().st_size>4*1024*1024:raise ValueError("Oversized workspace document.")
    return json.loads(path.read_text(encoding="utf-8"),object_pairs_hook=strict)


class ProjectExport:
    clip_choices={}
    export_label="Export to Animation Workspace"
    return_to_workspace=True
    def __init__(self,root,game,id,anchor,profile,source_key=""):
        self.root=root;self.game=game;self.id=id;self.anchor=anchor;self.profile=profile
        self.source_key=source_key
        self.staged=root/"build"/"animation-workspace"
        self.proc=None;self.latest=[]

    def current_model(self):
        game=document(self.game)
        scene=document(inside(self.root,game["presentation"],".json"))
        ref=scene["characters"][self.id]["model"]
        p=inside(self.root,ref,".glb")
        if not p.is_relative_to(self.root/"assets"):
            raise ValueError("The production model must be a local asset GLB.")
        return ref,p

    def check_ready(self):
        if self.proc is not None:raise ValueError("An export is already running.")
        self.current_model()

    def begin(self,take,state):
        self.check_ready()
        if take.parent!=self.anchor.parent/"Animation Tool Saves" or not re.fullmatch(
                r"Animation Take [0-9a-f]{12}\.blend",take.name) or take.resolve()!=take:
            raise ValueError("Export only a version saved by this session.")
        ref,model=self.current_model()
        digest=sha256(model.read_bytes()).hexdigest()
        token=take.stem.rsplit(" ",1)[1]
        folder=safe_folder(self.staged)/token
        folder.mkdir()
        out=folder/"comparison.glb"
        p=self.profile
        cmd=[bpy.app.binary_path,"--background","--factory-startup","--disable-autoexec","--offline-mode",
             str(take),"--python-exit-code","3","--python",str(TOOLS/"export_animation_preview.py"),"--",
             "--out",str(out),"--reference",p["original_action"],"--edit",p["editable_action"]]
        if "reference_proof" in p:cmd+=["--reference-proof",p["reference_proof"]]
        if "duration" in p:cmd+=["--duration",str(p["duration"])]
        if "attachment" in p:cmd+=["--socket",p["attachment"]["object"],p["attachment"]["bone"]]
        with (folder/"export.log").open("xb") as log:
            self.proc=subprocess.Popen(cmd,stdout=log,stderr=subprocess.STDOUT,cwd=folder,
                creationflags=getattr(subprocess,"CREATE_NO_WINDOW",0))
        self.latest=[folder,token,ref,model,digest,out,take]
        if not bpy.app.background:
            bpy.app.timers.register(lambda:self.poll(state),first_interval=.35)

    def poll(self,state):
        if self.proc is None:return None
        code=self.proc.poll()
        if code is None:return .35
        self.proc=None
        folder,token,ref,model,digest,out,take=self.latest
        try:
            log=(folder/"export.log").read_text(encoding="utf8",errors="replace")
            if code or "WE_PREVIEW_META " not in log:raise ValueError("Blender worker failed. The edited .blend is saved.")
            if self.current_model()!=(ref,model) or sha256(model.read_bytes()).hexdigest()!=digest:
                raise ValueError("The base model changed during export. Reopen and export again.")
            merge=runpy.run_path(str(TOOLS/"append_animation_clip.py"))["append_clip"]
            version="Edited "+token
            dest=safe_folder(self.root/"assets"/"animation_versions")/(token+".glb")
            temp=dest.with_name(token+".tmp.glb")
            n=merge(model,out,self.profile["editable_action"],temp,version)
            if dest.exists():raise ValueError("Version name already exists.")
            temp.rename(dest)
            receipt={"schema":1,"character":self.id,"base":ref,"model":dest.relative_to(self.root).as_posix(),
                       "clip":version,"boneTracks":n}
            if self.source_key:
                tracked=safe_folder(self.root/".waterengine"/"animation-sources")/(token+".json")
                with tracked.open("x",encoding="utf8") as f:
                    json.dump({"schema":1,"character":self.id,"source":self.source_key,
                               "take":take.relative_to(self.root).as_posix()},f,ensure_ascii=False,indent=2)
            pending=self.staged/("latest-"+uuid.uuid4().hex+".tmp")
            pending.write_text(json.dumps(receipt,indent=2)+"\n",encoding="ascii")
            os.replace(pending,self.staged/"latest.json")
            state.status="Exported. In Animation Workspace, click Load exported clip."
            print("WE_WORKSPACE_CANDIDATE "+str(dest),flush=True)
        except (OSError,KeyError,ValueError,RuntimeError) as e:
            state.status=str(e)
            print("WE_WORKSPACE_EXPORT_BLOCKED "+str(e),flush=True)
        return None

    def open_last(self):
        raise ValueError("Return to Animation Workspace and select Load exported clip.")


def launch(game,id,clip):
    game=Path(game).resolve()
    if game.name!="game.json" or not game.is_file():raise ValueError("Open the workspace with game.json.")
    root=game.parent
    reg=document(inside(root,"animation_workspace.json",".json"))
    if reg["schema"]!=1:raise ValueError("Unsupported source index.")
    source_key=clip; expected=None
    if re.fullmatch(r"Edited [0-9a-f]{12}",clip):
        v=document(inside(root,".waterengine/animation-sources/"+clip.split()[1]+".json",".json"))
        if v["schema"]!=1 or v["character"]!=id:raise ValueError("Version source is for a different character.")
        source_key=v["source"];expected=inside(root,v["take"],".blend")
    source=reg["characters"][id]["sources"][source_key]
    anchor=inside(root,source["blend"],".blend")
    profile=document(inside(root,source["profile"],".json"))
    if expected and expected.parent!=anchor.parent/"Animation Tool Saves":
        raise ValueError("Version must be in the registered source save folder.")
    if Path(bpy.data.filepath).resolve()!=(expected or anchor) or profile["editable_action"]!=source["action"]:
        raise ValueError("The registered Blender source or action did not match.")
    bridge=runpy.run_path(str(TOOLS/"animation_authoring.py"),
                         init_globals={"PROFILE":profile,"PREVIEW":ProjectExport(root,game,id,anchor,profile,source_key)})
    bridge["start"](resume=expected is None,source_anchor=anchor)


if __name__=="__main__":
    launch(*sys.argv[sys.argv.index("--")+1:])
