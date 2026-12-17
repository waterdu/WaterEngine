# JSON Inspector in Animation Workspace

Open a WaterEngine project, then choose **JSON Inspector… → Open JSON…**. The
tool shows the structure and JSON Pointer paths of any local project JSON
(up to 4 MiB). Unknown values, including decimal/exponent values, are visible
but not editable without a project-defined rule. It never executes contents.

Schema 1 is an optional project-owned `json_authoring.json` beside `game.json`.
Paths are relative to the selected project; outside paths and redirected
schema files are rejected. The file defines authoring UI constraints, not the
runtime's schema or game rules:

```json
{
  "schema": 1,
  "documents": {
    "data/moves.json": {
      "fields": [
        {
          "path": "/moves/*/damage",
          "type": "integer",
          "label": "Base damage",
          "unit": "HP",
          "min": 1,
          "max": 1000,
          "guard": "id",
          "equals": "basic"
        },
        {
          "path": "/loadout/attack",
          "type": "reference",
          "label": "Attack style",
          "file": "data/attack_styles.json",
          "keys": "/styles"
        }
      ]
    }
  }
}
```

- Integer controls use explicit ranges; a wildcard matches one path segment.
  Optional `guard`/ `equals` restricts a rule to a sibling string identifier.
  A `default` can show an absent, exact integer field using a known runtime
  default; the field is added only if the user explicitly applies a changed
  value. Default creation may only add object fields, not arbitrary arrays.
- References list approved keys from the nominated JSON object. Drag to a
  field of the same collection, or double-click to stage for the current
  field. Optional `allow` restricts IDs; `asset_suffix` requires the collection
  value to reference an existing local asset; `require_file` supports a
  project-local path with `{id}` that must exist.
- Optional `ordered` arrays of sibling path patterns check strictly increasing
  timing values before Apply. Project logic can still impose further gameplay
  constraints. This UI never changes gameplay calculations or starts Python,
  Lua, or an external process in response to a JSON value.
- Diff and Undo operate on staged changes. Apply rechecks source content and
  the schema before atomic replacement, preserves unknown tokens/whitespace,
  and reads back the result. Do not Apply while another editor is simultaneously
  saving the same document. The next game load reads the new values.

Standalone verification: configure the Inspector build with
`-DWATERENGINE_INSPECTOR_AUTHOR_TESTS=ON` and run CTest
`inspector.json_document`. It covers browsing a document with decimal values,
reference type checks, stage/undo, ordering, default insertion, concurrent
source-change refusal, and preserving untouched fields.
