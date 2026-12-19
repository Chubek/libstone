-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/xyshow/index.html sha256=9300b6e00937edb595772763b26cdb9eef551d076c6709e9f005ca76bc312cb0
{!PSCommand#apply:"xyshow"}
{!PSStack:"string numarray ->"}
{!PSStack:"string numstring ->"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if n < 2 then return nil, "stackunderflow" end
  local text = s[n - 1]
  if vm.composite_kind(text) ~= "string" then return nil, "typecheck" end
  if not text.readable then return nil, "invalidaccess" end
  -- Only the pairs corresponding to characters are consumed.  In particular,
  -- unrelated trailing array elements need not be numbers (PLRM 3, xyshow).
  local sequence = s[n]
  local kind = vm.composite_kind(sequence)
  if (kind == "array" or kind == "packedarray") and sequence.length > 2 * text.length then
    sequence = vm.composite_view(sequence, 0, 2 * text.length)
  end
  local displacements, err = vm.graphics.number_sequence(sequence)
  if not displacements then return nil, err end
  if #displacements < 2 * text.length then return nil, "rangecheck" end
  local ok
  ok, err = vm.font_resources.text(text, {displacements = displacements})
  if not ok then return nil, err end
  s[n - 1], s[n] = nil, nil
  return true
end
return {name = "xyshow", apply = apply}
