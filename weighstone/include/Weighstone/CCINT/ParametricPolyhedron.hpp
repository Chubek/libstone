#pragma once
#include "IntegerProjection.hpp"

namespace weighstone::ccint {
// An affine set over ordered iteration coordinates followed by parameters.
// Parameter binding substitutes exact mathematical values, not intervals.
class ParametricPolyhedron {
    std::vector<std::string> coordinates_,parameters_;
    Polyhedron joint_;
    static std::vector<std::string> combined(std::vector<std::string> a,const std::vector<std::string>&b){
        a.insert(a.end(),b.begin(),b.end());return a;
    }
public:
    ParametricPolyhedron(std::vector<std::string> coordinates,std::vector<std::string> parameters):
        coordinates_(std::move(coordinates)),parameters_(std::move(parameters)),joint_(combined(coordinates_,parameters_)){}
    const auto& coordinates()const{return coordinates_;}
    const auto& parameters()const{return parameters_;}
    const auto& joint()const{return joint_;}
    ParametricPolyhedron& add(LinearConstraint c){joint_.add(std::move(c));return *this;}
    Polyhedron instantiate(const IntegerPoint& values)const{
        if(values.size()!=parameters_.size())throw std::invalid_argument("parameter binding count");
        for(const auto& p:parameters_)if(!values.contains(p))throw std::invalid_argument("missing parameter");
        Polyhedron out(coordinates_);
        for(const auto& c:joint_.constraints()){
            LinearExpr e(c.lhs.constant());
            for(const auto&[name,a]:c.lhs.terms()){
                auto it=values.find(name);
                if(it==values.end())e+=LinearExpr::variable(name,a);else e+=LinearExpr(BigInt(a*it->second));
            }
            out.add({std::move(e),c.relation,c.rhs});
        }
        return out;
    }
    ProjectionResult feasible_parameters(AnalysisBudget budget={})const{
        return project_integer(joint_,coordinates_,budget);
    }
    ProjectionResult feasible_coordinates(AnalysisBudget budget={})const{
        return project_integer(joint_,parameters_,budget);
    }
};
}
