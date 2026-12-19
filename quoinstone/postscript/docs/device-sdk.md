# PostScript Device Driver SDK

Use `<postscript/device.hpp>` and link `Quoinstone::Postscript`. A
`DeviceDriver` represents a host-selected printer, finishing device, or virtual
device. `DeviceJobSink` adapts one driver job to `OutputSink`. The SDK does not
discover devices, load drivers, or provide transports. The host chooses the
driver and backend; a concrete driver can open them in `begin_job()`.

## Job options and page delivery

Before opening a job, the sink checks the requested page format, duplex mode,
media ID, copy count, and ordered list of finishing operations and profiles
against the driver's advertised `DeviceCapabilities`. A copy count starts at
one, with `max_copies` inclusive. A missing media request leaves stock
selection to the driver. To require an explicit stock or reject an unsupported
combination (for example, heavier stock with a particular fold), override
`validate_job_options()` and throw `std::invalid_argument`. Capability
reporting and option validation should be side-effect-free. Drivers can further
check device availability when opening and page-dependent constraints when a
page arrives or at `finish()`.

Driver-defined finishing profiles are exact, advertised names paired with a
typed operation such as `saddle_stitch`, `perfect_bind`, or `trim`. A driver can
expose profiles for a binding method, fold pattern, or cut preset; an empty
profile matches an explicitly advertised default. The driver validates ordering
and combinations and defines what each profile means. The sink delivers one
logical page at a time: copy expansion, collation, duplex placement, scaling,
imposition, and machine commands are the driver's or host workflow's
responsibility. A selected media ID does not change `RecordedPage` dimensions
or the interpreter's page setup.

The host selects one advertised delivery form per job:

| `DevicePageFormat` | Driver callback | Input |
| --- | --- | --- |
| `recorded` | `write_recorded_page` | The deferred `RecordedPage`, including page dimensions and marks. Drivers should reject any marks they cannot handle. |
| `rgba_raster` | `write_raster_page` | A page from the host-supplied `Rasterizer`. The sink checks dimensions and exact RGBA8 buffer length before the callback. |
| `logical_page` | `write_logical_page` | Only the logical page number, for finishers that need document structure and get their sheets separately. It does not report sheet arrival or physical sheet order. |

Page numbers are one-based, in sink delivery order. Copies and duplex do not
change the callback count. Callbacks are synchronous, and page data and job
options are borrowed for the duration of a call; copy them to retain them.
Keep the driver and rasterizer alive until the sink is destroyed. Serialize
calls to the sink and do not call it from its callbacks. The driver manages
whether multiple jobs can use the same physical device.

## Lifecycle and failure

For a complete PostScript document, `submit_device_document(job, source)`
uses a fresh `Session` with the ready `DeviceJobSink` as its output. It
finishes the job on success and cancels it on a PostScript error, returning
the original `Result`, including the error offset. Host exceptions propagate
after cleanup. An optional `SessionOptions` can set the stack limit and
operator registry; leave its output unset.

When driving a persistent session or supplying recordings directly:

1. Construct the sink, then explicitly call `begin_job()`. This validates the
   options and opens a job. If a driver throws before returning a live
   `DeviceJob`, its `begin_job()` must clean up any partially opened resources.
2. Provide the active sink to a producer, or call `write_page()` with retained
   recordings. If the producer reports a document error, call `cancel()` rather
   than `finish()`. To validate an entire document before opening the device,
   record all pages first and submit them only when evaluation succeeds.
3. Call `finish()` after successful delivery to complete the job. Call
   `cancel()` to abandon it. An active sink cancels on destruction.

`PageCollector` from `<postscript/output.hpp>` is an `OutputSink` for that
record-first workflow. Construct it with a maximum page count and pass it to
the session. It copies each page; on reaching the limit it throws
`std::length_error` and retains the pages already collected. Inspect
`pages()`, discard them with `clear()`, or transfer them with `take_pages()`
before submitting a successful document. The limit bounds page count, not the
memory used by their contents. As with other sink failures, a session does
not roll back execution or retry pages after the exception.

The sink is single-use. A begin, rasterization, delivery, or finish failure
sets its state to `failed` and propagates the original exception. If a live
job was returned, the sink calls its `cancel()` before releasing it.
`DeviceJob::cancel()` must tolerate a failed page or a partially completed
finish and must not throw. It should release resources and make a best-effort
request to abandon unfinished work. Already-printed pages or performed
finishing operations may be irreversible; the sink does not retry an uncertain
submission. A successful `finish()` means the driver accepted completion under
its own transport contract; it need not mean that hardware has finished.

Here is how to submit existing recordings using an already configured driver:

```cpp
using namespace quoinstone::postscript;

void submit(DeviceDriver& driver, const std::vector<RecordedPage>& pages,
            DeviceJobOptions options, Rasterizer* rasterizer = nullptr) {
    DeviceJobSink job(driver, options, rasterizer);
    job.begin_job();
    for (const auto& page : pages) {
        job.write_page(page);
    }
    job.finish();
}
```

[`examples/mock-bookbinder.cpp`](../examples/mock-bookbinder.cpp) implements
an in-memory saddle stitcher. A custom `bindingprofile` operator labels
eight recorded pages, which a `Session` submits to the driver. The
driver validates those labels and the host's stock and finishing options,
requires complete four-page signatures, and reports a two-booklet,
two-sheet plan. Page labels are application data; only the host selects
the driver and authorizes job options.

## Physical printing through CUPS

[`examples/cups-device.cpp`](../examples/cups-device.cpp) is a concrete
`DeviceDriver` for a host-selected CUPS/IPP destination that accepts PDF.
Compile the example source into the embedding application and link CUPS 2.x,
Cairo (with PDF support), and `Quoinstone::Postscript`. The host supplies an
already selected `cups_dest_t` and a `Rasterizer` for the marks it supports.

```cpp
#include "cups-device.hpp"

using namespace quoinstone::postscript;

Result print(cups_dest_t& destination, Rasterizer& rasterizer, std::string_view source) {
    examples::CupsDeviceDriver driver(destination, rasterizer, "PostScript document");
    DeviceJobOptions options;
    options.media = DeviceMedia{"na_letter_8.5x11in"}; // Use an ID from driver.capabilities().
    DeviceJobSink job(driver, options);
    return submit_device_document(job, source);
}
```

The adapter checks PDF submission, supported stock, duplex mode, and
copy count against the destination's reported capabilities. It accepts
`recorded` pages so it can check each `PageSize` against the selected
stock before rasterizing. It composites the raster onto white and lays
it out at the stock's physical dimensions in a temporary PDF. The printer
or queue manages printable margins, copies, and duplex placement. The
adapter does not advertise finishing profiles.

The adapter does not create an IPP job until interpretation and local PDF
staging succeed. If submission fails after CUPS returns a job ID, it makes
a best-effort `Cancel-Job` request on a fresh connection, then releases the
local spool. A successful return means CUPS accepted the PDF; query the
destination separately for physical completion.

The [software IPP smoke test](../tests/cups-device.cpp) uses a fixture
rasterizer and submits two Letter pages to a disposable destination. From
`quoinstone/postscript`, with CUPS and Cairo development files installed:

```sh
cmake -S . -B build -DPOSTSCRIPT_BUILD_REPL=OFF
cmake --build build --target quoinstone_postscript
c++ -std=c++17 -Iinclude $(pkg-config --cflags cairo cups) \
  examples/cups-device.cpp tests/cups-device.cpp build/libquoinstone_postscript.a \
  $(pkg-config --libs cairo cups) -o build/cups-device-test
mkdir -p build/ipp-spool
ippeveprinter -n localhost -r off -p 19863 -f application/pdf -k \
  -d build/ipp-spool 'PostScript fixture'
```

Run `build/cups-device-test ipp://localhost:19863/ipp/print` from another
terminal while the software printer is running. On a fresh spool, it should
leave one two-page PDF.
