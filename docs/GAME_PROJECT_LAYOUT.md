# Game project layout

The Runner loads the project selected by --game and reads game.json there.
The manifest's entry_script, flow_script and match_recipe.script may be
any .lua file inside the selected project, such as lua/main.lua,
scripts/main.lua, or main.lua. The engine does not discover or execute
scripts merely because they are present.

Paths use forward slashes and are relative to game.json. Absolute paths,
parent-directory components, and resolved paths escaping the selected
project are rejected. Existing scripts/ projects and the stock template
remain valid without changes. Native module discovery is unchanged and
does not load code from the game project.

The Windows packager keeps the declared layout and checks Lua files in
the entire author content tree rather than only in a scripts/ directory.
Pass a content-only tree to the packager, not a whole development repo
with private sources or tool outputs.

For the default desktop icon and a project-specific window icon, see
[Windows branding](WINDOWS_BRANDING.md).
