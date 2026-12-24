
def tui(state, fields, buttons):
    import curses

    def draw(win):
        entries = list(fields)
        choices = len(entries) + len(buttons)
        cursor = 0
        message = ""
        while True:
            win.erase()
            height, width = win.getmaxyx()
            menu = [f"{fields[s][0]}: {state[s]}" for s in entries]
            menu.extend(f"[{b[0]}]" for b in buttons)
            try:
                result = display(state)
            except Exception as e:
                result = str(e)
            lines = [NAME + "   ↑/↓ select   Enter edit/run   q quit", *menu, "", *result.splitlines()]
            # Scroll the selection into view even on a small terminal.
            start = max(0, cursor + 4 - height)
            for y, line in enumerate(lines[start:start+max(0, height-2)]):
                style = curses.A_REVERSE if y+start == cursor+1 else curses.A_NORMAL
                win.addnstr(y, 0, line, max(0, width-1), style)
            win.addnstr(max(0, height-2), 0, message, max(0, width-1))
            key = win.getch()
            message = ""
            if key in (ord("q"), 27):
                return
            if not choices:
                continue
            if key in (curses.KEY_UP, ord("k")):
                cursor = (cursor - 1) % choices
            elif key in (curses.KEY_DOWN, ord("j")):
                cursor = (cursor + 1) % choices
            elif key in (10, 13, curses.KEY_ENTER):
                try:
                    if cursor < len(entries):
                        s = entries[cursor]
                        curses.echo()
                        try:
                            text = win.getstr(height-1, 0, min(1024, width-1)).decode()
                        finally:
                            curses.noecho()
                        state[s] = int(text) if fields[s][1] == "Int" else text
                    else:
                        press(state, buttons, buttons[cursor-len(entries)][0])
                except Exception as e:
                    message = str(e)

    curses.wrapper(draw)
