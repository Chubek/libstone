# Installed SDK consumer

After installing Shiba30 into a prefix, run:

    cmake -S . -B build -DCMAKE_PREFIX_PATH=/absolute/path/to/prefix
    cmake --build build
    ./build/consumer

This consumer has no source-checkout dependency. It uses the independent
Pascal and Scheme profiles, a registered Tria provider, LibFront AST
verification, real MLVM scalar dialect export, and the LibLR lexer SDK.
The installed runtime needs the same LibYAML shared library used at build
time; use your platform's package manager or configure its library path.
