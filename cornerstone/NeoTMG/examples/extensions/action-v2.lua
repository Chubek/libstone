assert(kind == "action-v2")
assert(model.version == 2)
if model.remaining == "x" then
    return '{"ok":true,"consume":1,"word":"x","text":"X","state":{"seen":true}}'
end
return '{"ok":false}'
