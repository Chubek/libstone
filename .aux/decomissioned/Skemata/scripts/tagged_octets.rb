# A format-defined tag followed by an otherwise unchanged payload.
action = extens1bl("skemata.action")
if action == "generate"
  raise "tagged_octets does not provide code generation"
end

tag = extens1bl("skemata.aspects")["envelope"]
if !tag || tag.empty?
  raise "tagged_octets needs a nonempty envelope tag"
end

input = extens1bl("skemata.input")
if action == "serialize"
  tag + input
else
  if !input.start_with?(tag)
    raise "payload is missing the envelope tag"
  end
  if action == "validate"
    ""
  else
    input.byteslice(tag.bytesize, input.bytesize - tag.bytesize)
  end
end
