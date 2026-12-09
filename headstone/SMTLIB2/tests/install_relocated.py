"""Build and run an independent C++17 CMake consumer of a moved install."""

import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile


cmake, ctest, build, cxx, generator, config, cxx_flags, link_flags = sys.argv[1:]
env = dict(os.environ)
for name in ("DESTDIR", "CPATH", "CPLUS_INCLUDE_PATH", "C_INCLUDE_PATH",
             "LIBRARY_PATH", "CMAKE_PREFIX_PATH", "SMTLIB2_DIR", "SMTLIB2_ROOT"):
    env.pop(name, None)
config_args = ["--config", config] if config else []
ctest_config = ["-C", config] if config else []

with tempfile.TemporaryDirectory(prefix="smtlib2-install-") as temp:
    work = Path(temp)
    original = work / "initial prefix"
    relocated = work / "relocated prefix"
    source = work / "consumer source"
    binary = work / "consumer build"

    def run(*args):
        subprocess.run(args, cwd=work, env=env, check=True)

    run(cmake, "--install", build, "--prefix", original, *config_args)
    original.rename(relocated)
    shutil.copytree(Path(__file__).with_name("install_consumer"), source)
    run(cmake, "-S", source, "-B", binary, "-G", generator,
        f"-DTEST_PREFIX={relocated}", f"-DCMAKE_CXX_COMPILER={cxx}",
        f"-DCMAKE_BUILD_TYPE={config}", f"-DCMAKE_CXX_FLAGS={cxx_flags}",
        f"-DCMAKE_EXE_LINKER_FLAGS={link_flags}")
    run(cmake, "--build", binary, "--parallel", "1", *config_args)
    run(ctest, "--test-dir", binary, "--output-on-failure", "--no-tests=error", *ctest_config)
