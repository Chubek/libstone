import os
import subprocess
import sys
import tempfile
from pathlib import Path
from archcompute import Engine, Options, Resource, U32, ADD

SOURCE = """computeir 1
input a u32 41
input b u32 41
let c add a b
let d sum c
output c
output d
"""


def main():
    with Engine() as e:
        options = Options(tile_words=9, integer_proofs=True, synth_selection=True)
        a = list(range(41))
        b = [0xffffffff] * 41
        result = e.run(SOURCE, {"a": a, "b": b}, options)
        expected = tuple((v-1) & 0xffffffff for v in a)
        assert result["outputs"]["c"] == (U32, expected)
        assert result["outputs"]["d"] == (U32, (sum(expected) & 0xffffffff,))
        assert all(t["proof"] and t["selection_proof"] and t["scores"] for t in result["plan"])
        e.register(Resource("python.add", "python.add", "Python callback", op_mask=1<<ADD),
                   lambda typ, op, x, y: [(p+q)&0xffffffff for p,q in zip(x,y)])
        assert e.run(SOURCE.replace("let d sum c\n", "").replace("output d\n", ""),
                     {"a": a, "b": b}, Options(only_resource="python.add"))["outputs"]["c"][1] == expected
        with tempfile.TemporaryDirectory() as d:
            journal = str(Path(d)/"profile")
            e.save_profiles(journal)
            with Engine() as another:
                another.load_profiles(journal)
                assert another.run(SOURCE, {"a": a, "b": b})["outputs"]["c"][1] == expected
        if e.lib.ac_ipc_available() and os.name == "posix" and len(sys.argv)>1:
            req_r, req_w = os.pipe()
            res_r, res_w = os.pipe()
            proc = subprocess.Popen([sys.argv[1],"serve",str(req_r),str(res_w)], pass_fds=(req_r,res_w))
            os.close(req_r);os.close(res_w)
            try:
                remote = Resource("remote", "remote", "Child worker")
                with Engine(cpu=False) as ee:
                    ee.add_ipc(remote, res_r, req_w, 5000)
                    os.close(res_r);res_r=-1
                    os.close(req_w);req_w=-1
                    r=ee.run(SOURCE, {"a":a,"b":b}, Options(tile_words=11))
                    assert r["outputs"]["c"][1]==expected
                assert proc.wait(timeout=10)==0
            finally:
                if res_r>=0:os.close(res_r)
                if req_w>=0:os.close(req_w)
                if proc.poll() is None:proc.kill();proc.wait()
    print("Python embedding, proofs, scripted callback, profile persistence, IPC process passed")

if __name__=="__main__":
    main()
