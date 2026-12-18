# Author UI Preview

Use the same desktop Runner and existing Canvas for a project-wide list of UI screens and presentation-only fixtures. No game/editor asset copy, no new GUI library, and no extra runtime scripting language.

```powershell
waterengine_runner --game my-game --ui-preview
waterengine_runner --game my-game --ui-preview --ui-page settings --ui-state default --ui-language en
waterengine_runner --game my-game --ui-preview --ui-output existing-review-folder --ui-build project-revision
waterengine_runner --game my-game --ui-preview --ui-page settings --headless --ticks 2
```

- **Catalogue:** click a screen, group pages from the same workflow, or browse the next catalogue group. The catalogue does not open every scene or generate thumbnails on startup. Use the top-right **中文 / English** buttons (plus **日本語** when registered) to change the preview controls and directory labels. The active button is highlighted.
- **Detail:** Left/Right changes page, Up/Down changes fixture, R changes language, Esc returns to the catalogue and its language buttons. To keep comparisons accurate, the preview never paints these tool buttons over the game page. F7 cycles desktop viewport sizes. F6 toggles touch presentation for projects with a registered touch layout, or use `--mobile-touch-preview` to start in touch mode. It is not Android device verification. Optional per-page `touch_mode` values `versus`, `practice` or `online` draw the project's real touch controls without starting a match. Preview audio and the FPS badge are off by default.
- **Feedback:** F8 copies current page/state/language, layout ID, pixel dimensions and supplied build label. F9 saves one PNG under the explicit existing `--ui-output` directory and copies the same metadata. No readback on other frames. When the review controls and the game use different languages, the copied language fields show both. A build label is author-supplied, not a source attestation.
- **Isolation:** native module launch, direct/relay networking, battle replays, and an explicit save directory are rejected. The host doesn't configure any save root in this mode, doesn't execute gameplay requests, and ignores author window setting transactions. Project JSON reads and approved assets are still available. Only the explicit output directory and clipboard receive requested feedback. Ordinary project launch doesn't load any preview catalogue, or this shell.
- **Platform:** the visual shell uses the Windows desktop Runner; headless mode tests registration and callback logic without producing screenshots. `author-ui-preview-v1` in `--build-info` identifies this entry point. The separate bilingual tool controls and fallback are advertised as author-ui-language-v1. Do not treat a synthetic fixture as proof that a real match/online state was reached.

## Register an actual page

Put `authoring/ui_preview.json` in the project; it is only read in preview mode. No editor format is needed.

```json
{
  "schema": 1,
  "locales": ["en"],
  "pages": [
    {"id":"settings","label":"Settings","group":"Menus",
     "states":[{"id":"default","label":"Default"},{"id":"confirm","label":"Resolution Confirmation"}]}
  ]
}
```

IDs are lowercase ASCII letters, digits, underscores and hyphens, 1–48 bytes; page IDs and each page's state IDs must be unique. A catalogue has 1–80 pages and each page 1–16 states; if states are omitted there is one `default` state. Labels and optional group are 1–96 bytes of printable text, or localized objects with an English fallback key. Supported locale IDs are `en`, `zh`, and `ja`, with English as the default when omitted. These locales are the game content languages passed to the page callback. If the catalogue buttons or R select an unregistered content language, only the tool changes: the game retains its last supported language. The catalogue footer reports the game language. There is no automatic translation of the game itself. A requested unknown page, state or unsupported locale is rejected. `--ui-state` requires `--ui-page`; invalid input doesn't fall back to another screen. The optional `authoring/ui_preview.lua` is loaded only with the `author-ui-adapter-v1` host. Its text is appended to the flow script (or the entry script in a flowless project) in the same Lua lexical scope, before loading the catalogue. Keep the normal chunk's body free of a top-level terminal `return` if you use this path. Otherwise the usual flow or entry script may directly implement `on_author_ui_preview(page, fixture, language, frame, input)`. It should call the same page rendering function as normal flow, with isolated representative state. If reusing the ordinary update, save its original function in a local before the preview shell replaces the global callback; pass drawing-only inputs. The host does not call the ordinary `on_runner_update` in the catalogue. In detail, only the registered project callback draws its scene; use only preview input supplied in `AuthorUiInput` (no normal activation/network effects). Returning explicit `false` rejects the fixture. Do not draw a separate imitation UI or register an unfinished route as verified.

Example: [minimal independent project](../templates/lua-game/examples/ui_preview). Automated `runner.author_ui_preview` checks normal launch, index, real page state, duplicate/invalid catalog ids, bad state, and save/native refusal.
