"""Emit fixed-width row offsets and data for the Amalgam8 entity lookup."""
from html.entities import html5


names = sorted(name[:-1] for name in html5 if name.endswith(';'))
rows = [
    f'{name}={",".join(str(ord(scalar)) for scalar in html5[name + ";"])};'
    for name in names
]
width = len(str(sum(map(len, rows))))
offsets = []
offset = 0
for row in rows:
    offsets.append(f'{offset:0{width}d}')
    offset += len(row)

print(f'''(module JyMLMarkupEntities
  (export jym_entity_data jym_entity_offsets jym_entity_width jym_entity_count)
  (fn (ptr (const char)) jym_entity_data () (return (string "{"".join(rows)}")))
  (fn (ptr (const char)) jym_entity_offsets () (return (string "{"".join(offsets)}")))
  (fn int jym_entity_width () (return {width}))
  (fn int jym_entity_count () (return {len(rows)})))''')
