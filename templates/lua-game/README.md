# WaterEngine Windows Lua 游戏模板

作者只改 Lua、JSON 和自有或已清权资产。使用预构建 SDK 不需要 CMake、Visual Studio、Python、Blender 或 Unity。

~~~powershell
.\engine\waterengine_runner.exe --game ".\templates\lua-game" --headless --ticks 3
.\engine\waterengine_runner.exe --game ".\templates\lua-game"
.\scripts\package_game.ps1 -GameDir ".\templates\lua-game" -BuildDir ".\engine" -OutDir ".\MyGame-win-x64" -SkipLuaCheck -VerifyGraphics
~~~

包中双击 Run.cmd。engine、game、notices 分目录；RELEASE_MANIFEST.json 记录逐文件哈希。目标目录必须不存在。GUI 要求 Windows x64 和 OpenGL 驱动。

game.json schema 1 声明 id、title、entry_script、window。纯 Lua 模板不需要插件；受控插件在 engine/plugins，并要求启动显式 --native。原生项目的 flow_script、presentation、match_catalog 都是可选项目内文件。开发者可用 --headless 或 --desktop-smoke 检查，不需要把代码构建工具放进作者目录。

SDK 中 tools/lua_defs 是 LuaLS 声明；tools/blender/export_static_glb.py 仅供 Blender 离线导出，不进入玩家包。自行构建引擎时启用 WATERENGINE_SCRIPT=ON 和 WATERENGINE_DESKTOP=ON，打包时传 -RuntimeRedistDir 指向官方 x64 CRT，已打包 SDK 则不需要再指定。


## 可选 UI 组件模板

Runner 不加载 `require`、`package`、`dofile` 或 `loadfile`。要用
`scripts/ui_components.lua`，将它作为源代码前缀，与自己的流程源文件合成一个
`flow_script`。生成的文件只是 Lua，按原方式打包，无需工具链或额外运行时能力。

~~~powershell
$prefix = [IO.File]::ReadAllText((Resolve-Path ./templates/lua-game/scripts/ui_components.lua))
$body = [IO.File]::ReadAllText((Resolve-Path ./my-game/scripts/flow_author.lua))
$target = Join-Path (Resolve-Path ./my-game/scripts) 'flow.lua'
[IO.File]::WriteAllText($target, $prefix + "`n" + $body, [Text.UTF8Encoding]::new($false))
~~~

在 `game.json` 设置 `"flow_script":"scripts/flow.lua"`。保留作者源文件，在改动后重新合成；
别把生成的 `flow.lua` 作为下一次输入。

~~~lua
local rows = {{id=1,label="Start"}, {id=2,label="Settings"}}
local focused = 1
function on_runner_update(state, input)
    focused = WEUI.focus(input, rows, focused) or focused
    local id = WEUI.activation(input, rows, focused)
    if id == 2 then
        -- Switch screens once. Do not also consume input.menu_item.
    end
    local commands = {}
    WEUI.list(commands, rows, {x=32,y=32,w=280,row_height=44,focused=focused})
    WEUI.progress(commands,{x=32,y=144,w=280,h=16,value=0.5})
    assert(WEUI.submit(engine.set_ui_frame,commands))
end
~~~

`WEUI.submit` 可在未知图片或旧 Runner 拒绝图片命令时尝试再提交一次文字版。
图像旁应保留文字；不要依赖降级逻辑去纠正坐标或颜色错误。已登记、无法解码的
图片则由平台绘制层回退。
