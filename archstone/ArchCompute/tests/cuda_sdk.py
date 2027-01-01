import os

from archcompute import Engine, Options, U32


SOURCE = """computeir 1
input a u32 257
input b u32 257
let c mul a b
let s sum c
output c
output s
"""


def main():
    required = "ARCHCOMPUTE_REQUIRE_CUDA" in os.environ
    with Engine(cpu=False) as engine:
        assert engine.cuda_available()
        try:
            count = engine.discover_cuda()
        except RuntimeError as error:
            if required or not str(error).startswith("cannot load CUDA driver:"):
                raise
            print(error)
            return 77
        devices = engine.resources()
        assert count == len(devices)
        if not devices:
            assert not required, "required physical CUDA GPU unavailable"
            print("No visible CUDA devices")
            return 77
        for device in devices:
            assert device.id.startswith("cuda.")
            a = list(range(257))
            expected = tuple(n * 3 for n in a)
            result = engine.run(SOURCE, {"a": a, "b": [3] * 257},
                                Options(only_resource=device.id, tile_words=97))
            assert result["outputs"] == {"c": (U32, expected), "s": (U32, (sum(expected),))}
            assert all(tile["resource"] == device.id for tile in result["plan"])
            print(f"{device.label}: Python CUDA execution passed")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
