# Optional Blender animation authoring

`animation_authoring.py` is an offline Blender 4.5 panel. It does not install
extensions or enter the Engine Runner or game build. A trusted, local
launcher can load it with an explicit data-only profile and invoke `start()`.
Always open the saved editable copy with `--disable-autoexec` and
`--offline-mode`. Do not use a script path stored in an asset or scene.

A minimal profile for a quaternion-animation fixture with one armature, a
bone named `Forearm` and active action named `Edit`:

```json
{
  "schema": 1,
  "editable_action": "Edit",
  "joints": [["Forearm", "Forearm"]],
  "limits": {"Forearm": {"x": [0, 110]}},
  "groups": {"ARM": ["Forearm"]}
}
```

The angles above are an example for one calibrated fixture, not default
human limits. Add wrist/finger and attachment data only after verifying the
actual rest axes and source motion. Guards affect local FK rotation, not IK,
ground-aware foot locking, collisions, or arbitrary shape editing. Smooth
Between Frames replaces only selected rotation keys within a confirmed
range and requires keyed endpoints.

For a standalone comparison export, prepare a saved copy with distinct
reference and active edit action slots and an already-created, private
output directory. The worker opens the scene in a new background Blender
process, writes a single GLB, and never saves the source:

```powershell
blender --background --factory-startup --disable-autoexec --offline-mode `
  EditCopy.blend --python-exit-code 3 --python tools/blender/export_animation_preview.py -- `
  --out PrivateSandbox/compare.glb --reference Reference --edit Edit
```

Both actions must cover the scene range and retain the same skeleton. For
production-team checks, supply `--reference-proof` from the worker's
`action_fingerprint(action, slot)`, `--duration`, and optionally
`--socket <object> <bone>`. A failed reference proof is rejected before
export; a caller must treat a nonzero exit or absent success metadata as
failure and not activate the preview. Existing output files are rejected.
The worker is a visual-comparison engine component, not a source game
publishing tool. Studio-specific paths, clips, marker choices, and rig
profiles belong in the studio's private project.
