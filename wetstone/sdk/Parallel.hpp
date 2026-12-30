#pragma once
#include "Analysis.hpp"
#include <future>
#include <atomic>
namespace wetstone::sdk {
// Pass callbacks must be safe to run on independent Contexts concurrently.
// Each function receives a separate budget; result order follows input.
inline std::vector<Report> analyze_parallel(const Registry& r,const std::vector<semantic::Function>& functions,
    const std::vector<std::string>& requested,std::size_t budget=10000,std::size_t workers=2){
    if(!workers)throw std::invalid_argument("zero analysis workers");
    workers=std::min(workers,functions.size());std::vector<Report> reports(functions.size());std::atomic<std::size_t> next=0;
    std::vector<std::future<void>> tasks;
    for(std::size_t w=0;w<workers;++w)tasks.push_back(std::async(std::launch::async,[&](){
        for(;;){auto i=next.fetch_add(1);if(i>=functions.size())break;reports[i]=r.analyze(functions[i],requested,budget);}
    }));
    for(auto& task:tasks)task.get();
    return reports;
}
}
