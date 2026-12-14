LIB = asdl.lib.new "std.frontend"

local P = asdl.lib.require("std.passes")
local D = asdl.lib.require("std.diagnostics")
local I = asdl.lib.require("std.ir")
local S = asdl.lib.require("std.frontend_syntax")
local T = asdl.lib.require("std.frontend_types")
local A = asdl.lib.require("std.frontend_analysis")
local B = asdl.lib.require("std.frontend_lower")
local ANF = asdl.lib.require("std.transform.anf")
local CC = asdl.lib.require("std.transform.closureconv")

-- One manager per language configuration. Both the source and options are
-- covered by the caller's revision when caching is enabled.
function LIB.New(options)
    local o = options or {}
    local passes = {}
    local function stage(name,dep,run,verify)
        local fn = (o.stages or {})[name] or run
        passes[#passes+1] = {
            name=name,requires=dep and {dep} or {},verify=verify,
            cache=o.cache,effects=o.cache and {reads={source=true,configuration=true}} or nil,
            run=function(input,values)
                if dep then input = values[dep] end
                return fn(input,o)
            end
        }
    end
    if not o.surface then
        stage("preprocess",nil,function(src) return S.Preprocess(src,o.defines) end)
        stage("lex","preprocess",S.Lex)
        stage("layout","lex",S.Layout)
        stage("parse","layout",S.Parse)
        stage("abstract","parse",S.Abstract)
    end
    local start
    if not o.surface then start="abstract" end
    stage("disambiguate",start,function(x) return S.Disambiguate(x,o.select) end)
    stage("desugar","disambiguate",S.Desugar)
    stage("expand","desugar",function(x) return S.Expand(x,o.macros or {}) end)
    stage("resolve","expand",function(x)
        local free = I.Free(x)
        assert(not next(free),"unbound name "..tostring(next(free)))
        return I.Alpha(x)
    end)
    stage("infer","resolve",T.Infer)
    stage("specialize","infer",T.Specialize)
    stage("typed","specialize",T.Infer)
    stage("elaborate","typed",function(info) return T.Elaborate(info,o.layouts) end)
    stage("analysis","elaborate",function(x)
        local report = A.Analyze(x,o)
        report.root = x
        return report
    end)
    stage("canonical","analysis",function(report) return A.Canonicalize(report.root) end)
    stage("anf","canonical",ANF.ANormalize)
    stage("closures","anf",CC.ClosureConvert)
    stage("firstOrder","closures",B.Defunctionalize)
    stage("lower","firstOrder",B.Lower,B.Verify)
    if o.graphs or o.graphAnalysis then
        local graphs = asdl.lib.require("std.graphs")
        stage("graphs","lower",function(program)
            return graphs.Generate(program,o.graphs~=true and o.graphs or nil)
        end)
        if o.graphAnalysis then
            local analysis = asdl.lib.require("std.analysis.program")
            stage("graphAnalysis","graphs",function(bundle)
                return analysis.Analyze(bundle,o.graphAnalysis~=true and o.graphAnalysis or nil)
            end)
        end
    end
    return P.New(passes)
end

function LIB.Compile(input,options)
    local o = options or {}
    local manager = LIB.New(o)
    local mark = D.Checkpoint()
    local ok,results,stats = pcall(P.Run,manager,input,
        {revision=o.revision,verify=o.verify,diagnostics=D})
    if not ok then
        if not D.FailedSince(mark) then D.Error(tostring(results),o.node) end
        error(results,0)
    end
    return results.lower,results,stats
end

asdl.signlib(LIB)
return LIB
