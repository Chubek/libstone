#include <libevt/frooty.hpp>
#include <exception>
#include "Algorithms/Synthesis/Sygus.hpp"
#include <algorithm>
#include <charconv>
#include <limits>
#include <map>
#include <memory>
#include <stdexcept>

namespace libevt::frooty {
namespace s=henpeck::algorithms::synthesis;
namespace p=Firestone::proof;
namespace {
[[noreturn]] void fail(const std::string& msg){throw std::runtime_error("Frooty: "+msg);}
bool letter(char c){return (c>='a'&&c<='z')||(c>='A'&&c<='Z')||c=='_';}
bool digit(char c){return c>='0'&&c<='9';}
bool name_ok(std::string_view t){return !t.empty()&&t.size()<=128&&letter(t.front())&&std::all_of(t.begin(),t.end(),[](char c){return letter(c)||digit(c)||c=='-';});}
class Reader{
 std::string_view src; std::size_t pos=0;
public:
 explicit Reader(std::string_view t):src(t){}
 std::string next(){while(pos<src.size()) {char c=src[pos];if(c=='#'){while(pos<src.size()&&src[pos]!='\n')++pos;}else if(c==' '||c=='\t'||c=='\n'||c=='\r')++pos;else break;}if(pos==src.size())return {};auto b=pos++;if(src[b]==';')return ";";while(pos<src.size()&&src[pos]!=';'&&src[pos]!='#'&&src[pos]!=' '&&src[pos]!='\t'&&src[pos]!='\r'&&src[pos]!='\n')++pos;return std::string(src.substr(b,pos-b));}
 void expect(std::string_view word){if(next()!=word)fail("expected "+std::string(word)+" at byte "+std::to_string(pos));}
 std::string name(){auto t=next();if(!name_ok(t))fail("invalid identifier at byte "+std::to_string(pos));return t;}
 template<class I> I integer(){auto t=next();I n{};auto r=std::from_chars(t.data(),t.data()+t.size(),n);if(r.ec!=std::errc{}||r.ptr!=t.data()+t.size())fail("invalid integer at byte "+std::to_string(pos));return n;}
};
using Index=std::map<std::string,std::size_t>;
Index validate(const LoopIR& ir,Limits lim){
 if(ir.horizon>1000000000||ir.timers.size()>lim.timers||ir.preferences.size()>lim.preferences||ir.timers.size()>128||ir.preferences.size()>64)fail("IR budget exceeded");
 Index ids; for(std::size_t i=0;i<ir.timers.size();++i){auto& t=ir.timers[i];if(!name_ok(t.name)||!name_ok(t.emit)||!ids.emplace(t.name,i).second||t.delay>1000000000||t.repeat>1000000000||t.priority< -1000000000||t.priority>1000000000||(t.repeat&&t.delay!=t.repeat))fail("invalid timer");}
 switch(ir.policy){case Policy::fifo:case Policy::priority:case Policy::shortest:if(!ir.preferences.empty())fail("preferences require policy synth");break;case Policy::synth:if(ir.preferences.empty())fail("synthesis requires preferences");break;default:fail("invalid policy");}
 for(auto& pref:ir.preferences)if(!ids.contains(pref.before)||!ids.contains(pref.after)||pref.before==pref.after)fail("invalid preference");
 return ids;
}
std::int64_t interval(const Timer& t){return static_cast<std::int64_t>(t.repeat?t.repeat:t.delay);}
std::string numeral(std::int64_t n){return n<0?"(- "+std::to_string(-n)+")":std::to_string(n);}
std::string query(const LoopIR& ir,const Index& ids){std::string q="(set-logic LIA)\n(synth-fun rank ((p Int) (d Int)) Int ((E Int (p d (- A))) (A Int (p d))))\n";for(auto& pref:ir.preferences){auto call=[&](std::string const& name){auto& a=ir.timers.at(ids.at(name));return "(rank "+numeral(a.priority)+" "+numeral(interval(a))+")";};q+="(constraint (< "+call(pref.before)+" "+call(pref.after)+"))\n";}return q+"(check-synth)\n";}
p::Term candidate(s::Query const& q, Rank rank){auto& a=q.function->parameters;switch(rank){case Rank::priority:return a[0];case Rank::neg_priority:return p::unary(p::Op::Neg,a[0]);case Rank::interval:return a[1];case Rank::neg_interval:return p::unary(p::Op::Neg,a[1]);default:fail("invalid synthesized rank");}}
Rank fixed(Policy policy){switch(policy){case Policy::fifo:return Rank::fifo;case Policy::priority:return Rank::neg_priority;case Policy::shortest:return Rank::interval;default:fail("not a fixed policy");}}
std::int64_t value(Timer const& t,Rank rank){switch(rank){case Rank::fifo:return 0;case Rank::priority:return t.priority;case Rank::neg_priority:return -t.priority;case Rank::interval:return interval(t);case Rank::neg_interval:return -interval(t);}fail("invalid rank");}
struct Bucket {std::uint64_t time;std::vector<Event> events;};
struct Execution {
 evt_loop* loop=nullptr;
 std::vector<Bucket> buckets;
 std::vector<Event> output;
 Handler handler;
 std::uint64_t start=0;
 std::size_t next=0;
 std::exception_ptr error;
};
void schedule(Execution& e);
void dispatch(evt_loop* loop,evt_id,void* context){
 auto& e=*static_cast<Execution*>(context);
 try{
  auto& b=e.buckets.at(e.next++);
  auto observed=evt_now(loop)-e.start;
  if(observed<b.time||(evt_backend_of(loop)==EVT_VIRTUAL&&observed!=b.time))fail("timer fired before deadline");
  for(auto& event:b.events){if(e.handler)e.handler(event,observed);e.output.push_back(std::move(event));}
  if(e.next<e.buckets.size())schedule(e);
 }catch(...){e.error=std::current_exception();evt_stop(loop);}
}
void schedule(Execution& e){
 auto at=e.buckets.at(e.next).time;
 auto elapsed=evt_now(e.loop)-e.start;
 evt_id id=0;
 auto rc=evt_timer_start(e.loop,at>elapsed?at-elapsed:0,0,dispatch,&e,&id);
 if(rc!=0)fail(std::string("timer start failed: ")+evt_strerror(rc));
}
}
LoopIR parse(std::string_view source,Limits lim){if(source.size()>lim.source_bytes)fail("source budget exceeded");Reader r(source);LoopIR ir;bool saw_run=false,saw_policy=false;for(auto tok=r.next();!tok.empty();tok=r.next()){
 if(tok=="run"){if(saw_run)fail("duplicate run");saw_run=true;ir.horizon=r.integer<std::uint64_t>();r.expect(";");}
 else if(tok=="policy"){if(saw_policy)fail("duplicate policy");saw_policy=true;auto name=r.next();if(name=="fifo")ir.policy=Policy::fifo;else if(name=="priority")ir.policy=Policy::priority;else if(name=="shortest")ir.policy=Policy::shortest;else if(name=="synth")ir.policy=Policy::synth;else fail("unknown policy");r.expect(";");}
 else if(tok=="timer"){if(ir.timers.size()>=lim.timers)fail("timer budget exceeded");Timer t;t.name=r.name();auto mode=r.next();t.delay=r.integer<std::uint64_t>();if(mode=="every"){if(!t.delay)fail("zero repetition interval");t.repeat=t.delay;}else if(mode!="after")fail("expected after or every");r.expect("priority");t.priority=r.integer<std::int64_t>();r.expect("emit");t.emit=r.name();r.expect(";");ir.timers.push_back(std::move(t));}
 else if(tok=="prefer"){if(ir.preferences.size()>=lim.preferences)fail("preference budget exceeded");ir.preferences.push_back({r.name(),r.name()});r.expect(";");}
 else fail("unknown statement "+tok);
 }if(!saw_run)fail("missing run horizon");validate(ir,lim);return ir;}
PolicyProof compile(const LoopIR& ir,Limits lim){auto ids=validate(ir,lim);if(ir.policy!=Policy::synth)return {fixed(ir.policy),{}, {}};auto q=query(ir,ids);auto task=s::parse_sygus(q);auto result=s::cegis(p::Theory{},task.query);if(!result.candidate||!result.proof)fail("no checked rank satisfies preferences");for(auto rank:{Rank::priority,Rank::neg_priority,Rank::interval,Rank::neg_interval})if(*result.candidate==candidate(task.query,rank)){PolicyProof artifact{rank,q,p::serialize(*result.proof)};if(!verify(ir,artifact,lim))fail("policy proof replay failed");return artifact;}fail("unexpected synthesized rank");}
bool verify(const LoopIR& ir,const PolicyProof& artifact,Limits lim){try{auto ids=validate(ir,lim);if(ir.policy!=Policy::synth)return artifact.rank==fixed(ir.policy)&&artifact.query.empty()&&artifact.certificate.empty();if(artifact.query.size()>1024*1024||artifact.certificate.size()>8*1024*1024||artifact.query!=query(ir,ids)||artifact.certificate.empty())return false;auto task=s::parse_sygus(artifact.query);return s::verify(p::Theory{},task.query,candidate(task.query,artifact.rank),p::deserialize(artifact.certificate));}catch(const std::exception&){return false;}}
std::vector<Event> execute(const LoopIR& ir,const PolicyProof& artifact,evt_backend backend,Handler handler,Limits lim){
 if(!verify(ir,artifact,lim))fail("invalid policy artifact");
 std::map<std::uint64_t,std::vector<std::size_t>> due;std::size_t count=0;
 for(std::size_t i=0;i<ir.timers.size();++i){auto& t=ir.timers[i];for(auto at=t.delay;at<=ir.horizon;){
  if(count>=lim.events||count>=1000000)fail("event budget exceeded");
  ++count;due[at].push_back(i);if(!t.repeat||t.repeat>ir.horizon-at)break;at+=t.repeat;
 }}
 // The terminal bucket preserves the inclusive horizon even in a program
 // without events. Only one timer is outstanding, independent of event count.
 due.try_emplace(ir.horizon);
 Execution e;e.output.reserve(count);e.buckets.reserve(due.size());e.handler=std::move(handler);
 for(auto& [at,idx]:due){
  std::stable_sort(idx.begin(),idx.end(),[&](auto a,auto b){return value(ir.timers[a],artifact.rank)<value(ir.timers[b],artifact.rank);});
  e.buckets.push_back({at,{}});auto& bucket=e.buckets.back();
  for(auto i:idx)bucket.events.push_back({at,ir.timers[i].name,ir.timers[i].emit});
 }
 auto opts=evt_default_options(backend);opts.worker_count=0;opts.callback_budget=e.buckets.size()+1;
 evt_loop* raw=nullptr;auto rc=evt_loop_new_ex(&opts,&raw);if(rc!=0)fail(std::string("loop allocation failed: ")+evt_strerror(rc));
 std::unique_ptr<evt_loop,decltype(&evt_loop_free)> loop(raw,evt_loop_free);
 e.loop=loop.get();e.start=evt_now(e.loop);schedule(e);
 rc=evt_backend_of(e.loop)==EVT_VIRTUAL?evt_advance(e.loop,ir.horizon):evt_run(e.loop,EVT_RUN_DEFAULT);
 if(e.error)std::rethrow_exception(e.error);
 if(rc!=0)fail(std::string("loop execution failed: ")+evt_strerror(rc));
 if(e.output.size()!=count||e.next!=e.buckets.size())fail("incomplete dispatch");
 return std::move(e.output);
}
std::vector<Event> run(const LoopIR& ir,const PolicyProof& artifact,Limits lim){return execute(ir,artifact,EVT_VIRTUAL,{},lim);}
void Routes::bind(std::string name,Handler fn){
 if(!name_ok(name)||!fn||!routes_.emplace(std::move(name),std::move(fn)).second)fail("invalid or duplicate emission route");
}
void Routes::dispatch(const Event& e,std::uint64_t observed)const{
 auto i=routes_.find(e.payload);if(i==routes_.end())fail("unbound emission: "+e.payload);i->second(e,observed);
}
std::string serialize(const PolicyProof& p){
 if(rank_name(p.rank)=="invalid"||p.query.size()>1024*1024||p.certificate.size()>8*1024*1024)fail("invalid policy artifact size");
 return "FROOTY1 "+std::to_string(static_cast<unsigned>(p.rank))+" "+std::to_string(p.query.size())+" "+std::to_string(p.certificate.size())+"\n"+p.query+p.certificate;
}
PolicyProof deserialize(std::string_view text){
 if(text.size()>10*1024*1024)fail("policy artifact too large");
 auto line_end=text.find('\n');if(line_end==text.npos||line_end>128||!text.starts_with("FROOTY1 "))fail("invalid policy header");
 auto header=text.substr(8,line_end-8);std::size_t ns[3]{};
 for(unsigned i=0;i<3;i++){auto end=header.find(' ');if((i<2&&end==header.npos)||(i==2&&end!=header.npos))fail("invalid policy header");auto tok=header.substr(0,end);
  auto r=std::from_chars(tok.data(),tok.data()+tok.size(),ns[i]);if(r.ec!=std::errc{}||r.ptr!=tok.data()+tok.size())fail("invalid policy length");if(i<2)header.remove_prefix(end+1);
 }
 if(ns[0]>static_cast<unsigned>(Rank::neg_interval)||ns[1]>1024*1024||ns[2]>8*1024*1024||ns[1]+ns[2]!=text.size()-line_end-1)fail("invalid policy payload");
 text.remove_prefix(line_end+1);
 return {static_cast<Rank>(ns[0]),std::string(text.substr(0,ns[1])),std::string(text.substr(ns[1]))};
}
std::string_view rank_name(Rank rank){switch(rank){case Rank::fifo:return "fifo";case Rank::priority:return "priority";case Rank::neg_priority:return "negative-priority";case Rank::interval:return "interval";case Rank::neg_interval:return "negative-interval";}return "invalid";}
}
