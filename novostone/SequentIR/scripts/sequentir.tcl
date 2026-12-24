# Source after installing seq_xtl_install in an Xtl interpreter.
namespace eval seqir {
    proc verify {source} { seq_native std.verify.check $source }
    proc analyze {source} { seq_native std.analysis.facts $source }
    proc fold {source} { seq_native std.rewrite.fold $source }
    proc format {source} { seq_native std.meta.parse $source }
    proc transform {source callback} {
        verify $source
        set result [{*}$callback $source]
        return [format $result]
    }
}
