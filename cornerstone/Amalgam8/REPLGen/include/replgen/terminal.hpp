#pragma once
#include "workspace.hpp"
#include <TTyUtils/TTyUtils-App.hpp>
#include <TTyUtils/TTyUtils-Widget.hpp>
#include <iostream>
#include <cstdlib>
namespace replgen {
namespace ui=ttyutils::ui;
namespace input=ttytk::input;
namespace theme=ttyutils::theme;
inline theme::Style inverse(){
    theme::Style s;s.attributes=static_cast<std::uint32_t>(ttytk::CellAttribute::Inverse);return s;
}
inline theme::Style colored(Role r) {
    theme::Style s;
    using R=ttytk::color::Rgb;
    switch(r){case Role::keyword:s.foreground=R{108,180,255};break;
    case Role::literal:s.foreground=R{155,220,136};break;
    case Role::comment:s.foreground=R{145,145,145};break;
    case Role::error:s.foreground=R{255,100,100};break;
    case Role::name:s.foreground=R{245,215,140};break;
    default:break;}return s;
}
inline std::string cleaned(std::string_view raw) {
    std::string out;
    for(auto cp:ttytk::utf8::decode(raw)){
        if(cp==U'\r')continue;
        if(cp==U'\t'){out+="  ";continue;}
        if(cp==U'\n'||(cp>=32&&(cp<127||cp>=160)))out+=ttytk::utf8::encode(cp);
        if(out.size()>max_input)break;
    }
    return out;
}
class Terminal : public ui::Widget {
    Workspace& work_;
    std::function<void()> quit_;
    std::vector<std::pair<ui::Rect,std::size_t>> tabs_;
    std::vector<ui::Rect> panes_;
    std::vector<Candidate> completion_;
    std::size_t choice_{},option_{};
    bool completion_open_{};
    void dismiss(){completion_open_=false;completion_.clear();choice_=0;}
    void apply_candidate(Session& s){
        if(completion_open_&&choice_<completion_.size()){
            auto c=completion_[choice_];s.editor.replace(c.replace,c.text);
        }
        dismiss();
    }
    static void line(ui::Canvas& c,ui::Rect r,int y,std::string_view value,theme::Style style={}){
        if(y>=r.y&&y<r.y+r.height)c.text(r.x,y,ui::fit_text(value,r.width),style);
    }
    void render_session(ui::Canvas& c,ui::Rect r,Session& s,bool active){
        if(r.width<2||r.height<2)return;
        auto& e=s.editor;
        Analysis a=work_.analyze(s);
        auto pair=work_.settings.highlight?matching_pair(a,e.caret):std::optional<Pair>{};
        // Build visual rows on grapheme boundaries, retaining source byte offsets.
        struct Cell{std::size_t begin,end;int x;std::string value;};
        using Row=std::vector<Cell>;
        std::vector<Row> rows(1);
        int x=0;std::size_t cursor_row=0;int cursor_x=0;
        for(std::size_t p=0;p<=e.text.size();){
            if(p==e.caret){cursor_row=rows.size()-1;cursor_x=x;}
            if(p==e.text.size())break;
            if(e.text[p]=='\n'){rows.emplace_back();x=0;++p;continue;}
            auto end=ttytk::grapheme::next_break(e.text,p);
            auto value=e.text.substr(p,end-p);if(value=="\t")value="  ";
            int w=std::max(1,ui::cell_width(value));
            if(x+w>r.width&&x){rows.emplace_back();x=0;if(p==e.caret){cursor_row=rows.size()-1;cursor_x=0;}}
            rows.back().push_back({p,end,x,std::move(value)});x+=w;p=end;
        }
        if(cursor_x>=r.width){if(cursor_row+1>=rows.size())rows.emplace_back();++cursor_row;cursor_x=0;}
        auto editor_rows=std::min<std::size_t>(rows.size(),std::max(1,r.height/2));
        auto first=cursor_row>=editor_rows?cursor_row-editor_rows+1:0;
        const int extras=active&&completion_open_?std::min(5,std::max(0,r.height-static_cast<int>(editor_rows)-2)):0;
        const int editor_y=r.y+r.height-static_cast<int>(editor_rows)-extras;
        const int title_y=editor_y-1;
        line(c,r,title_y,(active?"* ":"  ")+work_.settings.prompt+(s.running()?" [running: Ctrl+C]":a.state==ParseState::incomplete?" [continue]":""),inverse());
        // Output search is a literal filter. Scroll is relative to the newest matching row.
        std::vector<std::string> output;
        auto render_output=[&](std::string_view text){
            if(!s.search.empty()&&text.find(s.search)==text.npos)return;
            auto safe=cleaned(text);
            std::string_view rest=safe;
            if(rest.empty())output.emplace_back();
            while(!rest.empty()){
                auto part=ui::fit_text(rest,r.width);
                if(part.empty())part=rest.substr(0,ttytk::grapheme::next_break(rest,0));
                output.emplace_back(part);rest.remove_prefix(part.size());
            }
        };
        for(auto& text:s.log)render_output(text);
        if(!s.partial_output.empty())render_output(s.partial_output);
        auto end=output.size()-std::min(output.size(),s.scroll);
        auto num=std::min<std::size_t>(end,std::max(0,title_y-r.y));
        for(std::size_t i=0;i<num;++i)line(c,r,title_y-static_cast<int>(num)+static_cast<int>(i),output[end-num+i]);
        for(std::size_t i=0;i<editor_rows&&first+i<rows.size();++i){
            auto y=editor_y+static_cast<int>(i);
            for(auto& cell:rows[first+i]){
                theme::Style style{};
                if(work_.settings.highlight)for(auto& h:a.highlights)if(h.range.contains(cell.begin)){style=colored(h.role);break;}
                if((pair&&(pair->open.contains(cell.begin)||pair->close.contains(cell.begin)))||
                   (e.selection&&e.selection->contains(cell.begin))||(active&&cell.begin==e.caret))
                    style.attributes|=static_cast<std::uint32_t>(ttytk::CellAttribute::Inverse);
                if(cell.x<r.width)c.text(r.x+cell.x,y,ui::fit_text(cell.value,r.width-cell.x),style);
            }
            if(active&&first+i==cursor_row&&(e.caret==e.text.size()||e.text[e.caret]=='\n'))c.text(r.x+cursor_x,y," ",inverse());
        }
        if(active&&completion_open_){
            auto start=choice_>=static_cast<std::size_t>(extras)?choice_-static_cast<std::size_t>(extras)+1:0;
            for(int i=0;i<extras&&start+static_cast<std::size_t>(i)<completion_.size();++i){
                auto j=start+static_cast<std::size_t>(i);
                auto& item=completion_[j];line(c,r,editor_y+static_cast<int>(editor_rows)+i,
                    cleaned(item.label.empty()?item.text:item.label),j==choice_?inverse():theme::Style{});
            }
        } else if(active&&work_.settings.suggestions&&e.caret==e.text.size()&&work_.settings.history&&!e.text.empty()){
            auto v=work_.history.suggest(e.text);
            if(!v.empty()&&cursor_x+1<r.width){
                auto ghost=v.front().text.substr(e.text.size());auto endline=ghost.find('\n');
                c.text(r.x+cursor_x+1,editor_y+static_cast<int>(cursor_row-first),ui::fit_text(std::string_view(ghost).substr(0,endline),r.width-cursor_x-1),colored(Role::comment));
            }
        }
    }
public:
    Terminal(Workspace& w,std::function<void()> quit):work_(w),quit_(std::move(quit)){}
    void update(){if(work_.poll())invalidate(rect());}
    void paint(ui::Canvas& c) override {
        auto r=rect();if(r.empty())return;
        if(work_.configuring){
            line(c,r,r.y,"REPLGen settings (Up/Down, Enter toggle, Esc return)",inverse());
            auto& s=work_.settings;
            std::vector<std::string> options={std::string("Editor: ")+(s.vi?"vi":"emacs"),std::string("Mouse: ")+(s.mouse?"on":"off"),
                std::string("Suggestions: ")+(s.suggestions?"on":"off"),std::string("History: ")+(s.history?"on":"off"),
                std::string("Highlighting: ")+(s.highlight?"on":"off"),"Indent: "+std::to_string(s.indent)};
            for(std::size_t i=0;i<options.size();++i)line(c,r,r.y+1+static_cast<int>(i),options[i],i==option_?inverse():theme::Style{});
            return;
        }
        tabs_.clear();panes_.clear();
        // Keep the selected tab visible even if the whole strip cannot fit.
        int x=r.x;
        std::size_t start=0;
        int needed=0;
        for(std::size_t i=0;i<=work_.focused;++i)needed+=std::min(22,ui::cell_width(" "+std::to_string(i+1)+":"+cleaned(work_.tabs[i].name)+" "));
        if(needed>r.width)start=work_.focused;
        for(std::size_t i=start;i<work_.tabs.size()&&x<r.x+r.width;++i){
            auto title=" "+std::to_string(i+1)+":"+cleaned(work_.tabs[i].name)+" ";
            auto label=ui::fit_text(title,std::min(22,r.x+r.width-x));
            auto width=ui::cell_width(label);if(width<=0)break;
            tabs_.push_back({{x,r.y,width,1},i});c.text(x,r.y,label,i==work_.focused?inverse():theme::Style{});x+=width;
        }
        auto& tab=work_.tabs[work_.focused];
        int height=std::max(0,r.height-2);
        // Equal horizontal panes; very narrow terminals show the focused pane.
        if(tab.panes.size()==2&&r.width>=30){
            auto w=r.width/2;panes_={{r.x,r.y+1,w-1,height},{r.x+w,r.y+1,r.width-w,height}};
            for(std::size_t i=0;i<2;++i)render_session(c,panes_[i],*tab.panes[i],i==tab.active);
        }else{
            panes_.push_back({r.x,r.y+1,r.width,height});render_session(c,panes_[0],*tab.panes[tab.active],true);
        }
        line(c,r,r.y+r.height-1,work_.status.empty()?("F1 Config | F2 Split | F4 Tab | F5 New | F6 Close | "+work_.settings.directive_prefix+"help"):cleaned(work_.status),inverse());
    }
    bool handle(const input::Event& event) override {
        auto& s=work_.current();auto& e=s.editor;
        if(auto* mouse=std::get_if<input::Mouse>(&event)){
            if(!work_.settings.mouse||work_.configuring||!mouse->pressed||mouse->motion||mouse->button!=0)return false;
            int x{},y{};if(!ui::mouse_cell(*mouse,x,y))return false;
            for(auto& [r,i]:tabs_)if(r.contains(x,y)){work_.select(i);dismiss();invalidate(rect());return true;}
            if(panes_.size()==2)for(std::size_t i=0;i<2;++i)if(panes_[i].contains(x,y)){
                work_.tabs[work_.focused].active=i;dismiss();invalidate(rect());return true;}
            return false;
        }
        if(auto* paste=std::get_if<input::Paste>(&event)){
            if(!work_.configuring){dismiss();e.insert(cleaned(paste->text));invalidate(rect());}return true;
        }
        auto* key=std::get_if<input::Key>(&event);if(!key||key->event_type==3)return false;
        auto cp=key->codepoint;bool ctrl=key->modifiers&4,alt=key->modifiers&2;
        if(ctrl&&cp>=U'a'&&cp<=U'z')cp=cp-U'a'+1;
        work_.status.clear();
        if(work_.configuring){
            if(cp==27||cp==57364)work_.configuring=false;
            else if(cp==57352)option_=(option_+5)%6;
            else if(cp==57353)option_=(option_+1)%6;
            else if(cp==13||cp==10)work_.config(option_);
        }else if(completion_open_&&(cp==57352||cp==57353||cp==9)){
            if(!completion_.empty())choice_=(choice_+(cp==57352?completion_.size()-1:1))%completion_.size();
        }else if(completion_open_&&(cp==13||cp==10)){apply_candidate(s);}
        else if(cp==9){completion_=work_.complete(s);choice_=0;completion_open_=!completion_.empty();if(!completion_open_)e.insert(std::string(work_.settings.indent,' '));}
        else {
            dismiss();
            if(cp==57364)work_.configuring=true;
            else if(cp==57365)work_.split();
            else if(cp==57366)work_.next_pane();
            else if(cp==57367)work_.select((work_.focused+1)%work_.tabs.size());
            else if(cp==57368)work_.new_tab();
            else if(cp==57369)work_.close_pane();
            else if(cp==57370){s.scroll=0;s.search.clear();}
            else if(cp==57354)s.scroll=std::min(s.log.size(),s.scroll+8);
            else if(cp==57355)s.scroll=s.scroll>8?s.scroll-8:0;
            else if(cp==27){if(work_.settings.vi)s.vi_normal=true;e.selection.reset();}
            else if(cp==3){s.cancelled=true;e.clear();}
            else if(cp==4&&e.text.empty())work_.quit=true;
            else if(cp==2){if(key->modifiers&1)e.shrink(work_.analyze(s));else e.expand(work_.analyze(s));}
            else if(cp==11)e.delete_block(work_.analyze(s));
            else if((cp==10&&ctrl)||cp==57371)e.duplicate_block(work_.analyze(s));
            else if(cp==57372)e.indent_block(work_.analyze(s),work_.settings.indent,false);
            else if(cp==57373)e.indent_block(work_.analyze(s),work_.settings.indent,true);
            else if(cp==26)e.undo(key->modifiers&1);
            else if(cp==13||cp==10){if(alt)e.insert("\n");else work_.submit(s,false,true);}
            else if(cp==57350)e.move(e.prev());
            else if(cp==57351){
                if(e.caret==e.text.size()&&work_.settings.suggestions&&work_.settings.history){
                    auto v=work_.history.suggest(e.text);if(!v.empty())e.replace(v[0].replace,v[0].text);
                }else e.move(e.next());
            }
            else if(cp==57352){if(e.text.find('\n')==e.text.npos)work_.recall(s,1);else e.vertical(-1);}
            else if(cp==57353){if(e.text.find('\n')==e.text.npos)work_.recall(s,-1);else e.vertical(1);}
            else if(cp==1||cp==57356)e.move(0);
            else if(cp==5||cp==57357)e.move(e.text.size());
            else if(cp==8||cp==127)e.erase(true);
            else if(cp==57349||cp==4)e.erase(false);
            else if(work_.settings.vi&&s.vi_normal){
                if(cp==U'i')s.vi_normal=false;else if(cp==U'a'){e.move(e.next());s.vi_normal=false;}
                else if(cp==U'h')e.move(e.prev());else if(cp==U'l')e.move(e.next());
                else if(cp==U'j')e.vertical(1);else if(cp==U'k')e.vertical(-1);
                else if(cp==U'x')e.erase(false);else if(cp==U'u')e.undo();
                else if(cp==U'v')e.expand(work_.analyze(s));
            }else if(!ctrl&&!alt&&cp>=32&&cp<=0x10ffff&&!(cp>=57344&&cp<=57454)){
                std::string text;if(key->text.empty())text=ttytk::utf8::encode(cp);else for(auto scalar:key->text)text+=ttytk::utf8::encode(scalar);
                e.insert(cleaned(text));
            }
        }
        if(work_.quit)quit_();
        invalidate(rect());return true;
    }
};
}
