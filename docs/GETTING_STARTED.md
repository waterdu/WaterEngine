# WaterEngine 上手手册

[公开 API 总览](PUBLIC_API.md) · [项目目录约定](GAME_PROJECT_LAYOUT.md) · [模板说明](../templates/lua-game/README.md)

第一次做项目，从这个不依赖插件的最小例子开始。下文命令假定当前目录旁已有预构建 Windows Runner 和你创建的项目目录；如果使用现成 SDK，按其目录调整路径。

<a name="开始一个项目"></a>

## 开始一个项目

最小项目包含 `game.json` 和 `scripts/main.lua`。以下例子不需要 native 模块、GLB、编译器、Blender 或 Python：

~~~json
{
  "schema": 1,
  "id": "hello_water",
  "title": "Hello WaterEngine",
  "entry_script": "scripts/main.lua",
  "window": { "width": 1280, "height": 720 }
}
~~~

~~~lua
function on_sim_summary(state)
    assert(engine.set_hud_state(
        "Hello WaterEngine", "Lua project running", 1,
        "", 0, "", "", "", false))
end
~~~

用预构建 Windows Runner 启动：

~~~powershell
.\engine\waterengine_runner.exe --game .\hello-water --headless --ticks 3
.\engine\waterengine_runner.exe --game .\hello-water
~~~

在 `game.json` 加 `"flow_script": "scripts/flow.lua"` 后，流程脚本可在同一 Lua Host 定义 `on_runner_update(state,input)`，用来画页面和响应输入。入口脚本与流程脚本分开；不要在同一回调反复创建/请求资源。可直接参考 [Lua SDK 模板](../templates/lua-game/game.json) 和 [纯作者环境预览](../templates/atmosphere-preview/game.json)。

## 首次运行以后

- [给角色和对局接流程](API_LUA.md#对局请求与提示)：纯 Lua 先验菜单；真实对局需要兼容的原生提供方。
- [增加角色、灯光和关卡配置](API_PROJECT.md#json-配置)：从项目模板复制结构，换入自己有权限的资源。
- [用回放复现、出图或打包](API_RUNNER.md#windows-runner-与-sdk)：先从已有 Runner 查支持项；录图和计时是不同用途。
- [从源码构建引擎](SOURCE_BUILD.md)：这是引擎维护手册，不是编写第一个 Lua 项目的前置。
