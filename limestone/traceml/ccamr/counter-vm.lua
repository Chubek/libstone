{!Trace#dispatch}
{!TraceGreen#dispatch:(program)}
{!TraceRed#dispatch:(remaining, acc)}
{!TraceBlue#dispatch:(bias)}
function dispatch(program, remaining, acc, bias)
  while remaining > 0 do
    ltrace.merge()
    -- Toy countdown ISA: the low bits select the scaling factor in a
    -- threshold instruction. This interpreter dispatches Add3 or Double.
    local opcode = remaining * (program & 3)
    if ltrace.guard(opcode > ltrace.stage(bias + 2)) then
      ltrace.store(acc, ltrace.op("Add", ltrace.load(acc), 3))
    else
      acc = acc * 2
    end
    remaining = remaining - 1
  end
  return acc
end
