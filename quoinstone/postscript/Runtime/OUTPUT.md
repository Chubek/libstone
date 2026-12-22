# Recorded-page output SDK

`<postscript/output.hpp>` defines the host extension points. An `OutputSink`
receives a `RecordedPage` for each output page. A vector writer can consume
the marks directly. A raster backend implements `Rasterizer::rasterize` and
returns a `RasterPage`: positive pixel dimensions, top row first, pixels
left to right, tightly packed RGBA8 with straight alpha. Validate the returned
raster before passing its bytes to another encoder or device.

For example, a host with a rasterizer and an encoder can adapt them to a sink:

```cpp
#include <postscript/output.hpp>

namespace ps = quoinstone::postscript;

struct ImageSink final : ps::OutputSink {
    using WriteImage = void (*)(const ps::RasterPage&);

    ImageSink(ps::Rasterizer& rasterizer, WriteImage write_image)
        : rasterizer(rasterizer), write_image(write_image) {}

    void write_page(const ps::RecordedPage& page) override {
        auto image = rasterizer.rasterize(page);
        ps::validate_raster_page(image);
        write_image(image);
    }

    ps::Rasterizer& rasterizer;
    WriteImage write_image;
};
```

### Rendering semantics

- Marks are in paint order. Paths are already in device space. To fill,
  implicitly close open subpaths, using the nonzero or even-odd rule selected by
  the operation. Stroke using the paint-time CTM and recorded line width, cap,
  join, miter limit and dash. Applying the paint-time CTM directly to every
  stored path point would transform it twice.
- Intersect the optional device-space page rectangle with each clip entry
  using that entry's own rule. An empty clip path leaves an empty region.
  `width_points` and `height_points` describe the medium, and `x_dpi` and `y_dpi`
  describe the requested sampling resolution. Missing or unusable page-size
  and resolution pairs use Letter and 72 dpi defaults for medium geometry;
  there is no corresponding initial clip when the recorded `PageSize` is
  absent or unusable.
- `color_space` names the active family, and `color` contains its recorded
  components. `details["color_space"]` describes the parsed space where
  available (including ranges, base/alternate spaces and lookup data).
  `details["raster_color"]`, when present, gives the paint-time `space` and
  `components` for preview. It records alternate-space and lookup results,
  CIE XYZ followed by the source white point, or the converted process CMYK
  components. No-paint Separation colors use `None`.
  `details["pattern"]` carries `type` and `matrix`, plus tiling parameters or
  a `shading` object. `pattern_underlying` describes the base space for
  uncolored tiling. The optional `pattern_cell` contains the device-space marks
  that the paint procedure produced for one cell, including its clip.
- `details["shading"]` describes a shading mark, including the fields recorded
  for its type and the shading-function dictionary or dictionaries, if present.
  `halftone`, `smoothness`, `black_generation` and `undercolor_removal`
  expose the corresponding recorded settings. Type 3 glyphs contribute the
  drawing marks their procedures produced; the snapshot is not a text model.
- Metadata preserves finite numbers, booleans, null, strings (including raw
  sample and threshold bytes), arrays and named dictionary entries. Names
  are represented by their bytes, and non-name/non-string dictionary keys
  are omitted. Procedures appear as `OpaqueOutputValue` with kind
  `procedure` or `empty-procedure`. Live files, inaccessible objects, cycles
  and values beyond the metadata depth limit are also represented as opaque
  values. A consumer that requires any unsupported effect or resource should
  report it; the SDK provides no fallback rendering. The source device shares
  some PostScript composites between marks, so their contents reflect the
  values visible at export.
- `RecordedPage::metadata` carries the named entries visible in
  `vm.output_metadata`, a normal PostScript dictionary initialized by the host
  session. Trusted operator modules can update it through the VM's dictionary
  API, for example `vm.dictionary_put(vm.output_metadata, "binding", "saddle-stitch")`.
  The current values are projected at each physical page emission, including
  blank pages. The metadata is descriptive; the transport performs no device
  actions. Its interpretation belongs to the host consumer. A VM without
  `output_metadata` produces an empty map.

### Runtime bridge and wire format

`Runtime/output.lua` returns `encode_page(vm, marks, page_device)`. A host
wrapping the recording device's `output(erase)` calls it for each physical
page with the device's current marks and current page-device settings, before
erasing the marks. Blank pages use the same path. The encoder reads the recording
and returns a single binary string without retaining pages. On invalid core
data or when a format or VM budget is exceeded, export fails explicitly.
`decode_recorded_page` consumes exactly one string and throws
`std::invalid_argument` for malformed records.

The internal transport is versioned independently of the C++ types. QPS1
uses little-endian 32-bit unsigned counts and byte lengths, little-endian
IEEE 754 binary64 reals, and raw single-byte tags. A string is a byte length
followed by that many bytes; embedded NUL bytes are valid. A list is an entry
count followed by its entries. A flag is one byte (`0` or `1`).

| Record | Fields in order |
|---|---|
| Page | `QPS1` magic, width, height, horizontal dpi, vertical dpi, list of marks, page metadata object |
| Mark | Operation (`0` fill, `1` even-odd fill, `2` stroke, `3` shading), six CTM reals, initial-clip flag and optional width and height, list of clip entries, path, color-space string, list of component reals, stroke width, cap byte, join byte, miter limit, dash offset, list of dash reals, metadata object, pattern-cell flag and optional list of cell marks |
| Clip entry | Even-odd flag (`0` means nonzero), path |
| Path | List of segments; each starts with an operation byte (`0` move, `1` line, `2` cubic, `3` close), followed by 2, 2, 6, or 0 coordinate reals respectively |
| Metadata object | List of pairs consisting of a string key and a tagged value; keys must be unique |
| Tagged value | `0` null; `1` false; `2` true; `3` signed 64-bit two's-complement integer; `4` real; `5` string; `6` list of tagged values; `7` metadata object; `8` opaque-kind string |

The format limits a page to 1 MiB and 65,535 total list entries, including
metadata properties, and limits nesting to 16 pattern cells and metadata depth
24. Decoding validates lengths before allocations, rejects unknown tags and
trailing data, and checks finite coordinates, page geometry and core
paint parameters. It does not interpret opaque resources or validate the
renderability of arbitrary PostScript metadata.

### Running the bridge test

From the repository root:

```sh
c++ -std=c++17 -Iquoinstone/postscript/include -Iheadstone/CCAMR/include \
  quoinstone/postscript/tests/output-api.cpp quoinstone/postscript/src/output.cpp \
  -o /tmp/opencode/postscript-output-api
/tmp/opencode/postscript-output-api quoinstone/postscript
```
