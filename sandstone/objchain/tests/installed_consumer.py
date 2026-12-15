"""Verify that a separate CMake project can use the installed public API."""

import pathlib
import subprocess
import sys
import tempfile


cmake, build, config, with_xtl, xtl_source, fixture, *flags = sys.argv[1:]
with tempfile.TemporaryDirectory(prefix="objchain-consumer-") as directory:
    root = pathlib.Path(directory)
    prefix = root / "install"
    install = [cmake, "--install", build, "--prefix", str(prefix)]
    if config:
        install += ["--config", config]
    subprocess.run(install, check=True)
    if with_xtl == "ON" and xtl_source:
        # Bundled Xtl is EXCLUDE_FROM_ALL: install its package separately, as
        # required of users who do not already have an installed Xtl package.
        tools = [cmake, "--build", build, "--target", "xtlsh", "ildump", "tcl2c", "xtl-aot"]
        if config:
            tools += ["--config", config]
        subprocess.run(tools, check=True)
        xtl_install = [cmake, "--install", str(pathlib.Path(build) / "xtl"),
                       "--prefix", str(prefix)]
        if config:
            xtl_install += ["--config", config]
        subprocess.run(xtl_install, check=True)
    source = root / "consumer"
    source.mkdir()
    (source / "CMakeLists.txt").write_text(
        "cmake_minimum_required(VERSION 3.20)\n"
        "project(consumer C)\n"
        "find_package(ObjChain 0.1 CONFIG REQUIRED)\n"
        "add_executable(consumer main.c)\n"
        "target_link_libraries(consumer PRIVATE Sandstone::ObjChain)\n"
    )
    (source / "main.c").write_text(
        "#include <objchain/objchain_api.h>\n"
        "int main(int argc, char **argv) {\n"
        "    ObjChainError error;\n"
        "    ObjChainSourceLocation location = { .line = 1 };\n"
        "    if (objchain_link_relocatable(0, 0, 0, &error) != -1 || !error.message[0]) return 1;\n"
        "    if (argc == 3 && objchain_link_plan(argv[1], argv[2], &error)) return 2;\n"
        "    if (objchain_lookup_source(0, 0, &location, &error) != -1 || "
        "location.line || !error.message[0]) return 3;\n"
        "    if (objchain_link_script(0, 0, &error) != -1 || !error.message[0]) return 4;\n"
        "    return 0;\n"
        "}\n"
    )
    consumer_build = root / "build"
    subprocess.run([cmake, "-S", str(source), "-B", str(consumer_build),
                    f"-DCMAKE_PREFIX_PATH={prefix}",
                    f"-DCMAKE_BUILD_TYPE={config}", *flags], check=True)
    command = [cmake, "--build", str(consumer_build)]
    if config:
        command += ["--config", config]
    subprocess.run(command, check=True)
    executable = consumer_build / "consumer"
    if config and not executable.exists():
        executable = consumer_build / config / "consumer"
    if with_xtl == "ON":
        plan = root / "plan.txl"
        output = root / "linked.o"
        plan.write_text(f"link::mode relocatable\nlink::input {{{fixture}}}\n")
        subprocess.run([str(executable), str(plan), str(output)], check=True)
        assert output.read_bytes().startswith(b"\x7fELF")
    else:
        subprocess.run([str(executable)], check=True)
