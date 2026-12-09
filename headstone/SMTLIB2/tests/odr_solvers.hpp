#ifndef SMTLIB2_TEST_ODR_SOLVERS_HPP
#define SMTLIB2_TEST_ODR_SOLVERS_HPP

// Include the opt-in solvers explicitly: the umbrella does not expose them.
#include <smtlib2/arrays.hpp>
#include <smtlib2/bv_bitblast.hpp>
#include <smtlib2/bv_solver.hpp>
#include <smtlib2/certificate.hpp>
#include <smtlib2/datatypes.hpp>
#include <smtlib2/fp.hpp>
#include <smtlib2/incremental_sat.hpp>
#include <smtlib2/ints.hpp>
#include <smtlib2/lia_solver.hpp>
#include <smtlib2/logic.hpp>
#include <smtlib2/quantifiers.hpp>
#include <smtlib2/reals.hpp>
#include <smtlib2/solver.hpp>
#include <smtlib2/strings.hpp>
#include <smtlib2/sygus.hpp>
#include <smtlib2/types.hpp>
#include <smtlib2/unbounded_lia.hpp>

#include <string>
#include <string_view>
#include <vector>

std::vector<std::string> run_in_other_tu(std::string_view script);
smtlib2::sygus::Result synthesize_in_other_tu(std::string_view script);

#endif
