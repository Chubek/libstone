#include <postscript/vector_backend.hpp>
#include <postscript/repl.hpp>

#undef NDEBUG
#include <cassert>
#include <stdexcept>

using namespace quoinstone::postscript;

static PathSegment move(double x, double y) {
    return {PathOperation::move_to, {x, y}};
}
static PathSegment line(double x, double y) {
    return {PathOperation::line_to, {x, y}};
}
static PathSegment close() { return {PathOperation::close_path, {}}; }

static unsigned red(const RasterPage& p, unsigned x, unsigned y) {
    return p.rgba[4 * (y * p.width + x)];
}

static RasterPage preview_page(MillstoneRasterizer& rasterizer, std::string source) {
    ReplPreview preview(&rasterizer);
    Session session({1024, nullptr, &preview});
    const auto rendered = session.evaluate("<< /PageSize [12 12] >> setpagedevice " + source + " showpage");
    if (!rendered.error.empty()) throw std::runtime_error(rendered.error);
    if (!preview.error().empty()) throw std::runtime_error(preview.error());
    assert(preview.page_count() == 1 && preview.raster());
    return *preview.raster();
}

int main() {
    MillstoneRasterizer rasterizer;
    RecordedPage page;
    page.width_points = page.height_points = 10;
    RecordedMark mark;
    mark.operation = PaintOperation::even_odd_fill;
    mark.color_space = "DeviceRGB";
    mark.color = {0, 0, 1};
    mark.page_clip_size = std::array<double, 2>{10, 10};
    mark.path = {move(1, 1), line(9, 1), line(9, 9), line(1, 9), close(),
                 move(3, 3), line(7, 3), line(7, 7), line(3, 7), close()};
    page.marks.push_back(mark);
    auto output = rasterizer.rasterize(page);
    assert(output.width == 10 && output.height == 10);
    assert(red(output, 0, 0) == 255);
    assert(red(output, 2, 2) == 0);
    assert(output.rgba[4 * (2 * 10 + 2) + 2] == 255);
    assert(red(output, 5, 5) == 255);
    page.marks[0].operation = PaintOperation::fill;
    output = rasterizer.rasterize(page);
    assert(red(output, 5, 5) == 0);
    page.marks[0].color_space = "DeviceGray";
    page.marks[0].color = {0};
    page.marks[0].path = {move(1, 1), line(9, 1),
                          {PathOperation::curve_to, {9, 2, 9, 3, 9, 4}},
                          line(1, 4), close()};
    output = rasterizer.rasterize(page);
    assert(red(output, 5, 7) == 0);
    assert(red(output, 5, 2) == 255);
    page.marks[0].operation = PaintOperation::stroke;
    page.marks[0].path = {move(1, 5), line(9, 5)};
    page.marks[0].stroke.width = 2;
    output = rasterizer.rasterize(page);
    assert(red(output, 5, 5) == 0 && red(output, 5, 2) == 255);
    page.marks[0].ctm = {1, 0, 0, 2, 0, 0};
    output = rasterizer.rasterize(page);
    assert(red(output, 5, 3) == 0 && red(output, 5, 2) == 255);
    page.marks[0].ctm = {1, 0, 0, 1, 0, 0};
    page.marks[0].stroke.dash = {1, 1};
    bool rejected = false;
    output = rasterizer.rasterize(page);
    assert(red(output, 1, 5) == 0 && red(output, 2, 5) == 255);
    page.marks[0].stroke.dash_offset = 1;
    output = rasterizer.rasterize(page);
    assert(red(output, 1, 5) == 255 && red(output, 2, 5) == 0);
    page.marks[0].stroke.width = 1;
    page.marks[0].stroke.dash = {2};
    page.marks[0].stroke.dash_offset = 0;
    page.marks[0].path = {move(1, 3.5), line(9, 3.5),
                          move(1, 6.5), line(9, 6.5)};
    output = rasterizer.rasterize(page);
    assert(red(output, 1, 6) == 0 && red(output, 3, 6) == 255);
    assert(red(output, 1, 3) == 0 && red(output, 3, 3) == 255);
    page.marks[0].path = {move(1, 1), line(5, 1), line(5, 8)};
    page.marks[0].stroke.dash = {7, 2};
    page.marks[0].stroke.line_join = 0;
    output = rasterizer.rasterize(page);
    assert(red(output, 5, 8) < 255 && red(output, 5, 6) < 255);
    page.marks[0].path = {move(2, 2), line(6, 2), line(6, 6), line(2, 6), close()};
    page.marks[0].stroke.dash = {6, 4};
    page.marks[0].stroke.width = 2;
    output = rasterizer.rasterize(page);
    assert(red(output, 1, 8) == 0); // Outer miter crosses the seam.
    page.marks[0].stroke.dash_offset = 2;
    output = rasterizer.rasterize(page);
    assert(red(output, 1, 8) == 255);
    page.marks[0].stroke.dash = {0, 4};
    page.marks[0].stroke.dash_offset = 0;
    page.marks[0].stroke.line_cap = 1;
    page.marks[0].path = {move(1, 5), line(9, 5)};
    output = rasterizer.rasterize(page);
    assert(red(output, 4, 5) < 255 && red(output, 3, 5) == 255);
    page.marks[0].operation = PaintOperation::fill;
    page.marks[0].stroke.dash.clear();
    page.marks[0].path = {move(0,0), line(10,0), line(10,10), line(0,10), close()};
    page.marks[0].clip.push_back({FillRule::nonzero,
        {move(0,0), line(5,0), line(5,10), line(0,10), close()}});
    output = rasterizer.rasterize(page);
    assert(red(output, 2, 5) == 0 && red(output, 7, 5) == 255);
    page.marks[0].clip.push_back({});
    output = rasterizer.rasterize(page);
    assert(red(output, 2, 5) == 255);
    page.marks[0].clip.clear();
    page.marks[0].clip = {
        {FillRule::nonzero, {move(0,0), line(4.5,0), line(4.5,10), line(0,10), close()}},
        {FillRule::nonzero, {move(4.5,0), line(10,0), line(10,10), line(4.5,10), close()}}};
    output = rasterizer.rasterize(page);
    assert(red(output, 4, 5) == 255);
    page.marks[0].clip.clear();
    page.marks[0].color_space = "DeviceCMYK";
    page.marks[0].color = {1, 0, 0, 0};
    output = rasterizer.rasterize(page);
    assert(red(output, 2, 5) == 0 && output.rgba[4 * (5 * 10 + 2) + 1] == 255);
    page.marks.clear();
    page.width_points = 0;
    rejected = false;
    try { rasterizer.rasterize(page); } catch (const std::invalid_argument&) { rejected = true; }
    assert(rejected);

    // Exercise the real interpreter -> recorded page -> preview rasterizer path.
    ReplPreview preview(&rasterizer);
    Session session({1024, nullptr, &preview});
    const auto rendered = session.evaluate(
        "<< /PageSize [10 10] >> setpagedevice "
        "0 0 1 setrgbcolor 1 1 8 8 rectfill showpage");
    assert(rendered.error.empty());
    assert(preview.page_count() == 1 && preview.error().empty() && preview.raster());
    assert(preview.raster()->width == 10 && preview.raster()->height == 10);
    assert(red(*preview.raster(), 2, 2) == 0);
    assert(red(*preview.raster(), 0, 0) == 255);

    // Dashed strokes also work through the interpreter.
    const auto dashed = session.evaluate(
        "[1 1] 0 setdash newpath 1 1 moveto 9 9 lineto stroke showpage");
    assert(dashed.error.empty());
    assert(preview.page_count() == 2 && preview.raster() && preview.error().empty());
    // Unsupported marks must clear the previous image, not show stale pixels.
    const auto rejected_mark = session.evaluate(
        "<< /ShadingType 5 /ColorSpace /DeviceGray /VerticesPerRow 2 "
        "/DataSource [0 0 0 1 0 1 0 1 0 1 1 1] >> shfill showpage");
    assert(rejected_mark.error.empty());
    assert(preview.page_count() == 3 && !preview.raster() && !preview.error().empty());

    output = preview_page(rasterizer,
        "2 setlinewidth [6 4] 0 setdash 2 2 moveto 6 2 lineto 6 6 lineto 2 6 lineto closepath stroke");
    assert(red(output, 1, 10) == 0);
    output = preview_page(rasterizer,
        "2 setlinewidth 1 setlinecap [0 4] 0 setdash 1 6 moveto 9 6 lineto stroke "
        "[] 0 setdash 2 2 moveto 2 2 lineto stroke "
        "2 setlinecap 5 2 moveto 5 2 lineto stroke 1 setlinecap 8 2 moveto closepath stroke "
        "10 2 moveto stroke");
    assert(red(output, 4, 6) < 255 && red(output, 3, 6) == 255);
    assert(red(output, 1, 10) < 255 && red(output, 4, 10) == 255);
    assert(red(output, 7, 10) < 255 && red(output, 9, 10) == 255);
    output = preview_page(rasterizer,
        "<< /HWResolution [144 72] >> setpagedevice "
        "0 setlinewidth 1 5.5 moveto 10 5.5 lineto 3 2 scale stroke "
        "initmatrix 4.25 1 moveto 4.25 4 lineto stroke");
    assert(output.width == 24);
    assert(red(output, 6, 6) == 0 && red(output, 6, 5) == 255 && red(output, 6, 7) == 255);
    assert(red(output, 8, 9) == 0 && red(output, 7, 9) == 255 && red(output, 9, 9) == 255);

    output = preview_page(rasterizer, R"(
        << /PatternType 1 /PaintType 1 /TilingType 1 /BBox [0 0 2 2]
           /XStep 4 /YStep 3 /PaintProc {pop 1 0 0 setrgbcolor -1 -1 4 4 rectfill}
        >> [1 0 0 1 1 0] makepattern setpattern
        2 0 translate 0 0 8 12 rectfill
    )");
    assert(red(output, 5, 5) == 255 && output.rgba[4*(5*12+5)+1] == 0);
    assert(output.rgba[4*(5*12+4)+1] == 255);
    assert(output.rgba[4*(6*12+5)+1] == 255);
    output = preview_page(rasterizer, R"(
        [/Pattern /DeviceCMYK] setcolorspace
        << /PatternType 1 /PaintType 2 /TilingType 2 /BBox [0 0 2 2]
           /XStep -4 /YStep 4 /PaintProc {pop 0 0 2 2 rectfill}
        >> matrix makepattern /P exch def
        1 0 0 0 P setcolor 0 0 12 12 rectfill
    )");
    assert(red(output, 4, 6) == 0 && red(output, 6, 6) == 255);
    output = preview_page(rasterizer, R"(
        /Pattern setcolorspace 0 0 12 12 rectfill
        << /PatternType 1 /PaintType 1 /TilingType 3 /BBox [0 0 2 4]
           /XStep 4 /YStep 4 /PaintProc {pop 0 setgray 0 0 2 4 rectfill}
        >> [0 1 -1 0 0 0] makepattern setpattern
        2 setlinewidth 1 5 moveto 11 5 lineto stroke
    )");
    assert(red(output, 3, 7) == 0 && red(output, 3, 6) == 0 && red(output, 3, 5) == 255);

    output = preview_page(rasterizer, R"(
        [/Indexed /DeviceRGB 1 <FF00000000FF>] setcolorspace 1 setcolor 0 0 2 12 rectfill
        [/Separation /Ink /DeviceCMYK {0 exch 0 0}] setcolorspace 1 setcolor 2 0 2 12 rectfill
        [/DeviceN [/A /B] /DeviceRGB {0}] setcolorspace 0 1 setcolor 4 0 2 12 rectfill
        [/CIEBasedA << /WhitePoint [.950455927 1 1.089057751]
            /MatrixA [.950455927 1 1.089057751] /RangeLMN [0 1 0 1 0 2]
            /DecodeA {dup mul} >>] setcolorspace .5 setcolor 6 0 2 12 rectfill
        [/Separation /None /DeviceRGB {pop 0 0 0}] setcolorspace 0 setcolor 0 0 12 12 rectfill
    )");
    assert(red(output, 0, 6) == 0 && output.rgba[4*(6*12)+2] == 255);
    assert(red(output, 2, 6) == 255 && output.rgba[4*(6*12+2)+1] == 0);
    assert(red(output, 4, 6) == 0 && output.rgba[4*(6*12+4)+1] == 255);
    assert(red(output, 6, 6) == 137 && red(output, 9, 6) == 255);
    output = preview_page(rasterizer, R"(
        [/CIEBasedABC << /WhitePoint [.950455927 1 1.089057751]
           /MatrixABC [.4123908 .2126390 .0193308 .3575843 .7151687 .1191948 .1804808 .0721923 .9505322]
        >>] setcolorspace 1 0 0 setcolor 0 0 4 12 rectfill
        [/CIEBasedDEF << /WhitePoint [.950455927 1 1.089057751]
           /MatrixABC [.4123908 .2126390 .0193308 .3575843 .7151687 .1191948 .1804808 .0721923 .9505322]
           /Table [2 2 2 [<0000000000FF00FF0000FFFF> <FF0000FF00FFFFFF00FFFFFF>]]
        >>] setcolorspace .5 0 0 setcolor 4 0 4 12 rectfill
        [/CIEBasedDEFG << /WhitePoint [.950455927 1 1.089057751]
           /MatrixABC [.4123908 .2126390 .0193308 .3575843 .7151687 .1191948 .1804808 .0721923 .9505322]
           /Table [2 2 2 2 [[<000000FF0000000000FF0000> <000000FF0000000000FF0000>]
                            [<000000FF0000000000FF0000> <000000FF0000000000FF0000>]]]
        >>] setcolorspace 0 1 0 .5 setcolor 8 0 4 12 rectfill
    )");
    assert(red(output, 1, 6) == 255 && output.rgba[4*(6*12+1)+1] == 0);
    assert(red(output, 5, 6) == 188 && red(output, 9, 6) == 188);
    output = preview_page(rasterizer, R"(
        << /ProcessColorModel /DeviceCMYK >> setpagedevice
        {pop 0} setblackgeneration {} setundercolorremoval
        .25 .25 .25 setrgbcolor 0 0 6 12 rectfill
        0 0 0 .75 setcmykcolor 6 0 6 12 rectfill
    )");
    assert(red(output, 3, 6) == 255 && red(output, 8, 6) == 64);

    output = preview_page(rasterizer, R"(
        << /ShadingType 2 /Coords [2 0 10 0] /ColorSpace /DeviceGray /Background [0]
           /Function << /FunctionType 2 /Domain [0 1] /N 1 >> >> shfill
    )");
    assert(red(output, 0, 6) == 255 && red(output, 11, 6) == 255);
    assert(red(output, 2, 6) < 20 && red(output, 9, 6) > 235);
    output = preview_page(rasterizer, R"(
        << /PatternType 2 /Shading <<
           /ShadingType 3 /Coords [6 6 4 6 6 0] /ColorSpace /DeviceGray /Background [.25]
           /Function << /FunctionType 3 /Domain [0 1] /Bounds [.5] /Encode [0 1 0 1]
                /Functions [<< /FunctionType 2 /Domain [0 1] /C0 [0] /C1 [0] /N 1 >>
                            << /FunctionType 2 /Domain [0 1] /C0 [1] /C1 [1] /N 1 >>]
           >> >> >> matrix makepattern setpattern 1 1 10 10 rectfill
    )");
    assert(red(output, 0, 0) == 255 && red(output, 1, 1) == 64);
    assert(red(output, 6, 6) == 255 && red(output, 3, 6) == 0);
    output = preview_page(rasterizer, R"(
        2 2 8 8 rectclip
        << /ShadingType 1 /Matrix [8 0 0 8 2 2] /ColorSpace /DeviceGray
           /Function << /FunctionType 0 /Domain [0 1 0 1] /Range [0 1]
                         /Size [2 2] /BitsPerSample 8 /DataSource <00FF00FF> >>
        >> shfill
    )");
    assert(red(output, 1, 6) == 255 && red(output, 10, 6) == 255);
    assert(red(output, 2, 6) < 20 && red(output, 9, 6) > 235);
}
