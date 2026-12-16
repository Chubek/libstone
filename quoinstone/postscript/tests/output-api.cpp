#include <postscript/output.hpp>
#include <ccamr/ccamr.hpp>

#include <cstdlib>
#include <fstream>
#include <iostream>
#include <iterator>
#include <limits>
#include <stdexcept>

namespace {
using namespace quoinstone::postscript;

void check(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

template<class Call>
void rejects(Call call) {
    try {
        call();
    } catch (const std::invalid_argument&) {
        return;
    }
    throw std::runtime_error("malformed output accepted");
}

std::string read(const std::string& path) {
    std::ifstream input(path, std::ios::binary);
    check(static_cast<bool>(input), path.c_str());
    return {std::istreambuf_iterator<char>(input), {}};
}

std::string recorded_output(const std::string& project, std::string_view fixture) {
    std::string driver;
    for (const std::string name : {"vm", "scanner", "execution", "numeric", "graphics", "output"}) {
        driver += "local " + name + " = (function()\n";
        driver += read(project + "/Runtime/" + name + ".lua");
        driver += "\nend)()\n";
    }
    driver += "local ps = vm(1024)\ngraphics(ps)\nexecution(ps, scanner)\n"
              "numeric.install(ps, scanner)\n";
    for (const std::string name : {
             "dict", "mark", "lbracket", "rbracket", "ldict", "rdict", "setpagedevice", "gsave",
             "grestore", "scale", "rectclip", "eoclip", "newpath", "moveto", "lineto",
             "curveto", "closepath", "stroke", "setrgbcolor", "setdash", "setlinewidth",
             "setlinecap", "setlinejoin", "setmiterlimit", "sethalftone", "copypage", "showpage",
             "matrix", "makepattern", "setpattern", "rectfill", "pop", "shfill"}) {
        driver += "do\nlocal command = (function()\n";
        driver += read(project + "/Commands/" + name + ".lua");
        driver += "\nend)()\nps.register(command.name, command)\nend\n";
    }
    driver += R"(
ps.systemdict.writable = true
assert(ps.dictionary_put(ps.systemdict, "true", true))
ps.systemdict.writable = false
ps.output_metadata = ps.dictionary_new(2)
assert(ps.dictionary_put(ps.output_metadata, "binding", ps.name_new("saddle-stitch", false)))
assert(ps.dictionary_put(ps.output_metadata, "cycle", ps.output_metadata))
local pages = {}
local device = ps.graphics.device
device.output = function(erase)
  pages[#pages + 1] = output(ps, device.marks, ps.graphics.current.page_device)
  if erase then device.marks = {} end
end
local i = 1
while true do
  local token, nextpos, err = ps.read_object(input, i)
  assert(not err, err)
  if token == nil then break end
  i = nextpos
  assert(ps.run(token))
end
)";
    driver += fixture;
    ccamr::StateOptions options;
    options.limits.instructions = 1000000;
    ccamr::State state(options);
    const auto input = R"(
      << /PageSize [200 300] /HWResolution [144 96] /NumCopies 2 >> setpagedevice
      gsave
      2 3 scale
      0 0 10 10 rectclip
      0 0 moveto 10 0 lineto 0 10 lineto closepath eoclip newpath
      0.125 0.5 0.75 setrgbcolor
      [3 5] -1 setdash
      2 setlinewidth 1 setlinecap 2 setlinejoin 4 setmiterlimit
      << /HalftoneType 3 /Width 2 /Height 1 /Thresholds <00ff> >> sethalftone
      1 2 moveto 3 4 5 6 7 8 curveto closepath stroke
      grestore
      << /PatternType 1 /PaintType 1 /TilingType 2 /BBox [0 0 5 5] /XStep 5 /YStep 6
         /PaintProc {pop 0 0 4 4 rectfill} >> matrix makepattern setpattern
      0 0 20 20 rectfill
      << /ShadingType 2 /ColorSpace /DeviceRGB /Coords [0 0 100 0] /Extend [true true]
         /Function << /FunctionType 2 /Domain [0 1] /C0 [0 0 0] /C1 [1 1 1] /N 1 >> >> shfill
      copypage
      showpage
    )";
    check(state.set_global("input", std::string_view(input)), "unable to set fixture input");
    const auto result = ccamr::VM(state.limits()).execute(state, ccamr::compile(driver));
    check(result.as_string() != nullptr, "expected a binary record");
    return *result.as_string();
}

void test_recording(const std::string& bytes) {
    const auto page = decode_recorded_page(bytes);
    check(page.width_points == 200 && page.height_points == 300 &&
          page.x_dpi == 144 && page.y_dpi == 96, "page geometry");
    check(page.marks.size() == 3, "mark count");
    check(std::get<std::string>(page.metadata.at("binding").value) == "saddle-stitch",
          "page metadata");
    check(std::get<OpaqueOutputValue>(page.metadata.at("cycle").value).kind == "cycle",
          "page metadata cycle");

    const auto& stroke = page.marks[0];
    check(stroke.operation == PaintOperation::stroke, "stroke operation");
    check(stroke.ctm == std::array<double, 6>{2, 0, 0, 3, 0, 0}, "stroke CTM");
    check(stroke.path.size() == 3 && stroke.path[0].points[0] == 2 &&
          stroke.path[0].points[1] == 6 &&
          stroke.path[1].operation == PathOperation::curve_to &&
          stroke.path[1].points == std::array<double, 6>{6, 12, 10, 18, 14, 24} &&
          stroke.path[2].operation == PathOperation::close_path, "device-space path");
    check(stroke.clip.size() == 2 && stroke.clip[0].rule == FillRule::nonzero &&
          stroke.clip[1].rule == FillRule::even_odd && stroke.clip[1].path.size() == 4 &&
          stroke.page_clip_size && *stroke.page_clip_size == std::array<double, 2>{200, 300},
          "clip intersections");
    check(stroke.color_space == "DeviceRGB" &&
          stroke.color == std::vector<double>{0.125, 0.5, 0.75}, "stroke color");
    check(stroke.stroke.width == 2 && stroke.stroke.line_cap == 1 &&
          stroke.stroke.line_join == 2 && stroke.stroke.miter_limit == 4 &&
          stroke.stroke.dash == std::vector<double>{3, 5} && stroke.stroke.dash_offset == -1,
          "stroke style");
    const auto& halftone = std::get<RecordedValue::Object>(stroke.details.at("halftone").value);
    check(std::get<std::string>(halftone.at("Thresholds").value) == std::string("\0\xff", 2),
          "binary metadata");
    check(std::get<OpaqueOutputValue>(stroke.details.at("black_generation").value).kind ==
          "empty-procedure", "procedure metadata must not contain executable code");

    const auto& fill = page.marks[1];
    check(fill.operation == PaintOperation::fill && fill.color_space == "Pattern" &&
          fill.pattern_cell && fill.pattern_cell->size() == 1 &&
          fill.pattern_cell->front().operation == PaintOperation::fill &&
          !fill.pattern_cell->front().page_clip_size, "tiling pattern cell");
    const auto& pattern = std::get<RecordedValue::Object>(fill.details.at("pattern").value);
    check(std::get<std::int64_t>(pattern.at("type").value) == 1, "tiling pattern type");

    const auto& shade = page.marks[2];
    check(shade.operation == PaintOperation::shading, "shading operation");
    const auto& shading = std::get<RecordedValue::Object>(shade.details.at("shading").value);
    const auto& function = std::get<RecordedValue::Object>(shading.at("function").value);
    check(std::get<std::int64_t>(function.at("FunctionType").value) == 2, "shading function");
}

void test_malformed(const std::string& bytes) {
    for (std::size_t n = 0; n < bytes.size(); ++n)
        rejects([&] { decode_recorded_page(std::string_view(bytes.data(), n)); });
    rejects([&] { decode_recorded_page(bytes + "x"); });
    rejects([&] { decode_recorded_page(std::string(1024 * 1024 + 1, 'x')); });

    auto invalid = bytes;
    invalid[3] = '2';
    rejects([&] { decode_recorded_page(invalid); });
    invalid = bytes;
    // Replace width with +Inf (little-endian binary64).
    invalid.replace(4, 8, "\0\0\0\0\0\0\xf0\x7f", 8);
    rejects([&] { decode_recorded_page(invalid); });
    invalid = bytes;
    invalid.replace(36, 4, "\0\0\1\0", 4); // One above the entry budget.
    rejects([&] { decode_recorded_page(invalid); });
    invalid = bytes;
    invalid[40] = '\xff'; // Unknown paint operation.
    rejects([&] { decode_recorded_page(invalid); });
    invalid = bytes;
    invalid[89] = '\x02'; // Non-boolean page clip presence.
    rejects([&] { decode_recorded_page(invalid); });
}

} // namespace

int main(int argc, char** argv) {
    try {
        check(argc == 2, "pass the quoinstone/postscript source directory");
        const auto bytes = recorded_output(argv[1], R"(
assert(#pages == 4 and pages[1] == pages[2] and pages[3] == pages[4])
return pages[1]
)");
        test_recording(bytes);
        test_malformed(bytes);
        const auto blank = decode_recorded_page(recorded_output(argv[1], R"(
local too_many = {}
too_many[65536] = true
for i = 1, 65535 do too_many[i] = true end
local ok, err = pcall(output, ps, too_many, ps.graphics.current.page_device)
assert(not ok and err == "recorded page entry limit")
ps.output_metadata = nil
assert(ps.run(ps.name_new("showpage", true)))
return pages[#pages]
)"));
        check(blank.marks.empty() && blank.metadata.empty() &&
              blank.width_points == 200 && blank.height_points == 300,
              "blank page geometry and metadata");

        validate_raster_page({2, 3, std::vector<std::uint8_t>(24)});
        rejects([] { validate_raster_page({0, 3, {}}); });
        rejects([] { validate_raster_page({2, 3, std::vector<std::uint8_t>(23)}); });
        rejects([] { validate_raster_page({2, 3, std::vector<std::uint8_t>(25)}); });
        rejects([] { validate_raster_page({2, std::numeric_limits<std::size_t>::max(), {}}); });
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return EXIT_FAILURE;
    }
}
