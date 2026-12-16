{!DynIDL:Foobar}
{!HeaderOnlyCLib:foo.h}

Foobar:NewType("SumType", function(ctx)
   ctx.new_variant("Fizz", Foobar.Types.Int64)
   ctd.new_variant("Buzz", Foobar.Types.Callable({Int64, Int64}, Void))
end)
