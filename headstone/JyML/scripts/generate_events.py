"""Generate the compiler's catalog of typed browser event bindings."""

events = (
    ("click", "onClick", "*"),
    ("input", "onInput", "input textarea select"),
    ("keydown", "onKeydown", "*"),
    ("submit", "onSubmit", "form"),
)

print("""(module JyMLEventCatalog
  (export jy_event_count jy_event_id jy_event_name jy_event_method
    jy_event_runtime jy_event_tags)
  (import "Storage.am8")""")
print(f"  (fn int jy_event_count () (return {len(events)}))")
print("""  (fn int jy_event_id (((ptr (const char)) name))
    (block""")
for index, (name, _, _) in enumerate(events, 1):
    print(f'      (if (call jy_same name "{name}") (return {index}))')
print("      (return 0)))")

for function, values in (
    ("jy_event_name", (name for name, _, _ in events)),
    ("jy_event_method", (method for _, method, _ in events)),
    ("jy_event_runtime", (f"event_on_{name}" for name, _, _ in events)),
    ("jy_event_tags", (tags for _, _, tags in events)),
):
    print(f"  (fn (ptr (const char)) {function} ((int event))\n    (block")
    for index, value in enumerate(values, 1):
        print(f'      (if (== event {index}) (return "{value}"))')
    print('      (return "")))')
print(")")
