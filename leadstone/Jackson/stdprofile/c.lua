-- DOMBuild standard profile: C
return {
    name = "c",
    version = "1",

    extensions = {
        source = { ".c" },
        header = { ".h" }
    },

    discover_toolchain = function(ctx)
        return ctx.toolchain:find({
            compiler = { "cc", "clang", "gcc" },
            linker = { "cc", "clang", "gcc" },
            archiver = { "ar" }
        })
    end,

    compile = function(ctx, source, object)
        return ctx.action {
            kind = "compile",
            inputs = { source },
            outputs = { object },
            argv = {
                ctx.tools.compiler,
                "-c", source,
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
                ctx.tools.linker,
                table.unpack(objects),
                "-o", output,
                table.unpack(ctx.flags.link or {})
            }
        }
    end,

    default_flags = {
        compile = { "-Wall", "-Wextra", "-std=c17" },
        link = {}
    }
}
