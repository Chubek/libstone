#pragma once
#include "Judgment.hpp"
namespace Firestone::proof {
class Kernel;
class Theorem {
    friend class Kernel;
    struct Data {
        Judgment judgment;
        std::string theory;
        std::set<std::string> axioms;
    };
    std::shared_ptr<const Data> data_;
    explicit Theorem(Judgment j,std::string theory,std::set<std::string> axioms)
        :data_(std::make_shared<const Data>(Data{std::move(j),std::move(theory),std::move(axioms)})){}
public:
    Theorem(const Theorem&)=default;
    Theorem& operator=(const Theorem&)=default;
    const Judgment& judgment()const noexcept{return data_->judgment;}
    const std::string& theory_identity()const noexcept{return data_->theory;}
    const std::set<std::string>& dependencies()const noexcept{return data_->axioms;}
    Status status()const noexcept{return data_->axioms.empty()?Status::Checked:Status::AxiomDependent;}
};
}
