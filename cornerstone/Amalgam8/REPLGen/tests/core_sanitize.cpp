#include <replgen/replgen.hpp>
#include <cassert>
struct Sample : replgen::Language {
 replgen::Analysis analyze(std::string_view s) override {
   replgen::Analysis a;a.state=replgen::ParseState::complete;
   a.nodes.push_back({{0,s.size()},"statement"});return a;
 }
 replgen::Result evaluate(std::string_view s,const replgen::Execution& x) override {
   x.write("a");x.write("b\n");return {true,std::string(s)};
 }
};
int main(){
 replgen::Workspace w([]{return std::make_unique<Sample>();});
 auto& s=w.current();s.editor.set("x");assert(w.submit(s));
 assert(s.log[1]=="ab");
 for(unsigned i=0;i<1000;++i){s.editor.set("a😀é");s.editor.erase(true);assert(s.editor.text=="a😀");
   s.editor.undo();auto an=w.analyze(s);s.editor.expand(an);s.editor.duplicate_block(an);
   replgen::Terminal view(w,[]{});view.set_rect({0,0,static_cast<int>(i%80+1),static_cast<int>(i%24+1)});
   replgen::ui::Canvas canvas(view.rect());view.paint(canvas);
 }
 auto dir=std::filesystem::temp_directory_path()/("replgen-san-"+std::to_string(::getpid()));
 std::filesystem::create_directory(dir);::chmod(dir.c_str(),0700);
 {replgen::History history(dir/"db");for(int i=0;i<50;++i)history.remember("test"+std::to_string(i));assert(history.recent().size()==50);history.forget();}
 std::filesystem::remove_all(dir);
}
