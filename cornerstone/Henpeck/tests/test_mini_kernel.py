import sys
import unittest
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "reference"))
from mini_kernel import Atom, Imp, Hyp, Intro, Apply, Limits, check, Rejected

P, Q, R = map(Atom, ("P", "Q", "R"))

def truth(f, env):
    if type(f) is Atom:
        return env[f.name]
    return not truth(f.premise, env) or truth(f.conclusion, env)

class TestMiniKernel(unittest.TestCase):
    def test_identity(self):
        self.assertEqual(check(Imp(P, P), Intro(P, Hyp(0))), Imp(P, P))
    def test_weakening(self):
        f = Imp(P, Imp(Q, P))
        self.assertEqual(check(f, Intro(P, Intro(Q, Hyp(1)))), f)
    def test_composition(self):
        f = Imp(Imp(P,Q), Imp(Imp(Q,R), Imp(P,R)))
        p = Intro(Imp(P,Q), Intro(Imp(Q,R), Intro(P, Apply(Hyp(1), Apply(Hyp(2), Hyp(0))))))
        self.assertEqual(check(f,p), f)
        for mask in range(8):
            self.assertTrue(truth(f, dict(zip(("P","Q","R"), (bool(mask & (1<<i)) for i in range(3))))))
    def test_wrong_claim(self):
        with self.assertRaises(Rejected): check(Imp(P,Q), Intro(P,Hyp(0)))
    def test_open_assumption(self):
        with self.assertRaises(Rejected): check(P,Hyp(0))
    def test_negative_index(self):
        with self.assertRaises(Rejected): check(Imp(P,P),Intro(P,Hyp(-1)))
    def test_bool_index(self):
        with self.assertRaises(Rejected): check(Imp(P,P),Intro(P,Hyp(False)))
    def test_wrong_application(self):
        with self.assertRaises(Rejected):
            check(Imp(Q,P), Intro(Q, Apply(Intro(P,Hyp(0)), Hyp(0))))
    def test_non_implication(self):
        with self.assertRaises(Rejected): check(Imp(P,P),Intro(P,Apply(Hyp(0),Hyp(0))))
    def test_forged_node(self):
        with self.assertRaises(Rejected): check(P, {"axiom":P})
    def test_bad_atom(self):
        with self.assertRaises(Rejected): check(Atom(""),Hyp(0))
    def test_limit(self):
        with self.assertRaises(Rejected): check(Imp(P,P),Intro(P,Hyp(0)),Limits(nodes=2))
    def test_depth(self):
        with self.assertRaises(Rejected): check(Imp(P,Imp(Q,P)),Intro(P,Intro(Q,Hyp(1))), Limits(depth=1))
    def test_cycle(self):
        p = Intro(P,Hyp(0))
        object.__setattr__(p,"body",p)  # corrupt object, exercises depth limit
        with self.assertRaises(Rejected): check(Imp(P,P),p)

if __name__ == "__main__":
    unittest.main()
