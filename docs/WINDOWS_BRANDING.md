# WaterEngine on Windows

![WaterEngine mark](../tools/branding/water-engine.png)

The Windows desktop Runner embeds the WaterEngine icon in its executable
and uses it for the window by default. Existing projects and new games
made from the Lua template inherit it without adding any per-project file.

To use your own Windows window icon, ship an ICO under assets/ and set
window.icon in game.json. For example:

    "window": { "width": 1280, "height": 720, "icon": "assets/my-game.ico" }

Leave out icon to use WaterEngine branding. The packaged Runner retains
the embedded engine icon, and the project's override applies to the
window once launched. A .cmd file itself has the standard script icon;
a Windows shortcut can display a custom icon. This setting does not
replace Android launcher artwork.
