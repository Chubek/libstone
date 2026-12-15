"""
type_inference.py
=================
Constraint-based type inference for statically-typed and gradually-typed languages.

Theory
------
Hindley-Milner type inference with extensions:
  - Algorithm W (constraint generation + unification)
  - Let-polymorphism (generalization at let-bindings)
  - Rank-1 polymorphism (prenex quantification)
  - Row polymorphism for records (optional)
  - Gradual typing (unknown type ⊤)e variable
      e grammar:
  τ ::= α                      type variable
      | Int | Bool | String    base types
      | τ₁ → τ₂                function type
      | τ₁ × τ₂                product (tuple)
      | τ₁ + τ₂                sum (variant)
      | μα. τ                  recursive type
      | ∀α. τ                  type scheme (not a type)
      | ⊤                      unknown (gradual typing)

Integration with existing infrastructure:
  - Uses support/unification.py for constraint solving
  - Feeds validator/ with typing judgments
  - Supports transformer/ type-directed specialization
  - Provides analyzer/ with type-based alias analysis

Quick start
-----------
  # Parse an expression
  expr = App(
      Lam("x", Var("x")),
      IntLit(42)
  )

  # Infer
  engine = TypeInferenceEngine()
  ty, constraints = engine.infer(expr)
  solution = engine.solve(constraints)
  final_ty = engine.apply_solution(solution, ty)

  print(final_ty)  # Int
"""

from __future__ import annotations

import itertools
from abc import ABC, abstractmethod
from dataclasses import dataclass, field
from enum import Enum, auto
from typing import (
    Any,
    Callable,
    Dict,
    FrozenSet,
    Iterable,
    List,
    Mapping,
    Optional,
    Set,
    Tuple,
    TypeVar,
    Union,
)

# Assume the existing unification module is available
try:
    from domainlet.fekern.semantic.unification import (
        Term,
        Var as UnifVar,
        Compound,
        Substitution,
        unify,
        unify_many,
        rewrite_term,
    )
    _UNIFICATION_AVAILABLE = True
except ImportError:
    _UNIFICATION_AVAILABLE = False
    # stubs for standalone use
    Term = Any
    UnifVar = None
    Compound = None
    Substitution = None


__all__ = [
    # Type representations
    "Type",
    "TVar",
    "TCon",
    "TApp",
    "TFun",
    "TProd",
    "TSum",
    "TRec",
    "TUnknown",
    "TypeScheme",
    # Expression AST (example)
    "Expr",
    "Var",
    "Lam",
    "App",
    "Let",
    "IntLit",
    "BoolLit",
    "If",
    "Tuple",
    "Case",
    # Type environment
    "TypeEnv",
    # Constraint system
    "Constraint",
    "EqualityConstraint",
    "InstanceConstraint",
    # Inference engine
    "TypeInferenceEngine",
    "TypeError",
    "UnificationError",
]

# ──────────────────────────────────────────────────────────────────────────────
# Errors
# ──────────────────────────────────────────────────────────────────────────────


class TypeError(Exception):
    """Raised when type inference or checking fails."""


class UnificationError(TypeError):
    """Raised when two types cannot be unified."""


# ──────────────────────────────────────────────────────────────────────────────
# Type Representations
# ──────────────────────────────────────────────────────────────────────────────


class Type(ABC):
    """Abstract base for all types."""

    @abstractmethod
    def free_vars(self) -> Set[str]:
        """Return the set of free type variables."""

    @abstractmethod
    def substitute(self, subst: Dict[str, "Type"]) -> "Type":
        """Apply a substitution σ: TVar → Type."""

    @abstractmethod
    def to_unif_term(self) -> Term:
        """Convert to a unification Term for constraint solving."""

    @abstractmethod
    def __eq__(self, other: Any) -> bool:
        pass

    @abstractmethod
    def __hash__(self) -> int:
        pass

    @abstractmethod
    def __repr__(self) -> str:
        pass


@dataclass(frozen=True)
class TVar(Type):
    """Type variable α."""

    name: str

    def free_vars(self) -> Set[str]:
        return {self.name}

    def substitute(self, subst: Dict[str, Type]) -> Type:
        return subst.get(self.name, self)

    def to_unif_term(self) -> Term:
        if _UNIFICATION_AVAILABLE:
            return UnifVar(self.name)
        return self.name  # fallback

    def __repr__(self) -> str:
        return self.name


@dataclass(frozen=True)
class TCon(Type):
    """Type constant (Int, Bool, String, etc.)."""

    name: str

    def free_vars(self) -> Set[str]:
        return set()

    def substitute(self, subst: Dict[str, Type]) -> Type:
        return self

    def to_unif_term(self) -> Term:
        if _UNIFICATION_AVAILABLE:
            return Compound(self.name, [])
        return self.name

    def __repr__(self) -> str:
        return self.name


@dataclass(frozen=True)
class TApp(Type):
    """Type application C τ₁ ... τₙ (for parameterized types like List[Int])."""

    constructor: Type
    args: Tuple[Type, ...]

    def free_vars(self) -> Set[str]:
        fv = self.constructor.free_vars()
        for arg in self.args:
            fv |= arg.free_vars()
        return fv

    def substitute(self, subst: Dict[str, Type]) -> Type:
        return TApp(
            self.constructor.substitute(subst),
            tuple(a.substitute(subst) for a in self.args),
        )

    def to_unif_term(self) -> Term:
        if _UNIFICATION_AVAILABLE:
            con_term = self.constructor.to_unif_term()
            arg_terms = [a.to_unif_term() for a in self.args]
            if isinstance(con_term, Compound):
                return Compound(con_term.functor, con_term.args + arg_terms)
            return Compound("app", [con_term] + arg_terms)
        return ("app", self.constructor, *self.args)

    def __repr__(self) -> str:
        args_str = ", ".join(repr(a) for a in self.args)
        return f"{self.constructor}[{args_str}]"


@dataclass(frozen=True)
class TFun(Type):
    """Function type τ₁ → τ₂."""

    param: Type
    result: Type

    def free_vars(self) -> Set[str]:
        return self.param.free_vars() | self.result.free_vars()

    def substitute(self, subst: Dict[str, Type]) -> Type:
        return TFun(self.param.substitute(subst), self.result.substitute(subst))

    def to_unif_term(self) -> Term:
        if _UNIFICATION_AVAILABLE:
            return Compound("->", [self.param.to_unif_term(), self.result.to_unif_term()])
        return ("->", self.param, self.result)

    def __repr__(self) -> str:
        p = repr(self.param)
        if isinstance(self.param, TFun):
            p = f"({p})"
        return f"{p} → {self.result}"


@dataclass(frozen=True)
class TProd(Type):
    """Product type τ₁ × τ₂ × ... (tuple)."""

    components: Tuple[Type, ...]

    def free_vars(self) -> Set[str]:
        fv: Set[str] = set()
        for c in self.components:
            fv |= c.free_vars()
        return fv

    def substitute(self, subst: Dict[str, Type]) -> Type:
        return TProd(tuple(c.substitute(subst) for c in self.components))

    def to_unif_term(self) -> Term:
        if _UNIFICATION_AVAILABLE:
            return Compound("*", [c.to_unif_term() for c in self.components])
        return ("*", *self.components)

    def __repr__(self) -> str:
        return " × ".join(repr(c) for c in self.components)


@dataclass(frozen=True)
class TSum(Type):
    """Sum type τ₁ + τ₂ (variant/union)."""

    alternatives: Tuple[Type, ...]

    def free_vars(self) -> Set[str]:
        fv: Set[str] = set()
        for a in self.alternatives:
            fv |= a.free_vars()
        return fv

    def substitute(self, subst: Dict[str, Type]) -> Type:
        return TSum(tuple(a.substitute(subst) for a in self.alternatives))

    def to_unif_term(self) -> Term:
        if _UNIFICATION_AVAILABLE:
            return Compound("+", [a.to_unif_term() for a in self.alternatives])
        return ("+", *self.alternatives)

    def __repr__(self) -> str:
        return " + ".join(repr(a) for a in self.alternatives)


@dataclass(frozen=True)
class TRec(Type):
    """Recursive type μα. τ."""

    var: str
    body: Type

    def free_vars(self) -> Set[str]:
        return self.body.free_vars() - {self.var}

    def substitute(self, subst: Dict[str, Type]) -> Type:
        subst_filtered = {k: v for k, v in subst.items() if k != self.var}
        return TRec(self.var, self.body.substitute(subst_filtered))

    def to_unif_term(self) -> Term:
        if _UNIFICATION_AVAILABLE:
            return Compound("rec", [UnifVar(self.var), self.body.to_unif_term()])
        return ("rec", self.var, self.body)

    def __repr__(self) -> str:
        return f"μ{self.var}. {self.body}"


@dataclass(frozen=True)
class TUnknown(Type):
    """Unknown type ⊤ (gradual typing)."""

    def free_vars(self) -> Set[str]:
        return set()

    def substitute(self, subst: Dict[str, Type]) -> Type:
        return self

    def to_unif_term(self) -> Term:
        if _UNIFICATION_AVAILABLE:
            return Compound("unknown", [])
        return "⊤"

    def __repr__(self) -> str:
        return "⊤"


# ── Type Schemes (prenex polymorphism) ────────────────────────────────────────


@dataclass(frozen=True)
class TypeScheme:
    """
    Type scheme ∀α₁...αₙ. τ

    Represents a polymorphic type where the listed variables are universally
    quantified. Used for let-polymorphism.
    """

    quantified: FrozenSet[str]
    body: Type

    def free_vars(self) -> Set[str]:
        return self.body.free_vars() - self.quantified

    def instantiate(self, fresh_supply: Callable[[], str]) -> Type:
        """Replace quantified variables with fresh type variables."""
        subst = {alpha: TVar(fresh_supply()) for alpha in self.quantified}
        return self.body.substitute(subst)

    @classmethod
    def monomorphic(cls, ty: Type) -> "TypeScheme":
        return cls(quantified=frozenset(), body=ty)

    def __repr__(self) -> str:
        if not self.quantified:
            return repr(self.body)
        vars_str = " ".join(sorted(self.quantified))
        return f"∀{vars_str}. {self.body}"


# ── Canonical Base Types ──────────────────────────────────────────────────────

T_INT = TCon("Int")
T_BOOL = TCon("Bool")
T_STRING = TCon("String")
T_UNIT = TCon("Unit")
T_FLOAT = TCon("Float")


# ──────────────────────────────────────────────────────────────────────────────
# Expression AST (Core Minimal Language)
# ──────────────────────────────────────────────────────────────────────────────


class Expr(ABC):
    """Abstract base class for expressions."""


@dataclass(frozen=True)
class Var(Expr):
    name: str


@dataclass(frozen=True)
class Lam(Expr):
    param: str
    body: Expr
    param_ty: Optional[Type] = None  # Optional type annotation


@dataclass(frozen=True)
class App(Expr):
    func: Expr
    arg: Expr


@dataclass(frozen=True)
class Let(Expr):
    name: str
    value: Expr
    body: Expr


@dataclass(frozen=True)
class IntLit(Expr):
    value: int


@dataclass(frozen=True)
class BoolLit(Expr):
    value: bool


@dataclass(frozen=True)
class If(Expr):
    cond: Expr
    then_branch: Expr
    else_branch: Expr


@dataclass(frozen=True)
class Tuple(Expr):
    elements: Tuple[Expr, ...]


@dataclass(frozen=True)
class Case(Expr):
    """Pattern match / variant elimination."""
    scrutinee: Expr
    branches: Tuple[Tuple[str, str, Expr], ...]  # (tag, binder, expr)


# ──────────────────────────────────────────────────────────────────────────────
# Type Environment
# ──────────────────────────────────────────────────────────────────────────────


class TypeEnv:
    """
    Immutable mapping from term variable names to TypeSchemes.
    Supports scoping and extension.
    """

    def __init__(self, bindings: Optional[Mapping[str, TypeScheme]] = None):
        self._bindings: Dict[str, TypeScheme] = dict(bindings) if bindings else {}

    def extend(self, var: str, scheme: TypeScheme) -> "TypeEnv":
        new_bindings = dict(self._bindings)
        new_bindings[var] = scheme
        return TypeEnv(new_bindings)

    def extend_monomorphic(self, var: str, ty: Type) -> "TypeEnv":
        return self.extend(var, TypeScheme.monomorphic(ty))

    def lookup(self, var: str) -> Optional[TypeScheme]:
        return self._bindings.get(var)

    def free_vars(self) -> Set[str]:
        fv: Set[str] = set()
        for scheme in self._bindings.values():
            fv |= scheme.free_vars()
        return fv

    def substitute(self, subst: Dict[str, Type]) -> "TypeEnv":
        new_bindings = {
            var: TypeScheme(
                quantified=scheme.quantified,
                body=scheme.body.substitute(
                    {k: v for k, v in subst.items() if k not in scheme.quantified}
                ),
            )
            for var, scheme in self._bindings.items()
        }
        return TypeEnv(new_bindings)

    def __repr__(self) -> str:
        items = ", ".join(f"{k}: {v}" for k, v in self._bindings.items())
        return f"{{{items}}}"


# ──────────────────────────────────────────────────────────────────────────────
# Constraint System
# ──────────────────────────────────────────────────────────────────────────────


class Constraint(ABC):
    """Abstract type constraint generated during AST traversal."""

    @abstractmethod
    def substitute(self, subst: Dict[str, Type]) -> "Constraint":
        pass


@dataclass(frozen=True)
class EqualityConstraint(Constraint):
    """τ₁ ≡ τ₂"""
    lhs: Type
    rhs: Type
    origin: Optional[Expr] = None

    def substitute(self, subst: Dict[str, Type]) -> "EqualityConstraint":
        return EqualityConstraint(
            self.lhs.substitute(subst),
            self.rhs.substitute(subst),
            self.origin,
        )

    def __repr__(self) -> str:
        return f"{self.lhs} ≡ {self.rhs}"


@dataclass(frozen=True)
class InstanceConstraint(Constraint):
    """τ ⪯ σ (τ is an instance of type scheme σ)"""
    inferred: Type
    scheme: TypeScheme
    origin: Optional[Expr] = None

    def substitute(self, subst: Dict[str, Type]) -> "InstanceConstraint":
        return InstanceConstraint(
            self.inferred.substitute(subst),
            TypeScheme(
                quantified=self.scheme.quantified,
                body=self.scheme.body.substitute(
                    {k: v for k, v in subst.items() if k not in self.scheme.quantified}
                ),
            ),
            self.origin,
        )

    def __repr__(self) -> str:
        return f"{self.inferred} ⪯ {self.scheme}"


# ──────────────────────────────────────────────────────────────────────────────
# Inference Engine
# ──────────────────────────────────────────────────────────────────────────────


class TypeInferenceEngine:
    """
    Constraint-based type inference with Let-polymorphism.
    """

    def __init__(self, var_prefix: str = "τ"):
        self._var_prefix = var_prefix
        self._counter = 0

    def fresh_var(self) -> TVar:
        self._counter += 1
        return TVar(f"{self._var_prefix}{self._counter}")

    def fresh_name(self) -> str:
        self._counter += 1
        return f"{self._var_prefix}{self._counter}"

    def reset(self) -> None:
        self._counter = 0

    def generalize(self, env: TypeEnv, ty: Type) -> TypeScheme:
        """
        Generalize type `ty` over all free variables not bound in `env`.
        ∀α₁...αₙ. ty where {α₁...αₙ} = free_vars(ty) \\ free_vars(env).
        """
        quantified = ty.free_vars() - env.free_vars()
        return TypeScheme(quantified=frozenset(quantified), body=ty)

    # ── Constraint Generation ─────────────────────────────────────────────────

    def generate(
        self, env: TypeEnv, expr: Expr
    ) -> Tuple[Type, List[Constraint]]:
        """
        Traverse the AST and generate typing constraints.
        Returns: (inferred_type, constraints_list)
        """
        if isinstance(expr, IntLit):
            return T_INT, []

        if isinstance(expr, BoolLit):
            return T_BOOL, []

        if isinstance(expr, Var):
            scheme = env.lookup(expr.name)
            if scheme is None:
                raise TypeError(f"Unbound identifier: '{expr.name}'")
            instantiated = scheme.instantiate(self.fresh_name)
            return instantiated, []

        if isinstance(expr, Lam):
            param_ty = expr.param_ty if expr.param_ty is not None else self.fresh_var()
            ext_env = env.extend_monomorphic(expr.param, param_ty)
            body_ty, body_cs = self.generate(ext_env, expr.body)
            return TFun(param_ty, body_ty), body_cs

        if isinstance(expr, App):
            func_ty, func_cs = self.generate(env, expr.func)
            arg_ty, arg_cs = self.generate(env, expr.arg)
            res_ty = self.fresh_var()
            
            call_cs = [EqualityConstraint(func_ty, TFun(arg_ty, res_ty), origin=expr)]
            return res_ty, func_cs + arg_cs + call_cs

        if isinstance(expr, Let):
            val_ty, val_cs = self.generate(env, expr.value)
            
            # Solve value constraints locally to allow sound generalization
            val_subst = self.solve(val_cs)
            val_ty_solved = val_ty.substitute(val_subst)
            env_solved = env.substitute(val_subst)
            
            scheme = self.generalize(env_solved, val_ty_solved)
            ext_env = env.extend(expr.name, scheme)
            
            body_ty, body_cs = self.generate(ext_env, expr.body)
            return body_ty, val_cs + body_cs

        if isinstance(expr, If):
            cond_ty, cond_cs = self.generate(env, expr.cond)
            then_ty, then_cs = self.generate(env, expr.then_branch)
            else_ty, else_cs = self.generate(env, expr.else_branch)
            
            branch_cs = [
                EqualityConstraint(cond_ty, T_BOOL, origin=expr.cond),
                EqualityConstraint(then_ty, else_ty, origin=expr),
            ]
            return then_ty, cond_cs + then_cs + else_cs + branch_cs

        if isinstance(expr, Tuple):
            tys: List[Type] = []
            cs: List[Constraint] = []
            for elem in expr.elements:
                e_ty, e_cs = self.generate(env, elem)
                tys.append(e_ty)
                cs.extend(e_cs)
            return TProd(tuple(tys)), cs

        raise TypeError(f"Unknown expression form: {type(expr).__name__}")

    # ── Constraint Solver / Unifier ───────────────────────────────────────────

    def solve(self, constraints: List[Constraint]) -> Dict[str, Type]:
        """
        Solve a system of constraints using Robinson's unification with occurs check.
        Returns a mapping from type variable names to their solved Types.
        """
        subst: Dict[str, Type] = {}

        for c in constraints:
            c_sub = c.substitute(subst)
            if isinstance(c_sub, EqualityConstraint):
                s = self._unify_types(c_sub.lhs, c_sub.rhs, c_sub.origin)
                subst = self._compose_subst(s, subst)
            elif isinstance(c_sub, InstanceConstraint):
                inst = c_sub.scheme.instantiate(self.fresh_name)
                s = self._unify_types(c_sub.inferred, inst, c_sub.origin)
                subst = self._compose_subst(s, subst)

        return subst

    def _unify_types(
        self, t1: Type, t2: Type, origin: Optional[Expr] = None
    ) -> Dict[str, Type]:
        """Core type-level Robinson unification with occurs check."""
        if t1 == t2:
            return {}

        # Gradual typing: Unknown unifies with everything
        if isinstance(t1, TUnknown) or isinstance(t2, TUnknown):
            return {}

        if isinstance(t1, TVar):
            return self._bind_var(t1.name, t2, origin)

        if isinstance(t2, TVar):
            return self._bind_var(t2.name, t1, origin)

        if isinstance(t1, TFun) and isinstance(t2, TFun):
            s1 = self._unify_types(t1.param, t2.param, origin)
            s2 = self._unify_types(
                t1.result.substitute(s1),
                t2.result.substitute(s1),
                origin,
            )
            return self._compose_subst(s2, s1)

        if isinstance(t1, TApp) and isinstance(t2, TApp):
            if len(t1.args) != len(t2.args):
                raise UnificationError(
                    f"Arity mismatch between {t1} and {t2}"
                    + (f" at {origin}" if origin else "")
                )
            subst: Dict[str, Type] = self._unify_types(
                t1.constructor, t2.constructor, origin
            )
            for a1, a2 in zip(t1.args, t2.args):
                s = self._unify_types(
                    a1.substitute(subst), a2.substitute(subst), origin
                )
                subst = self._compose_subst(s, subst)
            return subst

        if isinstance(t1, TProd) and isinstance(t2, TProd):
            if len(t1.components) != len(t2.components):
                raise UnificationError(
                    f"Tuple size mismatch: {t1} and {t2}"
                    + (f" at {origin}" if origin else "")
                )
            subst = {}
            for c1, c2 in zip(t1.components, t2.components):
                s = self._unify_types(
                    c1.substitute(subst), c2.substitute(subst), origin
                )
                subst = self._compose_subst(s, subst)
            return subst

        raise UnificationError(
            f"Cannot unify types '{t1}' and '{t2}'"
            + (f" originating from {origin}" if origin else "")
        )

    def _bind_var(
        self, var_name: str, ty: Type, origin: Optional[Expr] = None
    ) -> Dict[str, Type]:
        """Occurs check and variable substitution binding."""
        if ty == TVar(var_name):
            return {}

        if var_name in ty.free_vars():
            # If not recursive type support, report cyclic type error
            if not isinstance(ty, TRec):
                raise UnificationError(
                    f"Occurs check failed: type variable '{var_name}' appears in '{ty}'"
                    + (f" at {origin}" if origin else "")
                )

        return {var_name: ty}

    @staticmethod
    def _compose_subst(
        s_new: Dict[str, Type], s_old: Dict[str, Type]
    ) -> Dict[str, Type]:
        """Compose two substitutions: s_new ∘ s_old."""
        result = {k: v.substitute(s_new) for k, v in s_old.items()}
        for k, v in s_new.items():
            if k not in result:
                result[k] = v
        return result

    # ── High-Level Pipeline ───────────────────────────────────────────────────

    def infer(self, expr: Expr, env: Optional[TypeEnv] = None) -> Type:
        """
        Infer the principal type of an expression under the given environment.
        """
        if env is None:
            env = TypeEnv()

        raw_ty, constraints = self.generate(env, expr)
        subst = self.solve(constraints)
        return raw_ty.substitute(subst)


# ──────────────────────────────────────────────────────────────────────────────
# Self-Test and Examples
# ──────────────────────────────────────────────────────────────────────────────


ADVERTISEMENT = {
    "name": "langsys.analyzer.type_inference",
    "version": "1.0.0",
    "capabilities": {
        "operations": ['infer_types', 'hindley_milner'],
        "input_types": ['ast'],
        "output_types": ['types', 'type-schemes'],
    },
    "resources": {"memory_mb": 64, "compute_intensity": "medium"},
    "endpoints": {},
    "metadata": {
        "layer": "analyzer",
        "device": "cpu",
        "operations": ['infer_types', 'hindley_milner'],
    },
}


def get_advertisement():
    return dict(ADVERTISEMENT)


if __name__ == "__main__":
    engine = TypeInferenceEngine()

    # 1. Identity function: λx. x  =>  τ1 → τ1
    id_expr = Lam("x", Var("x"))
    id_ty = engine.infer(id_expr)
    print(f"Identity: {id_expr} : {id_ty}")
    assert isinstance(id_ty, TFun)
    assert id_ty.param == id_ty.result

    # 2. Application: (λx. x) 42  =>  Int
    app_expr = App(id_expr, IntLit(42))
    app_ty = engine.infer(app_expr)
    print(f"Application: {app_expr} : {app_ty}")
    assert app_ty == T_INT

    # 3. Polymorphic Let: let id = λx. x in (id 42, id true)  =>  Int × Bool
    let_poly_expr = Let(
        "id",
        Lam("x", Var("x")),
        Tuple((App(Var("id"), IntLit(42)), App(Var("id"), BoolLit(True)))),
    )
    poly_ty = engine.infer(let_poly_expr)
    print(f"Let-polymorphism: {let_poly_expr} : {poly_ty}")
    assert poly_ty == TProd((T_INT, T_BOOL))

    # 4. Higher-order function: λf. λx. f (f x)  =>  (α → α) → α → α
    engine.reset()
    twice_expr = Lam("f", Lam("x", App(Var("f"), App(Var("f"), Var("x")))))
    twice_ty = engine.infer(twice_expr)
    print(f"Twice: {twice_expr} : {twice_ty}")
    assert isinstance(twice_ty, TFun)
    assert isinstance(twice_ty.param, TFun)

    # 5. Type error: 42 true
    bad_expr = App(IntLit(42), BoolLit(True))
    try:
        engine.infer(bad_expr)
        assert False, "Expected TypeError on applying integer as function"
    except TypeError as e:
        print(f"Caught expected type error: {e}")

    # 6. Occurs-check failure: λx. x x
    self_app = Lam("x", App(Var("x"), Var("x")))
    try:
        engine.infer(self_app)
        assert False, "Expected Occurs Check UnificationError"
    except UnificationError as e:
        print(f"Caught expected occurs check error: {e}")

    print("All type inference assertions executed successfully.")
