function equal(actual, expected, label) {
    if (actual !== expected) throw new Error(`${label}: got ${actual}, expected ${expected}`);
}

function some(option) {
    equal(option.tag, -2n, "expected Some");
    return option.payload;
}

function stale(call, label) {
    try {
        call();
    } catch (error) {
        if (error instanceof TypeError && /disposed/.test(error.message)) return;
        throw error;
    }
    throw new Error(`${label}: disposed handle was accepted`);
}

export async function verify(program) {
    const tree = program.tree(undefined);
    const counts = (clicks, extra, submits, label) => {
        equal(program.counts(undefined).join(","), `${clicks},${extra},${submits}`, label);
    };
    program.mount(tree);
    const button = some(program.button(tree));
    const nativeButton = button.nodes[0];
    const input = some(program.field(tree));
    const form = some(program.form(tree));
    const canvas = some(program.canvas(tree));
    equal(program.button_count(tree), 2, "query prelude aliases");

    program.set_button(button)(true);
    equal(program.read_button(button), true, "typed button disable");
    nativeButton.click();
    counts(0, 0, 0, "disabled button");
    program.set_button(button)(false);
    const listener = program.add(button);
    nativeButton.click();
    counts(1, 1, 0, "declarative and explicit listeners");
    program.remove(listener);
    nativeButton.click();
    counts(2, 1, 0, "explicit listener removal");
    program.add(button);

    program.input_set(input)("changed");
    equal(program.input_value(input), "changed", "typed input setter");
    program.reset(form);
    equal(program.input_value(input), "seed", "typed form reset");
    program.submit(form);
    counts(2, 1, 1, "typed submit and preventDefault");
    equal(program.dimensions(canvas).join(","), "4,3", "typed canvas dimensions");
    program.draw(canvas);
    equal(canvas.nodes[0].getContext("2d").getImageData(0, 0, 1, 1).data[3], 255, "typed canvas drawing");

    program.unmount(tree);
    equal(nativeButton.isConnected, false, "tree unmounted");
    nativeButton.click();
    counts(2, 1, 1, "unmount stopped all listeners");
    program.mount(tree);
    program.mount(tree);
    nativeButton.click();
    counts(3, 2, 1, "remount did not duplicate listeners");
    program.dispose(tree);
    nativeButton.click();
    counts(3, 2, 1, "disposal stopped all listeners");
    stale(() => program.mount(tree), "original tree");
    stale(() => program.read_button(button), "query alias");
    stale(() => program.button(tree), "query context");

    equal(await program.incoming(true), 42n, "native Promise fulfillment");
    equal(await program.incoming(false), 9n, "native Promise rejection normalized and caught");
    equal(await program.outgoing(undefined), 42n, "JyML Promise passed to host");
    const readNested = program.nested(undefined);
    await new Promise(resolve => setTimeout(resolve, 0));
    equal(readNested(undefined), 42n, "nested Promise retains its payload type");
}
