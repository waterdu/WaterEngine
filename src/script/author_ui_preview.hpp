#pragma once
#include <string_view>
namespace waterengine::runner {
// This shell belongs to the authoring host, never to a shipped gameplay script.
inline constexpr std::string_view author_ui_shell=R"WE_AUTHOR_UI(
local boot=assert(__we_ui_boot)
__we_ui_boot=nil
local path="authoring/ui_preview.json"
local catalog,reason=engine.read_json_table(path)
assert(type(catalog)=="table" and catalog.schema==1, "authoring/ui_preview.json: expected schema 1 ("..tostring(reason)..")")
local pages=assert(catalog.pages,"author UI: missing pages")
local languages=catalog.locales or {"en"}
local function id(x) return type(x)=="string" and #x<=48 and x:match("^[a-z0-9_-]+$")~=nil end
local function label(x) return type(x)=="string" and #x>0 and #x<=96 and not x:find("[%c]") end
local function map_label(x)
    if label(x) then return true end
    if type(x)~="table" or not label(x.en) then return false end
    for k,v in pairs(x) do if type(k)~="string" or not label(v) then return false end end
    return true
end
local function array(v,n)
    if type(v)~="table" or #v<1 or #v>n then return false end
    for k in pairs(v) do if math.type(k)~="integer" or k<1 or k>#v then return false end end
    return true
end
assert(array(pages,80) and array(languages,8),"author UI: expected 1..80 pages and 1..8 locales")
local supported={en=true,zh=true,ja=true}
local touch_modes={versus=1,practice=2,online=3}
local used={}
for _,l in ipairs(languages) do
    assert(type(l)=="string" and supported[l] and not used[l],"author UI: invalid or duplicate locale")
    used[l]=true
end
used={}
local function fixture_default()
    return {{id="default",label="Default"}}
end
for _,p in ipairs(pages) do
    assert(type(p)=="table" and id(p.id) and not used[p.id] and map_label(p.label) and
        (p.group==nil or map_label(p.group)) and (p.touch_mode==nil or touch_modes[p.touch_mode]),
        "author UI: invalid or duplicate page / touch_mode")
    used[p.id]=true
    local states=p.states or fixture_default()
    assert(array(states,16),"author UI: expected 1..16 states per page")
    local seen={}
    for _,s in ipairs(states) do
        assert(type(s)=="table" and id(s.id) and map_label(s.label) and not seen[s.id],
            "author UI: invalid or duplicate state")
        seen[s.id]=true
    end
    p.states=states
end
local page,state,lang,bank=1,1,1,0
local showing=boot.page~=""
if showing then
    for n,p in ipairs(pages) do if p.id==boot.page then page=n;break end end
    assert(pages[page].id==boot.page, "author UI: unknown page "..boot.page)
    if boot.state~="" then
        for n,s in ipairs(pages[page].states) do if s.id==boot.state then state=n;break end end
        assert(pages[page].states[state].id==boot.state, "author UI: unknown state "..boot.state)
    end
end
if boot.locale~="" then
    for n,l in ipairs(languages) do if l==boot.locale then lang=n;break end end
    assert(languages[lang]==boot.locale,"author UI: unsupported locale "..boot.locale)
end
local draw_page=assert(type(on_author_ui_preview)=="function" and on_author_ui_preview,
    "author UI: missing project callback on_author_ui_preview(page,state,locale,frame,input)")
-- The catalogue may be bilingual even when the game's own text isn't.
local tool_language=languages[lang]
local language_choices,registered={},{ }
for n,l in ipairs(languages) do
    language_choices[#language_choices+1]=l
    registered[l]=n
end
for _,l in ipairs({"zh","en"}) do
    if not registered[l] then language_choices[#language_choices+1]=l end
end
local function choose_language(locale)
    tool_language=locale
    lang=registered[locale] or lang
end
local function next_language()
    for n,l in ipairs(language_choices) do
        if l==tool_language then
            choose_language(language_choices[n % #language_choices + 1]);return
        end
    end
end
local function t(x) return type(x)=="table" and (x[tool_language] or x.en) or x end
local last=""
local function review_label(prefix)
    local label=prefix.." | "..languages[lang]
    if languages[lang]~=tool_language then label=label.." | tool "..tool_language end
    __we_ui_preview_label=label
    if label~=last then last=label;print("WATERENGINE_UI_PREVIEW "..label) end
end
local function wrap(n,count) return (n-1)%count+1 end
local batch=20
local num_banks=math.ceil(#pages/batch)
local function box(cmd,x,y,w,h,c,action)
    cmd[#cmd+1]={kind=action and "button" or "rect",id=action,x=x,y=y,w=w,h=h,color=c,radius=8}
end
local function words(cmd,x,y,w,h,sz,s,c)
    cmd[#cmd+1]={kind="text",x=x,y=y,w=w,h=h,size=sz,text=s,overflow="ellipsis",color=c}
end
local function button(cmd,x,y,w,h,n,s,active)
    box(cmd,x,y,w,h,active and "#347389FF" or "#213D4BFF",n)
    words(cmd,x+12,y,w-22,h,17,s,"#E5F5FFFF")
end
local function index_view(input)
    local max_i=math.min(#pages-bank*batch,batch)
    local a=input.ui_event
    local hit=a and a.kind==3 and a.id or input.menu_item or (input.confirm and 1 or nil)
    if hit and hit>=1 and hit<=max_i then
        page,state,showing=bank*batch+hit,1,true;return false
    end
    if hit==220 or input.left then bank=(bank-1)%num_banks end
    if hit==221 or input.right then bank=(bank+1)%num_banks end
    if hit==222 then choose_language("zh")
    elseif hit==223 then choose_language("en")
    elseif hit==224 and registered.ja then choose_language("ja")
    elseif input.restart then next_language() end
    max_i=math.min(#pages-bank*batch,batch)

    local c={}
    box(c,0,0,1280,720,"#0C1924FF")
    local zh=tool_language=="zh"
    local ja=tool_language=="ja"
    words(c,38,20,850,54,40,zh and "游戏界面总览" or ja and "ゲーム画面一覧" or "Game UI Preview","#F4FAFFFF")
    words(c,39,82,1190,35,19, zh and "点开正式界面。这里是离线预览，不修改玩家存档。" or
        ja and "ゲーム本番と同じ画面をオフラインで確認。" or "Official game UI. Authoring preview only. Offline; player saves are disabled.","#ACCBD6FF")
    button(c,registered.ja and 889 or 1000,28,110,40,222,"中文",zh)
    button(c,registered.ja and 1007 or 1118,28,110,40,223,"English",tool_language=="en")
    if registered.ja then button(c,1125,28,105,40,224,"日本語",ja) end
    for n=1,max_i do
        local p=pages[bank*batch+n]
        local x=38+((n-1)%4)*302
        local y=138+((n-1)//4)*85
        box(c,x,y,283,71,"#1B3242FF",n)
        words(c,x+14,y+4,251,24,13,string.format("%02d  /  %s",bank*batch+n,t(p.group or "UI")),"#83CDDDFF")
        words(c,x+14,y+27,251,39,18,t(p.label),"#F1F6FCFF")
    end
    button(c,39,587,208,44,220, zh and "上组" or ja and "前グループ" or "Previous group")
    button(c,257,587,208,44,221,zh and "下组" or ja and "次グループ" or "Next group")
    local content=languages[lang]
    local content_name=({en="English",zh="中文",ja="日本語"})[content]
    local language_caption=(zh and "游戏画面语言：" or ja and "ゲーム内の言語：" or "Game content language: ")..content_name
    words(c,482,587,485,44,17,language_caption,"#ACCBD6FF")
    local count_unit=zh and " 个界面" or ja and " 画面" or " screens"
    words(c,995,587,243,44,17,string.format("%02d / %02d  ·  %d",bank+1,num_banks,#pages)..count_unit,"#ACCBD6FF")
    words(c,39,642,1196,56,16,
        zh and "详情：← → 界面 · ↑ ↓ 状态 · R 语言 · Esc 总览 · F6 触屏 · F7 尺寸 · F8 复制反馈 · F9 截图" or
        ja and "← → 画面 ・ ↑ ↓ 状態 ・ R 言語 ・ Esc 一覧 ・ F6 タッチ ・ F7 サイズ ・ F8 コピー ・ F9 画像" or
        "Details: left/right pages, up/down states, R language, Esc catalogue, F6 touch, F7 size, F8 copy, F9 screenshot","#8DAFBDFF")
    __we_author_ui_touch_mode=0
    review_label("catalogue | index")
    assert(engine.set_ui_frame(c,true,{layout_id="we-author-ui-"..bank,locale=({en="en-US",zh="zh-CN",ja="ja-JP"})[tool_language]}))
    return true
end
function on_runner_update(frame,input)
    if showing then
        if input.back then showing=false;bank=(page-1)//batch end
        if input.left then page,state=wrap(page-1,#pages),1 end
        if input.right then page,state=wrap(page+1,#pages),1 end
        if input.up then state=wrap(state-1,#pages[page].states) end
        if input.down then state=wrap(state+1,#pages[page].states) end
        if showing and input.restart then next_language() end
    end
    if not showing and index_view(input) then return end
    local p=pages[page]
    local s=p.states[state]
    __we_author_ui_touch_mode=p.touch_mode and touch_modes[p.touch_mode] or 0
    review_label(p.id.." | "..s.id)
    assert(draw_page(p.id,s.id,languages[lang],frame,{
        first=input.preview_visible_fighter,
        failed=input.preview_failed_fighter,
        window=input.desktop_window,
        touch=input.touch_preview==true,
    })~=false,"author UI: fixture rejected "..p.id.."/"..s.id)
end
)WE_AUTHOR_UI";
}

