-- Load into a CCAMR state with ccamr_bridge::install before running passes.
local seq = {}
function seq.verify(source) return seq_native("std.verify.check", source) end
function seq.analyze(source) return seq_native("std.analysis.facts", source) end
function seq.fold(source) return seq_native("std.rewrite.fold", source) end
function seq.format(source) return seq_native("std.meta.parse", source) end
function seq.transform(source, callback)
    seq.verify(source)
    local result = callback(source, seq)
    return seq.format(result)
end
return seq
