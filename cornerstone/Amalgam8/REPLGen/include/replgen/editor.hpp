#pragma once
#include "sdk.hpp"
#include <TTyUtils/TTyUtils-Widget.hpp>
#include <deque>
namespace replgen {
class Editor {
    struct Snapshot { std::string text; std::size_t caret; std::optional<Range> selection; };
    std::deque<Snapshot> undo_,redo_;
    Snapshot snapshot() const { return {text,caret,selection}; }
    void restore(Snapshot s) { text=std::move(s.text);caret=s.caret;selection=s.selection; }
    static void push(std::deque<Snapshot>& stack,Snapshot s) {
        if(stack.size()==64)stack.pop_front();
        stack.push_back(std::move(s));
    }
    static bool valid_text(std::string_view s) {
        for(std::size_t p=0;p<s.size();){
            auto c=ttytk::detail::decode_utf8_scalar(s,p);
            if(!c.valid||!c.length||((c.value<32&&c.value!=U'\n'&&c.value!=U'\t')||
                (c.value>=127&&c.value<=159)))return false;
            p+=c.length;
        }
        return true;
    }
public:
    std::string text;
    std::size_t caret{};
    std::optional<Range> selection;
    bool replace(Range r,std::string_view value) {
        if(!valid_range(text,r)||value.size()>max_input||text.size()-r.size()+value.size()>max_input||
           value.find('\0')!=value.npos||!valid_text(value))return false;
        push(undo_,snapshot());redo_.clear();
        text.replace(r.begin,r.size(),value);caret=r.begin+value.size();selection.reset();return true;
    }
    bool insert(std::string_view value){return replace(selection.value_or(Range{caret,caret}),value);}
    void clear(){ text.clear();caret=0;selection.reset();undo_.clear();redo_.clear(); }
    void set(std::string value){clear();insert(value);}
    bool undo(bool redo=false){
        auto& from=redo?redo_:undo_;auto& to=redo?undo_:redo_;
        if(from.empty())return false;
        push(to,snapshot());restore(std::move(from.back()));from.pop_back();return true;
    }
    std::size_t prev() const {
        std::size_t p=0;
        while(p<caret){ auto n=ttytk::grapheme::next_break(text,p); if(n>=caret)return p;p=n; }
        return 0;
    }
    std::size_t next() const {return caret<text.size()?ttytk::grapheme::next_break(text,caret):caret;}
    void move(std::size_t p){caret=std::min(p,text.size());selection.reset();}
    void erase(bool backward){ if(selection)replace(*selection,"");else replace(backward?Range{prev(),caret}:Range{caret,next()},""); }
    bool expand(const Analysis& a){
        auto r=selection.value_or(Range{caret,caret});
        for(auto& n:ancestors(a,r)) if(n.range!=r){ selection=n.range;caret=n.range.end;return true; }
        return false;
    }
    bool select_parent(const Analysis& a){return expand(a);}
    bool shrink(const Analysis& a){
        if(!selection)return false;
        const auto r=*selection;
        std::optional<Range> best;
        for(auto& n:a.nodes)if(n.range!=r&&r.begin<=n.range.begin&&r.end>=n.range.end&&
           (!best||n.range.size()>best->size()))best=n.range;
        if(!best){selection.reset();return true;}
        selection=*best;caret=best->end;return true;
    }
    bool indent_block(const Analysis& a,unsigned count,bool remove){
        if(!selection&&!expand(a))return false;
        auto r=*selection;
        auto start=r.begin?text.rfind('\n',r.begin-1):text.npos;
        start=start==text.npos?0:start+1;
        auto end=text.find('\n',r.end?r.end-1:r.end);
        if(end==text.npos)end=text.size();
        auto source=std::string_view(text).substr(start,end-start);
        std::string replacement;
        for(std::size_t p=0;p<=source.size();){
            auto n=source.find('\n',p);if(n==source.npos)n=source.size();
            auto line=source.substr(p,n-p);
            if(remove){unsigned i=0;while(i<count&&i<line.size()&&line[i]==' ')++i;line.remove_prefix(i);}
            else replacement+=std::string(count,' ');
            replacement+=line;if(n==source.size())break;replacement+='\n';p=n+1;
        }
        if(!replace({start,end},replacement))return false;
        selection=Range{start,start+replacement.size()};return true;
    }
    bool delete_block(const Analysis& a){if(!selection&&!expand(a))return false;return replace(*selection,"");}
    bool duplicate_block(const Analysis& a){
        if(!selection&&!expand(a))return false;
        auto r=*selection;auto value=text.substr(r.begin,r.size());return replace({r.end,r.end},"\n"+value);
    }
    void vertical(int delta) {
        auto line=caret?text.rfind('\n',caret-1):text.npos;
        auto start= line==text.npos?0:line+1;
        auto col=ttyutils::ui::cell_width(std::string_view(text).substr(start,caret-start));
        std::size_t target{};
        if(delta<0){if(!start)return;auto prior=start>1?text.rfind('\n',start-2):text.npos;target=prior==text.npos?0:prior+1;}
        else {auto end=text.find('\n',caret);if(end==text.npos)return;target=end+1;}
        auto end=text.find('\n',target);if(end==text.npos)end=text.size();
        move(target+ttyutils::ui::fit_text(std::string_view(text).substr(target,end-target),col).size());
    }
};
}
