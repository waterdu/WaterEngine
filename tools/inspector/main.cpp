#include "model.hpp"
#include "preview.hpp"
#include "json_window.hpp"
#include <commctrl.h>
#include <commdlg.h>
#include <cwctype>
#include <array>
#include <shellapi.h>
#include <windowsx.h>
#include <algorithm>
#include <exception>
#include <string>
#include <vector>

namespace {
using inspector::Document;
using inspector::Preview;
using inspector::fs::path;
using inspector::wide;

enum ControlId { Clips=100, Slots, Play, Undo, Save, Reopen, Left, Right, Timeline, EditBlender, Roster, Search, OpenGame, LoadExport, OpenJson };
constexpr UINT_PTR Timer=1;
const wchar_t* MainClass=L"WaterEngineInspector";
const wchar_t* SurfaceClass=L"WaterEngineInspectorSurface";
UINT dragMessage=0;
HINSTANCE app{};
struct Ui {
    HWND window{}, available{}, targets{}, view{}, timeline{}, play{}, undo{}, save{}, reopen{}, left{}, right{};
    HWND editBlender{}, roster{}, search{}, openGame{}, loadExport{}, openJson{};
    HWND intro{}, clipTitle{}, slotTitle{}, diffTitle{}, diff{}, status{}, previewTitle{};
    HFONT heading{}, normal{}, mono{};
    path root, sandbox, blender, editable, game;
    inspector::Project project;
    bool projectMode=false;
    std::string character;
    Document document;
    Preview preview;
    struct Edit {size_t slot;std::string before;};
    std::vector<Edit> history;
    std::string playingClip;
    std::vector<std::string> listed;
    std::vector<bool> sourceRows;
    std::vector<std::string> bindingClips;
    std::string selectedSource;
    path displayed;
    int dragged=-1;
    bool ready=false;

    ~Ui() {
        if(heading) DeleteObject(heading);
        if(normal) DeleteObject(normal);
        if(mono) DeleteObject(mono);
    }
    HWND control(const wchar_t* cls,const wchar_t* text,DWORD style,int id=0,HFONT font=nullptr,DWORD ex=0) {
        HWND h=CreateWindowExW(ex,cls,text,WS_CHILD|WS_VISIBLE|style,0,0,10,10,window,
            reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),app,nullptr);
        SendMessageW(h,WM_SETFONT,reinterpret_cast<WPARAM>(font?font:normal),TRUE);
        return h;
    }
    void say(const std::wstring& s) {SetWindowTextW(status,s.c_str());}
    void update() {
        const auto selection=SendMessageW(targets,LB_GETCURSEL,0,0);
        SendMessageW(targets,LB_RESETCONTENT,0,0);
        const auto& names=bindingClips;
        for(const auto& s:document.slots) {
            const bool valid=std::count(names.begin(),names.end(),s.current)==1;
            const std::wstring str=(s.current==s.saved?L"":L"* ") + wide(s.key) + L"   =   " +
                wide(s.current) + (valid?L"":L"   [missing / ambiguous]");
            SendMessageW(targets,LB_ADDSTRING,0,reinterpret_cast<LPARAM>(str.c_str()));
        }
        if(selection>=0) SendMessageW(targets,LB_SETCURSEL,selection,0);
        SetWindowTextW(diff,wide(document.diff()).c_str());
        EnableWindow(undo,!history.empty());
        EnableWindow(save,document.dirty());
    }
    void showClip(const std::string& name) {
        selectedSource.clear();
        if(displayed!=document.model) {
            preview.open(view,document.model);displayed=document.model;
            bindingClips=preview.clips();
        }
        if(preview.play(name)) {
            playingClip=name;
            SetWindowTextW(previewTitle,(L"FILAMENT PREVIEW   /   "+wide(name)).c_str());
            SetWindowTextW(play,L"Pause");
        } else say(L"That binding is not a unique clip in this GLB.");
    }
    void filter() {
        listed.clear(); sourceRows.clear();
        SendMessageW(available,LB_RESETCONTENT,0,0);
        std::array<wchar_t,256> buffer{};
        if(search)GetWindowTextW(search,buffer.data(),static_cast<int>(buffer.size()));
        auto lower=[](std::wstring a){for(auto& c:a)c=static_cast<wchar_t>(towlower(c));return a;};
        const auto needle=lower(buffer.data());
        for(const auto& name:bindingClips) {
            if(name.empty() || name.size()>128 ||
               std::any_of(name.begin(),name.end(),[](unsigned char c){return c<32 || c==127;}) ||
               std::count(bindingClips.begin(),bindingClips.end(),name)!=1)continue;
            const auto text=wide(name);
            if(!needle.empty() && lower(text).find(needle)==std::wstring::npos)continue;
            SendMessageW(available,LB_ADDSTRING,0,reinterpret_cast<LPARAM>(text.c_str()));
            listed.push_back(name);sourceRows.push_back(false);
        }
        if(projectMode)for(const auto& name:project.source_names(character)) {
            if(std::find(listed.begin(),listed.end(),name)!=listed.end()) continue;
            auto text=wide(name);
            if(!needle.empty() && lower(text).find(needle)==std::wstring::npos)continue;
            text=L"[editable source] "+text;
            SendMessageW(available,LB_ADDSTRING,0,reinterpret_cast<LPARAM>(text.c_str()));
            listed.push_back(name);sourceRows.push_back(true);
        }
    }
    void chooseClip(size_t row) {
        if(row>=listed.size())return;
        if(!sourceRows[row]){showClip(listed[row]);return;}
        selectedSource=listed[row];
        const auto source=project.source(character,listed[row]);
        if(!source.preview.empty()) {
            preview.open(view,source.preview);displayed=source.preview;
            if(!preview.play(source.preview_clip))throw std::runtime_error("Registered source preview clip missing.");
            SetWindowTextW(previewTitle,(L"SOURCE PREVIEW   /   "+wide(listed[row])).c_str());
            SetWindowTextW(play,L"Pause");
            say(L"Editable source. Open in Blender; export a project-compatible version before binding.");
        } else say(L"Editable source registered. Open in Blender to preview it.");
    }
    void candidate() {
        if(document.dirty())throw std::runtime_error("Apply or reopen the current staged edits first.");
        const auto c=project.candidate(character,document.model);
        if(c.model.empty()){say(L"No export staged for this character. Export from its Blender source first.");return;}
        const auto original=document.model;
        try {
            preview.open(view,c.model);
            if(!preview.play(c.clip))throw std::runtime_error("The candidate clip cannot be previewed.");
            for(const auto& k:bindingClips) if(std::count(preview.clips().begin(),preview.clips().end(),k)!=1)
                throw std::runtime_error("The candidate did not preserve the existing animation bank.");
        } catch(...) {
            preview.open(view,original);displayed=original;
            throw;
        }
        document.model=c.model;document.model_ref=c.model_ref;displayed=c.model;
        bindingClips=preview.clips();
        filter();update();showClip(c.clip);
        say(L"Export staged locally. Drag the versioned clip to its target; Apply to update the game.");
    }
    void browseProject() {
        if(document.dirty() && MessageBoxW(window,L"Discard unapplied binding changes?",L"Change project",
                MB_YESNO|MB_ICONQUESTION|MB_DEFBUTTON2)!=IDYES)return;
        std::array<wchar_t,32768> buf{};
        OPENFILENAMEW ofn{};
        ofn.lStructSize=sizeof(ofn);ofn.hwndOwner=window;
        ofn.lpstrFile=buf.data();ofn.nMaxFile=static_cast<DWORD>(buf.size());
        ofn.lpstrFilter=L"WaterEngine game.json\0game.json\0JSON\0*.json\0";
        ofn.Flags=OFN_FILEMUSTEXIST|OFN_PATHMUSTEXIST|OFN_NOCHANGEDIR;
        if(GetOpenFileNameW(&ofn))openProject(buf.data());
    }
    void openProject(const path& file) {
        inspector::Project next; next.open(file);
        project=std::move(next);
        game=project.manifest;
        SendMessageW(roster,CB_RESETCONTENT,0,0);
        for(const auto& c:project.characters) {
            const auto text=wide(c.label);
            SendMessageW(roster,CB_ADDSTRING,0,reinterpret_cast<LPARAM>(text.c_str()));
        }
        SendMessageW(roster,CB_SETCURSEL,0,0);
        character=project.characters.front().id;
        SetWindowTextW(intro,(L"WaterEngine Animation Workspace   /   "+wide(project.title)).c_str());
        load();
    }
    void changeRole() {
        const auto at=SendMessageW(roster,CB_GETCURSEL,0,0);
        if(at<0 || static_cast<size_t>(at)>=project.characters.size())return;
        if(document.dirty() && MessageBoxW(window,L"Discard unapplied binding changes on this character?",L"Change character",
                MB_YESNO|MB_ICONQUESTION|MB_DEFBUTTON2)!=IDYES) {
            const auto it=std::find_if(project.characters.begin(),project.characters.end(),[&](const auto& c){return c.id==character;});
            SendMessageW(roster,CB_SETCURSEL,it-project.characters.begin(),0);
            return;
        }
        character=project.characters.at(static_cast<size_t>(at)).id;
        load();
    }
    void load() {
        Document next;
        if(projectMode)next.open_project(project,character);
        else next.open(root,sandbox,character);
        if(!ready || next.model!=displayed || preview.clips().empty()) preview.open(view,next.model);
        displayed=next.model;bindingClips=preview.clips();
        document=std::move(next);
        history.clear();
        if(search)SetWindowTextW(search,L"");
        filter();
        ready=true;
        update();
        const auto attack=std::find_if(document.slots.begin(),document.slots.end(),
            [](const auto& s){return s.key=="attack";});
        if(attack!=document.slots.end()) {
            SendMessageW(targets,LB_SETCURSEL,attack-document.slots.begin(),0);
            showClip(attack->current);
        } else if(!listed.empty()) showClip(listed.front());
        say(projectMode?L"Drag a compatible clip onto a slot. Changes are staged until Apply.":L"Sandbox only. Drag a clip onto a binding.");
    }
    void assign(size_t source,size_t slot) {
        if(source>=listed.size() || slot>=document.slots.size()) return;
        if(sourceRows[source]){say(L"Source preview cannot be bound directly. Export and load it first.");return;}
        auto& binding=document.slots[slot];
        const auto& name=listed[source];
        if(name==binding.current) {showClip(name);return;}
        history.push_back({slot,binding.current});
        binding.current=name;
        update();
        SendMessageW(targets,LB_SETCURSEL,slot,0);
        showClip(name);
        say(L"Change staged. Check the preview and diff before saving the sandbox copy.");
    }
    void openBlender() {
        std::wstring tail;
        path edit=editable;
        if(projectMode) {
            const auto item=SendMessageW(available,LB_GETCURSEL,0,0);
            const auto slot=SendMessageW(targets,LB_GETCURSEL,0,0);
            std::string clip=playingClip;
            if(item>=0 && static_cast<size_t>(item)<listed.size())clip=listed[static_cast<size_t>(item)];
            else if(slot>=0 && static_cast<size_t>(slot)<document.slots.size())clip=document.slots[static_cast<size_t>(slot)].current;
            const auto source=project.source(character,clip);
            if(source.blend.empty()) {say(L"Preview only: no editable Blender source registered for this clip.");return;}
            if(blender.empty()) {say(L"No Blender executable configured. Use the project workspace shortcut.");return;}
            edit=source.blend;
            std::array<wchar_t,32768> full{};
            const auto count=GetModuleFileNameW(nullptr,full.data(),static_cast<DWORD>(full.size()));
            if(count==0 || count>=full.size())throw std::runtime_error("Cannot find workspace tools.");
            const auto tool=path(full.data()).parent_path()/L"animation_workspace_entry.py";
            if(!inspector::fs::is_regular_file(tool))throw std::runtime_error("Animation workspace tools are not installed beside the program.");
            auto quote=[](const std::wstring& a) {
                if(a.find(L'"')!=std::wstring::npos)throw std::runtime_error("Unsupported quote in source input.");
                return L"\""+a+L"\"";
            };
            tail=L" --python-exit-code 3 --python "+quote(tool.wstring())+L" -- "+quote(project.manifest.wstring())+
                L" "+quote(wide(character))+L" "+quote(wide(clip));
        }
        if(blender.empty() || edit.empty()) return;
        const auto exe=inspector::fs::canonical(blender);
        const auto scene=inspector::fs::canonical(edit);
        if(exe.filename()!=L"blender.exe" || scene.extension()!=L".blend" ||
           !inspector::fs::is_regular_file(exe) || !inspector::fs::is_regular_file(scene))
            throw std::runtime_error("The configured Blender or editable scene is not available.");
        // Explicit arguments only. No project-specific module or script path is
        // inferred from a project/GLB/JSON or built into the public tool.
        std::wstring line=L"\""+exe.wstring()+L"\" --factory-startup --disable-autoexec --offline-mode \""
            +scene.wstring()+L"\""+tail;
        STARTUPINFOW startup{};
        startup.cb=sizeof(startup);
        PROCESS_INFORMATION child{};
        if(!CreateProcessW(exe.c_str(),line.data(),nullptr,nullptr,FALSE,0,nullptr,scene.parent_path().c_str(),&startup,&child))
            throw std::runtime_error("Windows could not start Blender.");
        CloseHandle(child.hThread);
        CloseHandle(child.hProcess);
        say(L"Opened the explicitly chosen Blender file. The GLB preview was not changed.");
    }
    void command(int id,int note) {
        if(id==OpenGame){browseProject();return;}
        if(id==OpenJson){
            if(project.root.empty()){say(L"Open a game.json first.");return;}
            inspector::open_json_window(window,project.root);return;
        }
        if(id==Roster && note==CBN_SELCHANGE){changeRole();return;}
        if(!ready) return;
        if(id==LoadExport){candidate();return;}
        if(id==Search && note==EN_CHANGE){filter();return;}
        if(id==Clips && note==LBN_DBLCLK) {
            const auto n=SendMessageW(available,LB_GETCURSEL,0,0);
            if(n>=0 && static_cast<size_t>(n)<listed.size()) chooseClip(static_cast<size_t>(n));
        } else if(id==Slots && note==LBN_DBLCLK) {
            const auto n=SendMessageW(targets,LB_GETCURSEL,0,0);
            if(n>=0 && static_cast<size_t>(n)<document.slots.size()) showClip(document.slots[n].current);
        } else if(id==Play) {
            preview.toggle();
            SetWindowTextW(play,preview.playing()?L"Pause":L"Play");
        } else if(id==EditBlender) openBlender();
        else if(id==Left) preview.orbit(-0.32f);
        else if(id==Right) preview.orbit(0.32f);
        else if(id==Undo && !history.empty()) {
            const auto step=history.back(); history.pop_back();
            document.slots.at(step.slot).current=step.before;
            update(); showClip(step.before);
            say(L"Last binding change undone.");
        } else if(id==Save && document.dirty()) {
            const std::wstring question=projectMode?L"Apply these bindings to this project?\n\n"+document.file.wstring()+L"\n\n"+wide(document.diff()):L"Save only to the sandbox copy?\n\n"+document.file.wstring();
            if(MessageBoxW(window,question.c_str(),projectMode?L"Confirm Apply":L"Confirm sandbox save",MB_YESNO|MB_ICONQUESTION|MB_DEFBUTTON2)==IDYES) {
                document.save(bindingClips); history.clear(); update();
                say(projectMode?L"Bindings applied. They take effect the next time the game loads.":L"Sandbox saved and read back.");
            }
        } else if(id==Reopen) {
            if(!document.dirty() || MessageBoxW(window,L"Discard unapplied binding changes and reopen?",L"Reopen",
                    MB_YESNO|MB_DEFBUTTON2|MB_ICONQUESTION)==IDYES) {
                load();
                say(L"Reopened the saved presentation from disk.");
            }
        }
    }
    LRESULT drag(const DRAGLISTINFO& info) {
        if(info.hWnd!=available || !ready) return FALSE;
        if(info.uNotification==DL_BEGINDRAG) {
            dragged=LBItemFromPt(available,info.ptCursor,FALSE);
            return dragged>=0 && static_cast<size_t>(dragged)<sourceRows.size() && !sourceRows[static_cast<size_t>(dragged)];
        }
        const int target=LBItemFromPt(targets,info.ptCursor,FALSE);
        if(info.uNotification==DL_DRAGGING) {
            if(target>=0) SendMessageW(targets,LB_SETCURSEL,target,0);
            return target>=0 ? DL_MOVECURSOR : DL_STOPCURSOR;
        }
        if(info.uNotification==DL_DROPPED && dragged>=0 && target>=0) assign(dragged,target);
        dragged=-1;
        return TRUE;
    }
    void create() {
        normal=CreateFontW(-17,0,0,0,FW_NORMAL,0,0,0,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Segoe UI");
        heading=CreateFontW(-23,0,0,0,FW_SEMIBOLD,0,0,0,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Segoe UI");
        mono=CreateFontW(-15,0,0,0,FW_NORMAL,0,0,0,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Consolas");
        intro=control(L"STATIC",L"WaterEngine   /   Asset Inspector",SS_LEFT,0,heading);
        if(projectMode) {
            openGame=control(L"BUTTON",L"Open game.json...",WS_TABSTOP,OpenGame);
            roster=control(L"COMBOBOX",L"",WS_TABSTOP|WS_VSCROLL|CBS_DROPDOWNLIST,Roster);
            openJson=control(L"BUTTON",L"JSON Inspector...",WS_TABSTOP,OpenJson);
            loadExport=control(L"BUTTON",L"Load exported clip",WS_TABSTOP,LoadExport);
            search=control(L"EDIT",L"",WS_TABSTOP|ES_AUTOHSCROLL,Search,normal,WS_EX_CLIENTEDGE);
            SendMessageW(search,EM_SETCUEBANNER,TRUE,reinterpret_cast<LPARAM>(L"Search animation names"));
        }
        clipTitle=control(L"STATIC",L"SOURCE   /   CLIPS IN THE CURRENT MODEL",SS_LEFT);
        slotTitle=control(L"STATIC",L"DROP TARGET   /   EXISTING ANIMATION BINDINGS",SS_LEFT);
        available=control(L"LISTBOX",L"",WS_TABSTOP|WS_VSCROLL|LBS_NOTIFY|LBS_NOINTEGRALHEIGHT,Clips,normal,WS_EX_CLIENTEDGE);
        targets=control(L"LISTBOX",L"",WS_TABSTOP|WS_VSCROLL|LBS_NOTIFY|LBS_NOINTEGRALHEIGHT,Slots,normal,WS_EX_CLIENTEDGE);
        if(!MakeDragList(available)) throw std::runtime_error("Windows drag list did not initialize.");
        previewTitle=control(L"STATIC",L"FILAMENT PREVIEW",SS_LEFT);
        view=control(SurfaceClass,L"",WS_CLIPSIBLINGS);
        timeline=control(TRACKBAR_CLASSW,L"",WS_TABSTOP|TBS_HORZ,Timeline);
        SendMessageW(timeline,TBM_SETRANGE,TRUE,MAKELPARAM(0,999));
        play=control(L"BUTTON",L"Play",WS_TABSTOP,Play);
        undo=control(L"BUTTON",L"Undo",WS_TABSTOP,Undo);
        save=control(L"BUTTON",projectMode?L"Apply bindings...":L"Save sandbox...",WS_TABSTOP,Save);
        reopen=control(L"BUTTON",L"Reopen",WS_TABSTOP,Reopen);
        left=control(L"BUTTON",L"Rotate <",WS_TABSTOP,Left);
        right=control(L"BUTTON",L"Rotate >",WS_TABSTOP,Right);
        diffTitle=control(L"STATIC",projectMode?L"STAGED DIFF  /  NO DISK CHANGES BEFORE APPLY":L"UNSAVED DIFF   /   SANDBOX",SS_LEFT);
        diff=control(L"EDIT",L"Loading...",ES_MULTILINE|ES_READONLY|WS_VSCROLL|ES_AUTOVSCROLL,0,mono,WS_EX_CLIENTEDGE);
        if(projectMode || (!blender.empty() && !editable.empty())) editBlender=control(L"BUTTON",L"Edit in Blender",WS_TABSTOP,EditBlender);
        status=control(L"STATIC",projectMode?L"Open a game.json to browse its roles.":L"Loading the local sandbox and GLB...",SS_LEFT);
        EnableWindow(save,FALSE); EnableWindow(undo,FALSE);
    }
    void layout() {
        if(!status) return;
        RECT r{}; GetClientRect(window,&r);
        const int w=r.right,h=r.bottom,mid=w*54/100;
        auto at=[](HWND x,int a,int b,int c,int d){MoveWindow(x,a,b,c,d,TRUE);};
        at(intro,16,12,w-32,32);
        const int top=projectMode?48:0;
        if(projectMode) {
            at(openGame,16,49,140,28);
            at(openJson,161,49,136,28);
            at(roster,302,49,mid-315,160);
            at(search,mid,49,w-mid-177,28);
            at(loadExport,w-169,49,153,28);
        }
        at(clipTitle,16,56+top,mid-28,24);
        const int listH=(h-270-top)/2;
        at(available,16,82+top,mid-28,listH);
        at(slotTitle,16,89+top+listH,mid-28,24);
        at(targets,16,115+top+listH,mid-28,listH);
        at(previewTitle,mid,56+top,w-mid-16,24);
        at(view,mid,82+top,w-mid-16,2*listH-49);
        at(timeline,mid,35+top+2*listH,w-mid-16,27);
        at(play,mid,68+top+2*listH,69,30);
        at(left,mid+76,68+top+2*listH,90,30);
        at(right,mid+173,68+top+2*listH,90,30);
        const int diffTop=h-141;
        at(diffTitle,16,diffTop,w-32,23);
        at(diff,16,diffTop+24,w-32,59);
        at(undo,16,h-50,65,29);
        at(save,88,h-50,131,29);
        at(reopen,226,h-50,83,29);
        if(editBlender) at(editBlender,316,h-50,139,29);
        const int messageX=editBlender?467:322;
        at(status,messageX,h-47,w-messageX-16,40);
        preview.orbit(0.f);
    }
};

LRESULT CALLBACK wndProc(HWND window,UINT msg,WPARAM w,LPARAM l) {
    auto* ui=reinterpret_cast<Ui*>(GetWindowLongPtrW(window,GWLP_USERDATA));
    if(msg==WM_NCCREATE) {
        ui=static_cast<Ui*>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams);
        ui->window=window;
        SetWindowLongPtrW(window,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(ui));
    }
    if(!ui) return DefWindowProcW(window,msg,w,l);
    try {
        if(msg==dragMessage) return ui->drag(*reinterpret_cast<DRAGLISTINFO*>(l));
        switch(msg) {
        case WM_CREATE: ui->create(); return 0;
        case WM_SIZE: if(w!=SIZE_MINIMIZED) ui->layout(); return 0;
        case WM_GETMINMAXINFO: {
            auto* limits=reinterpret_cast<MINMAXINFO*>(l);
            limits->ptMinTrackSize={900,630}; return 0;
        }
        case WM_APP:
            if(ui->projectMode){if(!ui->game.empty())ui->openProject(ui->game);}
            else ui->load();
            SetTimer(window,Timer,25,nullptr);
            return 0;
        case WM_TIMER:
            if(ui->ready && !IsIconic(window)) {
                ui->preview.frame();
                SendMessageW(ui->timeline,TBM_SETPOS,TRUE,ui->preview.position());
            }
            return 0;
        case WM_HSCROLL:
            if(reinterpret_cast<HWND>(l)==ui->timeline) {
                ui->preview.seek(static_cast<unsigned>(SendMessageW(ui->timeline,TBM_GETPOS,0,0)));
                SetWindowTextW(ui->play,L"Play");
            }
            return 0;
        case WM_COMMAND:
            ui->command(LOWORD(w),HIWORD(w));
            return 0;
        case WM_CLOSE:
            if(ui->document.dirty() && MessageBoxW(window,L"Discard unapplied binding changes?",L"Close workspace",
                MB_YESNO|MB_DEFBUTTON2|MB_ICONQUESTION)!=IDYES) return 0;
            KillTimer(window,Timer);
            PostQuitMessage(0);
            return 0;
        }
    } catch(const std::exception& e) {
        const auto s=wide(e.what());
        if(ui->status) ui->say(s);
        MessageBoxW(window,s.c_str(),L"WaterEngine Inspector",MB_OK|MB_ICONERROR);
        if(msg==WM_CREATE) return -1;
        return 0;
    }
    return DefWindowProcW(window,msg,w,l);
}
}

// Generic runtime has no dependency on this executable, its Windows UI, or graphics preview.
int WINAPI wWinMain(HINSTANCE instance,HINSTANCE,LPWSTR,int show) {
    app=instance;
    int count=0;
    const auto args=CommandLineToArgvW(GetCommandLineW(),&count);
    if(!args)return 2;
    const bool pm=count==1 || (count>=2 && std::wstring_view(args[1])==L"--project");
    if((pm && count!=1 && count!=2 && count!=3 && count!=5) || (!pm && count!=4 && count!=6)) {
        MessageBoxW(nullptr,L"Use --project [game.json [--blender path]] or the legacy sandbox arguments.",L"Animation Workspace",MB_OK);
        LocalFree(args);return 2;
    }
    HWND window=nullptr;
    {
        Ui ui; ui.projectMode=pm;
        if(pm) {
            if(count>=3)ui.game=args[2];
            if(count==5 && std::wstring_view(args[3])==L"--blender")ui.blender=args[4];
        } else {
            ui.root=args[1];ui.sandbox=args[2];
            if(count==6){ui.blender=args[4];ui.editable=args[5];}
            for(const wchar_t* ch=args[3];*ch;++ch) {
                if(*ch<L'0' || *ch>L'9'){LocalFree(args);return 2;}
                ui.character+=static_cast<char>(*ch);
            }
        }
        LocalFree(args);
        INITCOMMONCONTROLSEX cc{sizeof(cc),ICC_BAR_CLASSES}; InitCommonControlsEx(&cc);
        dragMessage=RegisterWindowMessageW(DRAGLISTMSGSTRING);
        WNDCLASSW pane{};
        pane.hInstance=instance; pane.lpszClassName=SurfaceClass;pane.lpfnWndProc=DefWindowProcW;
        pane.style=CS_OWNDC; pane.hbrBackground=static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
        RegisterClassW(&pane);
        WNDCLASSW cls{};
        cls.hInstance=instance;cls.lpszClassName=MainClass;cls.lpfnWndProc=wndProc;
        cls.hCursor=LoadCursorW(nullptr,IDC_ARROW); cls.hbrBackground=reinterpret_cast<HBRUSH>(COLOR_BTNFACE+1);
        RegisterClassW(&cls);
        window=CreateWindowExW(0,MainClass,pm?L"WaterEngine Animation Workspace":L"WaterEngine Asset Inspector - Sandbox",
            WS_OVERLAPPEDWINDOW|WS_CLIPCHILDREN,CW_USEDEFAULT,CW_USEDEFAULT,1100,780,
            nullptr,nullptr,instance,&ui);
        if(!window) return 3;
        ShowWindow(window,show);
        PostMessageW(window,WM_APP,0,0);
        MSG msg{};
        while(GetMessageW(&msg,nullptr,0,0)>0) {
            if(!IsDialogMessageW(window,&msg)) { TranslateMessage(&msg); DispatchMessageW(&msg); }
        }
        // Release the Filament swap chain while the child HWND still exists.
        SetWindowLongPtrW(window,GWLP_USERDATA,0);
    }
    DestroyWindow(window);
    return 0;
}
