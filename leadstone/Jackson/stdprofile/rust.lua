-- DOMBuild standard profile: Rust
return {
    name = "rust",
    version = "1",

    extensions = {
        source = { ".rs" },
        header = {}
    },

    discover_toolchain = function(ctx)
        return ctx.toolchain:find({
            compiler = { "rustc" },
            linker = { "cc", "clang", "gcc" },
            package_manager = { "cargo" }
        })
    end,

    compile = function(ctx, source, object)
        return ctx.action {
            kind = "compile",
            inputs = { source },
            outputs = { object },
            argv = {
                ctx.tools.compiler,
                "--crate-type=lib",
                source,
                "-o", object,
                table.unpack(ctx.flags.compile or {})
            }
        }
    end,

    link = function(ctx, objects, output)
        return ctx.action {
            kind = "link",
            inputs = objects,
            outputs = { output },
            argv = {
                ctx.tools.compiler,
                table.unpack(objects),
                "-o", output,
                table.unpack(ctx.flags.link or {})
            }
        }
    end,

    default_flags = {
        compile = { "--edition", "2021" },
        link = {}
    }
}
