#include "math_typeset.h"
#include "mulib-sfnt.h"
#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <utility>

namespace quotex::math_font {
namespace qm = quoinstone::postscript::math;

Result read_font(std::span<const std::uint8_t> font, unsigned face_index,
                 MathConstants& constants, std::uint16_t& units_per_em) {
    MathConstants c{};
    auto result = read_constants(font, face_index, c);
    if (result != Result::ok) return result;
    mulib_sfnt_face_t face{};
    mulib_typecore_slice_t head{};
    std::uint16_t units;
    if (!mulib_sfnt_open_face(&face, font.data(), font.size(), face_index) ||
        !mulib_sfnt_face_table(&face, "head", &head) ||
        !mulib_typecore_read16be(head, 18, &units) || units < 16 || units > 16384)
        return Result::invalid_font;
    constants = c;
    units_per_em = units;
    return Result::ok;
}

qm::FontParameters parameters(const MathConstants& c,std::uint16_t units_per_em){
    if(units_per_em<16||units_per_em>16384||c.script_percent_scale_down<=0||
       c.script_percent_scale_down>100||c.script_script_percent_scale_down<=0||
       c.script_script_percent_scale_down>c.script_percent_scale_down)
        throw std::runtime_error("invalid OpenType MATH constants");
    qm::FontParameters p;
    p.script_scale=c.script_percent_scale_down/100.;
    p.scriptscript_scale=c.script_script_percent_scale_down/100.;
    p.delimiter_min=c.delimited_sub_formula_min_height/double(units_per_em);
    p.display_operator_min=c.display_operator_min_height/double(units_per_em);
    p.radical_degree_raise=c.radical_degree_bottom_raise_percent/100.;
    for(size_t i=0;i<c.values.size();++i)p.constants[i]=c.values[i]/double(units_per_em);
    return p;
}
qm::Box typeset(const qm::Formula& formula,double size,const qm::Measure& measure,
                const MathConstants& constants,std::uint16_t units_per_em){
    qm::FontServices services;services.parameters=parameters(constants,units_per_em);
    return qm::typeset(formula,size,measure,services);
}
} // namespace quotex::math_font
