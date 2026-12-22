"""A Python SDK plugin usable from either input language."""


def register(sdk):
    sdk.library("Triple", 'operator triple Int -> Int "3 * a0"')

    def repeat(ctx):
        value, count = ctx["args"]
        n = int(count)
        if not 1 <= n <= min(ctx["budget"], 32):
            raise ValueError("repeat count out of range")
        result = []
        for i in range(n):
            target = ctx["name"] if i == n-1 else f'{ctx["name"]}_step{i}'
            result.append(f"let {target} triple {value}")
            value = target
        return "\n".join(result)

    sdk.method("triplings", repeat)
    sdk.backend("outputs", lambda ir: ",".join(map(str, ir["outputs"])) + "\n")
