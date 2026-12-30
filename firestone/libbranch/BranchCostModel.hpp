#pragma once
#include "BranchIR.hpp"
#include <cmath>
namespace libstone::firestone::libbranch {
struct BranchCosts {
    double branch_base{1}, mispredict_penalty{15}, select_cost{1};
    double copy_cost{0}, simple_alu_cost{1}, multiply_cost{3};
    double register_pressure_cost{0.25};
};
struct CostComparison {
    double branchy{}, branchless{}, misprediction_rate{};
    bool prefer_branchless() const { return branchless<branchy; }
};
class BranchCostModel {
    BranchCosts costs_;
    static void check(double x) {if(!std::isfinite(x)||x<0) throw std::invalid_argument("invalid cost");}
public:
    explicit BranchCostModel(BranchCosts costs={}):costs_(costs) {
        for(auto c:{costs.branch_base,costs.mispredict_penalty,costs.select_cost,costs.copy_cost,
            costs.simple_alu_cost,costs.multiply_cost,costs.register_pressure_cost}) check(c);
    }
    const BranchCosts& costs() const {return costs_;}
    double instruction_cost(Op op) const {
        switch(op) {
        case Op::Copy:return costs_.copy_cost;
        case Op::Mul:return costs_.multiply_cost;
        case Op::Select:return costs_.select_cost;
        case Op::Counter:throw std::invalid_argument("counter cost must come from target");
        case Op::Add:case Op::Sub:case Op::And:case Op::Or:case Op::Xor:case Op::Equal:case Op::LessUnsigned:return costs_.simple_alu_cost;
        }
        throw std::invalid_argument("unknown opcode");
    }
    // Default minority-outcome proxy, NOT a measurement of hardware misses.
    // The target or profile can override it with an observed/predicted miss rate.
    CostComparison compare(double p,double true_cost,double false_cost,
                  double extra_branchless=0,std::optional<double> miss_rate={}) const {
        if(!std::isfinite(p)||p<0||p>1) throw std::invalid_argument("invalid probability");
        check(true_cost);check(false_cost);check(extra_branchless);
        double miss=miss_rate.value_or(std::min(p,1-p));
        if(!std::isfinite(miss)||miss<0||miss>1) throw std::invalid_argument("invalid miss rate");
        auto a=costs_.branch_base+p*true_cost+(1-p)*false_cost+miss*costs_.mispredict_penalty;
        auto b=true_cost+false_cost+costs_.select_cost+costs_.register_pressure_cost+extra_branchless;
        check(a);check(b);return {a,b,miss};
    }
};
} // namespace
