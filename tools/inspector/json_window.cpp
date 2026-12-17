#include "json_window.hpp"
#include "json_document.hpp"
#include "model.hpp"
#include <commctrl.h>
#include <commdlg.h>
#include <windowsx.h>
#include <array>
#include <algorithm>
#include <cwctype>
#include <charconv>
#include <memory>
#include <stdexcept>

namespace inspector {
namespace {
enum Controls { Open=300, Rows, Search, FieldValue, Stage, RefList, Undo, Apply, Reload, Minus, Plus };
constexpr wchar_t cls[]=L"WaterEngineJsonInspector";
UINT dragMsg{};
std::string narrow(const std::wstring& s){
    if(s.empty())return {};
    const auto len=WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,s.data(),static_cast<int>(s.size()),nullptr,0,nullptr,nullptr);
    if(len<=0)throw std::runtime_error("Invalid edit text.");
    std::string out(len,'\0');
    WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,s.data(),static_cast<int>(s.size()),out.data(),len,nullptr,nullptr);
    return out;
}
std::wstring get(HWND h){
    const int n=GetWindowTextLengthW(h);std::wstring s(static_cast<size_t>(n)+1,L'\0');GetWindowTextW(h,s.data(),n+1);
    s.resize(n);return s;
}
std::wstring lower(std::wstring s){for(auto& c:s)c=static_cast<wchar_t>(towlower(c));return s;}
struct Window {
    HWND h{}, open{}, list{}, filter{}, value{}, stage{}, refs{}, undo{}, apply{}, reload{}, label{}, path{}, diff{}, status{}, reference_label{}, numeric_note{}, minus{}, plus{}, audit_box{}, audit_label{};
    HFONT font{};
    std::filesystem::path project;
    author::Document doc;
    std::vector<size_t> displayed;
    std::vector<author::Ref> choices;
    const author::Rule* chosen_rule=nullptr;
    const author::Rule* dragged_rule=nullptr;
    int dragged=-1;
    bool loading=false,entry_bad=false;
    int note_severity=0;
    size_t errors=0;
    explicit Window(std::filesystem::path p):project(std::move(p)){}
    ~Window(){if(font)DeleteObject(font);}
    HWND field(const wchar_t* type,const wchar_t* text,DWORD style,int id=0,DWORD ex=0){
        auto x=CreateWindowExW(ex,type,text,WS_CHILD|WS_VISIBLE|style,0,0,0,0,h,
            reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),GetModuleHandleW(nullptr),nullptr);
        SendMessageW(x,WM_SETFONT,reinterpret_cast<WPARAM>(font),FALSE);return x;
    }
    void say(const std::wstring& t){SetWindowTextW(status,t.c_str());}
    void create(){
        font=CreateFontW(-17,0,0,0,FW_NORMAL,0,0,0,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Segoe UI");
        open=field(L"BUTTON",L"Open JSON...",WS_TABSTOP,Open);
        reload=field(L"BUTTON",L"Reopen",WS_TABSTOP,Reload);
        filter=field(L"EDIT",L"",WS_TABSTOP|ES_AUTOHSCROLL,Search,WS_EX_CLIENTEDGE);
        SendMessageW(filter,EM_SETCUEBANNER,TRUE,reinterpret_cast<LPARAM>(L"Search JSON paths"));
        path=field(L"STATIC",L"Open a project JSON file. Fields without an author rule are read-only.",SS_LEFT);
        list=field(L"LISTBOX",L"",WS_TABSTOP|WS_VSCROLL|WS_HSCROLL|LBS_NOINTEGRALHEIGHT|LBS_NOTIFY,Rows,WS_EX_CLIENTEDGE);
        SendMessageW(list,LB_SETHORIZONTALEXTENT,1500,0);
        label=field(L"STATIC",L"Select a field",SS_LEFT);
        value=field(L"EDIT",L"",WS_TABSTOP|ES_AUTOHSCROLL,FieldValue,WS_EX_CLIENTEDGE);
        stage=field(L"BUTTON",L"Stage value",WS_TABSTOP,Stage);
        minus=field(L"BUTTON",L"-",WS_TABSTOP,Minus);
        plus=field(L"BUTTON",L"+",WS_TABSTOP,Plus);
        numeric_note=field(L"STATIC",L"",SS_LEFT);
        audit_label=field(L"STATIC",L"DATA AUDIT",SS_LEFT);
        audit_box=field(L"EDIT",L"",ES_READONLY|ES_MULTILINE|ES_AUTOVSCROLL|WS_VSCROLL,0,WS_EX_CLIENTEDGE);
        reference_label=field(L"STATIC",L"COMPATIBLE JSON REFERENCES",SS_LEFT);
        refs=field(L"LISTBOX",L"",WS_TABSTOP|WS_VSCROLL|LBS_NOINTEGRALHEIGHT|LBS_NOTIFY,RefList,WS_EX_CLIENTEDGE);
        if(!MakeDragList(refs))throw std::runtime_error("Could not initialize reference drag.");
        diff=field(L"EDIT",L"No staged edits.",ES_READONLY|ES_MULTILINE|ES_AUTOVSCROLL|WS_VSCROLL,0,WS_EX_CLIENTEDGE);
        undo=field(L"BUTTON",L"Undo",WS_TABSTOP,Undo);
        apply=field(L"BUTTON",L"Apply JSON...",WS_TABSTOP,Apply);
        status=field(L"STATIC",L"Read-only until you stage a schema-approved edit.",SS_LEFT);
        EnableWindow(apply,FALSE);EnableWindow(stage,FALSE);EnableWindow(undo,FALSE);
        EnableWindow(reload,FALSE);EnableWindow(minus,FALSE);EnableWindow(plus,FALSE);
    }
    void layout(){
        if(!status)return;
        RECT r{};GetClientRect(h,&r);const int w=r.right, ht=r.bottom, mid=w*56/100;
        auto mv=[](HWND x,int a,int b,int c,int d){MoveWindow(x,a,b,c,d,TRUE);};
        mv(open,14,12,132,29);mv(reload,154,12,88,29);mv(filter,250,12,w-264,29);
        mv(path,14,49,w-28,27);mv(list,14,81,mid-27,ht-339);
        mv(label,mid,81,w-mid-14,54);
        mv(value,mid,137,w-mid-210,27);mv(minus,w-204,137,32,27);mv(plus,w-167,137,32,27);
        mv(stage,w-129,137,115,27);
        mv(numeric_note,mid,169,w-mid-14,52);
        mv(reference_label,mid,224,w-mid-14,24);mv(refs,mid,248,w-mid-14,std::max(36,ht-506));
        mv(audit_label,14,ht-251,w-28,24);mv(audit_box,14,ht-228,w-28,69);
        mv(diff,14,ht-151,w-28,86);mv(undo,14,ht-55,82,28);mv(apply,103,ht-55,125,28);
        mv(status,239,ht-54,w-253,45);
    }
    const author::Row* row(int i)const{
        if(i<0||static_cast<size_t>(i)>=displayed.size())return nullptr;
        return &doc.rows.at(displayed.at(static_cast<size_t>(i)));
    }
    const author::Row* selected()const{return row(static_cast<int>(SendMessageW(list,LB_GETCURSEL,0,0)));}
    void sync(bool rebuild=true){
        const auto* previous=selected();std::string key=previous?previous->path:std::string();
        if(rebuild){
            displayed.clear();SendMessageW(list,LB_RESETCONTENT,0,0);
            const auto needle=lower(get(filter));
            for(size_t j=0;j<doc.rows.size();++j){
                const auto& r=doc.rows[j];
                auto p=wide(r.path.empty()?"/":r.path);
                if(!needle.empty()&&lower(p).find(needle)==std::wstring::npos)continue;
                const auto edit=doc.staged.find(r.path);

                if(edit!=doc.staged.end())p=L"* "+p;
                else if(doc.rule(r))p=L"+ "+p;
                if(r.kind=="array"||r.kind=="object")p+=L"  ["+wide(r.kind)+L"]";
                else{
                    const auto& v=edit!=doc.staged.end()?edit->second:r.text;
                    const auto cropped=v.size()>256?std::string("…"):v;
                    p+=L" = "+wide(cropped);
                }
                if(r.implicit)p+=L" (default)";
                SendMessageW(list,LB_ADDSTRING,0,reinterpret_cast<LPARAM>(p.c_str()));
                if(r.path==key)SendMessageW(list,LB_SETCURSEL,displayed.size(),0);
                displayed.push_back(j);
            }
        }
        SetWindowTextW(diff,wide(doc.diff()).c_str());
        errors=0;size_t warnings=0;std::string audit;
        for(const auto& issue:doc.audit()){
            if(issue.warning)++warnings;else ++errors;
            audit+=(issue.warning?"Warning ":"Error ")+issue.field+": "+issue.message+"\r\n";
        }
        std::wstring title=L"DATA AUDIT   /   "+std::to_wstring(errors)+L" errors, "+std::to_wstring(warnings)+L" warnings";
        SetWindowTextW(audit_label,title.c_str());
        SetWindowTextW(audit_box,audit.empty()
            ? (doc.rules.empty()?L"No authoring rules for this file. Read-only.":L"No errors in the registered fields.")
            :wide(audit).c_str());
        EnableWindow(undo,!doc.undo_stack.empty());
        inspect();
    }
    void live_value() {
        if(loading)return;
        const auto* row=selected();
        const bool numeric=row&&chosen_rule&&chosen_rule->kind=="integer";
        entry_bad=false;note_severity=0;std::wstring label;
        if(numeric){
            const auto issues=doc.check_input(*row,narrow(get(value)));
            for(const auto& issue:issues)if(!issue.warning){
                entry_bad=true;note_severity=2;label=L"Error: "+wide(issue.message);break;
            }
            if(!entry_bad&&!issues.empty()){
                note_severity=1;label=L"Warning: "+wide(issues.front().message);
            }
        }
        SetWindowTextW(numeric_note,label.c_str());InvalidateRect(numeric_note,nullptr,TRUE);
        EnableWindow(stage,numeric&&!entry_bad);
        EnableWindow(apply,!doc.staged.empty()&&!errors&&!entry_bad);
    }
    void nudge(int step) {
        if(!chosen_rule||chosen_rule->kind!="integer")return;
        auto text=narrow(get(value));
        int64_t x{};
        const auto parsed=std::from_chars(text.data(),text.data()+text.size(),x);
        if(parsed.ec!=std::errc{}||parsed.ptr!=text.data()+text.size())return;
        x=std::clamp(x,chosen_rule->min,chosen_rule->max);
        if(step<0&&x>chosen_rule->min)--x;
        if(step>0&&x<chosen_rule->max)++x;
        SetWindowTextW(value,std::to_wstring(x).c_str());
    }
    void inspect(){
        const auto* r=selected();loading=true;
        chosen_rule=r?doc.rule(*r):nullptr;choices.clear();SendMessageW(refs,LB_RESETCONTENT,0,0);
        if(!r){SetWindowTextW(label,L"Select a field.");SetWindowTextW(value,L"");
            EnableWindow(minus,FALSE);EnableWindow(plus,FALSE);loading=false;live_value();return;}
        const auto edit=doc.staged.find(r->path);
        const auto text=edit==doc.staged.end()?r->text:edit->second;
        SetWindowTextW(value,wide(text).c_str());
        if(!chosen_rule){
            SetWindowTextW(label,L"Read-only field (no authoring rule).");
        }else if(chosen_rule->kind=="integer"){
            std::string s=chosen_rule->label+" / "+chosen_rule->unit+"\nValid: "+
                std::to_string(chosen_rule->min)+" – "+std::to_string(chosen_rule->max);
            SetWindowTextW(label,wide(s).c_str());
        }else{
            const std::string message=chosen_rule->label+"\nDrag a compatible ID to this field.";
            SetWindowTextW(label,wide(message).c_str());
            choices=doc.references(*chosen_rule);
            for(const auto& choice:choices) {
                const auto s=wide(choice.label);
                SendMessageW(refs,LB_ADDSTRING,0,reinterpret_cast<LPARAM>(s.c_str()));
            }
        }
        const bool numeric=chosen_rule&&chosen_rule->kind=="integer";
        SendMessageW(value,EM_SETREADONLY,!numeric,0);EnableWindow(minus,numeric);EnableWindow(plus,numeric);
        loading=false;live_value();
    }
    void load(const std::filesystem::path& p){
        doc.open(project,p);displayed.clear();
        SetWindowTextW(path,doc.file.wstring().c_str());
        SetWindowTextW(filter,L"");
        sync();EnableWindow(reload,TRUE);
        say(doc.rules.empty()?L"Read-only: no project schema registers edits for this file.":L"+ marks editable fields. No disk writes before Apply.");
    }
    bool discard(){return doc.staged.empty()||MessageBoxW(h,L"Discard staged edits?",L"JSON Inspector",
                                                         MB_YESNO|MB_ICONQUESTION|MB_DEFBUTTON2)==IDYES;}
    void command(int id,int note){
        if(id==Open){
            if(!discard())return;
            std::array<wchar_t,32768> buf{};
            const auto start=project.wstring();
            OPENFILENAMEW ofn{};ofn.lStructSize=sizeof(ofn);ofn.hwndOwner=h;
            ofn.lpstrInitialDir=start.c_str();ofn.lpstrFile=buf.data();ofn.nMaxFile=static_cast<DWORD>(buf.size());
            ofn.lpstrFilter=L"Project JSON\0*.json\0";ofn.Flags=OFN_FILEMUSTEXIST|OFN_PATHMUSTEXIST|OFN_NOCHANGEDIR;
            if(GetOpenFileNameW(&ofn))load(buf.data());
        }else if(id==Search&&note==EN_CHANGE)sync();
        else if(id==FieldValue&&note==EN_CHANGE)live_value();
        else if(id==Minus||id==Plus)nudge(id==Minus?-1:1);
        else if(id==Rows&&note==LBN_SELCHANGE)inspect();
        else if(id==RefList&&note==LBN_DBLCLK&&chosen_rule){
            const auto n=static_cast<int>(SendMessageW(refs,LB_GETCURSEL,0,0));
            const auto* r=selected();
            if(r&&n>=0&&n<static_cast<int>(choices.size())){doc.set(*r,choices[n].id);sync();}
        }else if(id==Stage){
            if(const auto* r=selected()){doc.set(*r,narrow(get(value)));sync();say(L"Value staged. Review the diff before applying.");}
        }else if(id==Undo){doc.undo();sync();}
        else if(id==Reload){if(!doc.file.empty()&&discard())load(doc.file);}
        else if(id==Apply&&!doc.staged.empty()&&!errors&&!entry_bad){
            doc.validate();
            const auto text=doc.file.wstring()+L"\r\n\r\n"+wide(doc.diff());
            if(MessageBoxW(h,text.c_str(),L"Apply these JSON changes?",MB_YESNO|MB_ICONQUESTION|MB_DEFBUTTON2)==IDYES){
                doc.apply();sync();say(L"Applied and read back. Changes take effect when the game next loads the file.");
            }
        }
    }
    LRESULT drag(const DRAGLISTINFO& n){
        if(n.hWnd!=refs)return FALSE;
        if(n.uNotification==DL_BEGINDRAG){
            dragged=LBItemFromPt(refs,n.ptCursor,FALSE);dragged_rule=chosen_rule;
            return dragged_rule&&dragged>=0&&dragged<static_cast<int>(choices.size());
        }
        const auto* r=row(LBItemFromPt(list,n.ptCursor,FALSE));
        const auto* target=r?doc.rule(*r):nullptr;
        const bool same=target&&dragged_rule&&target->kind=="reference"&&target->ref_file==dragged_rule->ref_file&&
            target->ref_path==dragged_rule->ref_path&&target->ref_asset_suffix==dragged_rule->ref_asset_suffix&&target->require_file==dragged_rule->require_file;
        if(n.uNotification==DL_DRAGGING)return same?DL_MOVECURSOR:DL_STOPCURSOR;
        if(n.uNotification==DL_DROPPED&&same&&dragged>=0&&dragged<static_cast<int>(choices.size())){
            doc.set(*r,choices[dragged].id);sync();say(L"Reference staged. Review the diff before applying.");
        }
        dragged=-1;dragged_rule=nullptr;return TRUE;
    }
};
LRESULT CALLBACK proc(HWND h,UINT m,WPARAM w,LPARAM l){
    auto* q=reinterpret_cast<Window*>(GetWindowLongPtrW(h,GWLP_USERDATA));
    if(m==WM_NCCREATE){
        q=static_cast<Window*>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams);
        q->h=h;SetWindowLongPtrW(h,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(q));
    }
    if(!q)return DefWindowProcW(h,m,w,l);
    try{
        if(dragMsg&&m==dragMsg)return q->drag(*reinterpret_cast<DRAGLISTINFO*>(l));
        switch(m){
        case WM_CREATE:q->create();return 0;
        case WM_SIZE:if(w!=SIZE_MINIMIZED)q->layout();return 0;
        case WM_GETMINMAXINFO:reinterpret_cast<MINMAXINFO*>(l)->ptMinTrackSize={800,635};return 0;
        case WM_COMMAND:q->command(LOWORD(w),HIWORD(w));return 0;
        case WM_CTLCOLORSTATIC:
            if(reinterpret_cast<HWND>(l)==q->numeric_note && q->note_severity){
                const auto dc=reinterpret_cast<HDC>(w);
                SetTextColor(dc,q->note_severity==2?RGB(158,20,25):RGB(116,68,0));
                SetBkMode(dc,TRANSPARENT);
                return reinterpret_cast<LRESULT>(GetSysColorBrush(COLOR_BTNFACE));
            }
            break;
        case WM_CLOSE:if(q->discard())DestroyWindow(h);return 0;
        case WM_NCDESTROY:SetWindowLongPtrW(h,GWLP_USERDATA,0);return DefWindowProcW(h,m,w,l);
        }
    }catch(const std::exception& e){MessageBoxW(h,wide(e.what()).c_str(),L"JSON Inspector",MB_OK|MB_ICONERROR);if(m==WM_CREATE)return -1;return 0;}
    return DefWindowProcW(h,m,w,l);
}
}
void open_json_window(HWND owner,const std::filesystem::path& project) {
    dragMsg=RegisterWindowMessageW(DRAGLISTMSGSTRING);
    WNDCLASSW wc{};wc.lpfnWndProc=proc;wc.hInstance=GetModuleHandleW(nullptr);wc.lpszClassName=cls;
    wc.hCursor=LoadCursorW(nullptr,IDC_ARROW);wc.hbrBackground=reinterpret_cast<HBRUSH>(COLOR_BTNFACE+1);
    RegisterClassW(&wc);
    Window state(project);
    HWND h=CreateWindowExW(0,cls,L"WaterEngine JSON Inspector",WS_OVERLAPPEDWINDOW,
                 CW_USEDEFAULT,CW_USEDEFAULT,1060,700,owner,nullptr,wc.hInstance,&state);
    if(!h)throw std::runtime_error("Could not open JSON Inspector.");
    EnableWindow(owner,FALSE);ShowWindow(h,SW_SHOW);
    MSG m{};
    while(IsWindow(h)&&GetMessageW(&m,nullptr,0,0)>0){
        TranslateMessage(&m);DispatchMessageW(&m);
    }
    if(m.message==WM_QUIT)PostQuitMessage(static_cast<int>(m.wParam));
    EnableWindow(owner,TRUE);SetActiveWindow(owner);
}
}
