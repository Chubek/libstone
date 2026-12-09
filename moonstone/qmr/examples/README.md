# QMR runnable examples

This directory contains input templates and sample data for the QMR renderer
in the parent directory. Build that renderer once; there is no separate
implementation or build under examples.

From the libstone root:

    cmake -S moonstone/qmr -B build-qmr -DQMR_BUILD_TOOLS=ON
    cmake --build build-qmr --parallel
    ./build-qmr/qmr moonstone/qmr/examples/greeting.qmr --define name=QMR
    ./build-qmr/qmr moonstone/qmr/examples/templating-simple.qmr \
        --data moonstone/qmr/examples/data.json
    ./build-qmr/qmr moonstone/qmr/examples/layout.qmr \
        --data moonstone/qmr/examples/data.json --root moonstone/qmr/examples

| Example | What it shows |
| --- | --- |
| greeting.qmr | Interpolation from one CLI-defined string: Hello, QMR! |
| templating-simple.qmr | String, numeric, and boolean fields from data.json |
| layout.qmr | Escaped HTML values, loops, and parameterized includes |
| item.qmr | An include partial, rendered with vars.item set by its caller |
| data.json | Sample data shared by the standalone and layout examples |

See [the QMR README](../README.md) for the template syntax, API, and runtime
limits. Use only trusted templates with the Lua execution path.
