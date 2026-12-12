export function verify(program) {
    const expected = {
        class: 42n, await: 42n, default: 42n, foreign: 42n, folded: 42n,
        skipped: true, unary_result: 42n, short_result: true, curried_result: 42n,
        captured_result: 100000n, order: 34n, trace: 1234n,
    };
    for (const [name, value] of Object.entries(expected)) {
        if (program[name] !== value) {
            throw new Error(`${name}: got ${program[name]}, expected ${value}`);
        }
    }
    function trap(call, type = RangeError) {
        try {
            call();
        } catch (error) {
            if (error instanceof type) return error;
            throw error;
        }
        throw new Error(`expected a ${type.name}`);
    }
    const errors = [trap(program.fail), trap(program.fail_bounds), trap(program.fail_pattern, TypeError)];
    if (program.current_trace() !== 1234n) throw new Error("argument ran after a failing partial application");
    return errors;
}
