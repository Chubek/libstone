# Reference miniature

The Python 3.10+ program implements the Curry–Howard presentation of implicational natural deduction over atomic propositions. It synthesizes the formula of a proof term using a lexical tuple context. Intro adds a hypothesis and wraps the resulting type in implication; Hyp retrieves a de Bruijn-indexed hypothesis; Apply requires a function proof of P → Q and a proof of P, then yields Q. The empty initial context ensures admitted claims have no open assumptions.

There is no axiom constructor, solver oracle, arbitrary theorem factory, IO parser, equality, quantification, induction, HOL or dependent type backend. The checked result is an ordinary formula; it is not an unforgeable capability and must not be trusted without rerunning check. Python object mutation or code executing in-process is outside the threat model. The node/depth counters illustrate bounds, not a hardened sandbox.

Run from Henpecked:
```sh
python3 reference/mini_kernel.py
python3 -m unittest discover -s tests -p 'test_*.py' -v
```

Extension exercise: implement conjunction intro/elimination with explicit proof nodes, then disjunction with case-bound hypotheses. Prove soundness of the new rules before adding them. Do not equate this example with the eventual HOL foundation or the illustrative artifact format.
