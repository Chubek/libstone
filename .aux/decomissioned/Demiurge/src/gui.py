
def gui(state, fields, buttons):
    import tkinter as tk
    from tkinter import ttk
    try:
        root = tk.Tk()
    except tk.TclError as e:
        raise ValueError(str(e)) from e
    root.title(NAME)
    box = ttk.Frame(root, padding=16)
    box.pack(fill="both", expand=True)
    values = {}
    for slot, (title, kind) in fields.items():
        ttk.Label(box, text=title).pack(anchor="w")
        values[slot] = tk.StringVar(value=str(state[slot]))
        ttk.Entry(box, textvariable=values[slot]).pack(fill="x")
    result = tk.StringVar()

    def update(label=None):
        try:
            new = state.copy()
            for s, (_, kind) in fields.items():
                text = values[s].get()
                new[s] = int(text) if kind == "Int" else text
            if label is not None:
                press(new, buttons, label)
            result.set(display(new))
            state.update(new)
            for s in fields:
                values[s].set(str(state[s]))
        except Exception as e:
            result.set(str(e))

    ttk.Button(box, text="Evaluate", command=update).pack(fill="x", pady=6)
    for name, _, _ in buttons:
        ttk.Button(box, text=name, command=lambda n=name: update(n)).pack(fill="x")
    ttk.Label(box, textvariable=result, wraplength=480).pack(anchor="w", pady=10)
    root.bind("<Return>", lambda event: update())
    update()
    root.mainloop()
