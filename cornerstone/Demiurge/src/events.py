
def press(state, buttons, label):
    for i, (name, slot, _) in enumerate(buttons):
        if name == label:
            state[slot] = evaluate(state)[1][i]
            return
    raise ValueError(f"unknown button {label}")


def display(state):
    return "\n".join(map(render, evaluate(state)[0]))
