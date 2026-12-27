#pragma once
#include <shiba30/project.hpp>

namespace shiba30::project {
// An independent-partition profile may lex, parse and check each partition
// without the surrounding text or its absolute offset. It declares its reset
// boundaries explicitly; arbitrary C23 or Scheme source is NOT such a profile.
// Changed partitions are rebuilt; identical partitions reuse exact immutable
// parser/lexer facts. A dependency revision change invalidates every partition.
struct partition {size_t begin,end;};
using partitioner=std::function<std::vector<partition>(string_view)>;
using partition_compiler=std::function<frontend_result(const snapshot&,source_id,string_view,std::stop_token)>;
inline std::vector<partition> lines(string_view bytes) {
    std::vector<partition> result;
    for(size_t begin=0;begin<bytes.size();){
        auto end=bytes.find('\n',begin);
        end=end==string_view::npos?bytes.size():end+1;
        result.push_back({begin,end});begin=end;
        if(result.size()>4096)throw error("incremental partition limit");
    }
    return result;
}
struct incremental_statistics {size_t reused=0,rebuilt=0;};
namespace detail {
struct partition_cache {
    std::map<string,std::shared_ptr<const frontend_result>,std::less<>> products;
    incremental_statistics statistics;
};
}
inline incremental_statistics partition_statistics(const analysis& r) {
    auto state=std::any_cast<detail::partition_cache>(&r.frontend.incremental_state);
    if(!state)throw error("not a partitioned frontend product");
    return state->statistics;
}
inline incremental_compiler partitioned_compiler(partitioner split,partition_compiler compile) {
    if(!split||!compile)throw error("missing independent-partition parser");
    return [split=std::move(split),compile=std::move(compile)](const snapshot& s,source_id id,
                        const incremental_input& change,std::stop_token stop) {
        checkpoint(stop);const auto& unit=s.get(id);const auto& source=unit.bytes;
        auto partitions=split(source);if(partitions.size()>4096)throw error("incremental partition limit");
        size_t cursor=0;
        for(auto p:partitions){
            if(p.begin!=cursor||p.begin>=p.end||p.end>source.size())throw error("partitions must provide ordered full source coverage");
            cursor=p.end;
        }
        if(cursor!=source.size())throw error("partitions omit source bytes");
        const detail::partition_cache* old=nullptr;
        if(change.previous&&!change.dependencies_changed&&change.previous->source_snapshot&&
           change.previous->source_snapshot->path==unit.path&&change.previous->source_snapshot->module==unit.module)
            old=std::any_cast<detail::partition_cache>(&change.previous->frontend.incremental_state);
        detail::partition_cache cache;
        frontend_result result;result.ok=true;result.semantics=partitions.empty()?SH_SEMANTIC_NOT_RUN:SH_SEMANTIC_CHECKED;
        result.prepared_source=source;result.original_source=source;result.original_file=unit.path;result.physical_snapshot=true;
        result.nodes.push_back({0,"project.partitions","",0,source.size(),{},{{0,source.size()}},{},SH_NONE});
        byte_positions positions(source);
        for(auto p:partitions) {
            checkpoint(stop);auto text=string_view(source).substr(p.begin,p.end-p.begin);
            std::shared_ptr<const frontend_result> fragment;
            if(auto found=cache.products.find(text);found!=cache.products.end())fragment=found->second;
            else if(old){auto found=old->products.find(text);if(found!=old->products.end())fragment=found->second;}
            if(fragment)++cache.statistics.reused;
            else{
                auto fresh=compile(s,id,text,stop);checkpoint(stop);
                if(fresh.discovered_imports||fresh.prepared_source!=text||
                   (!fresh.original_source.empty()&&fresh.original_source!=text)||fresh.nodes.size()>200000)
                    throw error("partition compiler must use exact input and fixed module dependencies");
                fragment=std::make_shared<frontend_result>(std::move(fresh));++cache.statistics.rebuilt;
            }
            cache.products.emplace(string(text),fragment);
            if(!fragment->ok||fragment->semantics==SH_SEMANTIC_INVALID){
                result.ok=false;result.semantics=SH_SEMANTIC_INVALID;
                if(result.error.empty())result.error=fragment->error.empty()?"independent partition rejected":fragment->error;
            }else if(fragment->semantics!=SH_SEMANTIC_CHECKED&&result.semantics!=SH_SEMANTIC_INVALID){
                result.semantics=SH_SEMANTIC_INCOMPLETE;
            }
            if(result.diagnostics.size()+fragment->diagnostics.size()>8192)throw error("partition diagnostic limit");
            for(auto d:fragment->diagnostics){
                if(fragment->physical_snapshot&&fragment->original_source==text&&d.file==fragment->original_file&&
                   d.span&&d.span->first<=d.span->second&&d.span->second<=text.size()){
                    d.span={{p.begin+d.span->first,p.begin+d.span->second}};
                    d.file=unit.path;
                    std::tie(d.line,d.byte_column)=positions.locate(d.span->first);
                }else{d.span.reset();d.file.clear();d.line=d.byte_column=0;}
                result.diagnostics.push_back(std::move(d));
            }
            if(fragment->nodes.empty())continue;
            if(fragment->nodes.size()>200000-result.nodes.size())throw error("incremental AST aggregate limit");
            detail::canonical_table table;detail::node_index index(fragment->nodes,table);
            auto first=static_cast<sh_id>(result.nodes.size());
            auto root=std::find(index.indegree.begin(),index.indegree.end(),0u)-index.indegree.begin();
            result.nodes[0].children.push_back(first+static_cast<sh_id>(root));
            for(auto n:fragment->nodes){
                if(n.end>text.size())throw error("partition AST span outside slice");
                const auto local=index.at(n.native);n.native=first+static_cast<sh_id>(local);
                n.begin+=p.begin;n.end+=p.begin;
                for(auto& child:n.children)child=first+static_cast<sh_id>(index.at(child));
                if(n.declaration!=SH_NONE){
                    auto found=index.by_id.find(n.declaration);
                    n.declaration=found==index.by_id.end()?SH_NONE:first+static_cast<sh_id>(found->second);
                }
                if(fragment->physical_snapshot&&fragment->original_source==text&&n.original_span&&
                   n.original_span->first<=n.original_span->second&&n.original_span->second<=text.size())
                    n.original_span={{p.begin+n.original_span->first,p.begin+n.original_span->second}};
                else n.original_span.reset();
                result.nodes.push_back(std::move(n));
            }
        }
        // Native fragments can expose rich report JSON but its physical offsets
        // are local to the slice. Do not copy those stale nested ranges.
        result.diagnostic_json.resize(result.diagnostics.size());
        result.incremental_state=std::move(cache);return result;
    };
}
} // namespace shiba30::project
