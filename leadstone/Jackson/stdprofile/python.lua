-- DOMBuild standard profile: Python
return {
    name = "python",
    version = "1",

    extensions = {
        source = { ".py", ".pyw" },
        header = {}
    },

    discover_toolchain = function(ctx)
        return ctx.toolchain:find({
            interpreter = { "python3", "python" }
        })
    end,

    -- Python is interpreted; no compilation needed for direct mode
    run = function(ctx, source)
        return ctx.action {
            kind = "run",
            inputs = { source },
            outputs = {},
            argv = {
                ctx.tools.interpreter,
                source
            }
        }
    end,

    -- For packaging: compile to .pyc
    compile = function(ctx, source, object)
        return ctx.action {
            kind = "bytecode",
            inputs = { source },
            outputs = { object },
            argv = {
                ctx.tools.interpreter,
                "-m", "py_compile",
                source
            }
        }
    end
}
