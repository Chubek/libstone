"""The Amalgam8 adapter engine: lower AMIR into one target language.

The renderer is fully data-driven by the target's template tables
(docs/adapter.md section 3). It never hardcodes any particular language's
syntax. ``Renderer.adapt`` walks an AMIR document and emits source text.
"""

from collections import defaultdict

from .amir import escape_string, validate_amir, AmirError


def _words(name):
    """Split an identifier into lowercase words for case conversion."""
    out, current = [], ""
    for ch in name:
        if ch in "_-":
            if current:
                out.append(current.lower())
                current = ""
        elif ch.isupper():
            if current:
                out.append(current.lower())
            current = ch
        else:
            current += ch
    if current:
        out.append(current.lower())
    return out or ["x"]


def sanitize(name, identifier):
    """Apply the target's identifier style and reserved-word escaping."""
    if not name:
        return name
    style = identifier.get("style", "verbatim")
    words = _words(name)
    if style == "snake_case":
        result = "_".join(words)
    elif style == "lowerCamel":
        result = words[0] + "".join(w.capitalize() for w in words[1:])
    elif style == "UpperCamel":
        result = "".join(w.capitalize() for w in words)
    else:  # verbatim
        result = name
    reserved = set(identifier.get("reserved", []))
    if result in reserved:
        if identifier.get("escape") == "prefix":
            result = identifier.get("prefix", "") + result
        else:
            result = result + "_"
    return result


class Renderer:
    def __init__(self, amir, target, paradigm=None):
        if target.data.get("kind") == "native-bridge":
            raise AmirError(f"{target.id} is a native kernel AOT target, not an AMIR renderer; "
                            "use the Amalgam8 kernel precompiler")
        if isinstance(amir, dict) and amir.get("source_semantics") == "functional-v1":
            raise AmirError("use adapt() for functional-v1 units")
        problems = validate_amir(amir)
        if problems:
            raise AmirError("invalid AMIR:\n  " + "\n  ".join(problems))
        self.amir = amir
        self.t = target.data
        self.target = target
        self.paradigm = paradigm
        self.fmt = self.t["format"]
        self.lit = self.t["literals"]
        self.ops = self.t["operators"]
        self.types = self.t["types"]
        self.ident = self.t["identifier"]
        self.decls = self.t["declarations"]
        self.stmts = self.t["statements"]
        self.exprs = self.t["expressions"]
        self.name = amir["name"]

    # -- context ------------------------------------------------------------
    def _ctx(self, level=0, **overrides):
        ctx = defaultdict(str)
        ctx.update({
            "nl": "\n",
            "lbrace": "{",
            "rbrace": "}",
            "block_open": self.fmt["block_open"],
            "block_close": self.fmt["block_close"],
            "block_colon": self.fmt["block_colon"],
            "else_kw": self.fmt["else_kw"],
            "member": self.fmt["member"],
            "ptr_member": self.fmt["ptr_member"],
            "sep": self.fmt["statement_end"],
            "prefix": self.fmt["decl_prefix"],
            "comment": self.fmt["comment"],
            "true_lit": self.lit["true"],
            "false_lit": self.lit["false"],
            "null_lit": self.lit["null"],
            "name": self.name,
            "NAME": self.name.upper(),
            "indent": self.fmt["indent"] * level,
        })
        ctx.update(overrides)
        return ctx

    def _format(self, template, level=0, **overrides):
        return template.format_map(self._ctx(level, **overrides))

    # -- types --------------------------------------------------------------
    def type(self, type_):
        if not type_:
            return ""
        kind = type_.get("kind", "named")
        name = type_.get("name", "")
        children = type_.get("children", [])
        if kind == "named":
            base = self.types["named"].get(name)
            if base is None:
                base = self._format(self.types["default"], name=name)
        elif kind == "pointer":
            inner = self.type(children[0]) if children else ""
            base = self._format(self.types["pointer"], inner=inner)
        elif kind == "array":
            inner = self.type(children[0]) if children else ""
            base = self._format(self.types["array"], inner=inner,
                                extent=str(type_.get("extent", 0)))
        elif kind == "function":
            ret = self.type(children[0]) if children else ""
            params = self.fmt["param_sep"].join(self.type(c) for c in children[1:])
            base = self._format(self.types["function"], ret=ret, params=params)
        elif kind == "opaque":
            base = self._format(self.types["opaque"], name=name)
        else:
            base = name
        quals = self.types.get("qualifiers", {})
        prefix = ""
        if type_.get("is_const"):
            prefix += quals.get("const", "")
        if type_.get("is_volatile"):
            prefix += quals.get("volatile", "")
        return prefix + base

    # -- expressions --------------------------------------------------------
    def expr(self, e):
        if not e:
            return ""
        kind = e.get("kind", "name")
        text = e.get("text", "")
        children = e.get("children", [])
        rendered = [self.expr(c) for c in children]

        if kind == "string":
            value = text = escape_string(text)
        else:
            value = text
        op = self.ops.get(text, text)

        ctx = dict(
            text=text, value=value, op=op, callee=text,
            lhs=rendered[0] if len(rendered) > 0 else "",
            rhs=rendered[1] if len(rendered) > 1 else "",
            operand=rendered[0] if len(rendered) > 0 else "",
            expr0=rendered[0] if len(rendered) > 0 else "",
            expr1=rendered[1] if len(rendered) > 1 else "",
            args=self.fmt["arg_sep"].join(rendered),
            target=rendered[0] if len(rendered) > 0 else "",
            field=text,
            index=rendered[1] if len(rendered) > 1 else "",
            exprs=self.fmt["arg_sep"].join(rendered),
        )
        template = self.exprs.get(kind)
        if template is None:
            return text
        return self._format(template, **ctx)

    # -- statements ---------------------------------------------------------
    def stmt(self, s, level=0):
        if not s:
            return ""
        kind = s.get("kind", "block")
        text = s.get("text", "")
        expr_nodes = s.get("expressions", [])
        rexpr = [self.expr(e) for e in expr_nodes]
        children = s.get("children", [])
        e0 = rexpr[0] if len(rexpr) > 0 else ""
        e1 = rexpr[1] if len(rexpr) > 1 else ""

        base = dict(
            name=sanitize(text, self.ident) if kind == "local" else "",
            text=text, value=text,
            type=self.type(s.get("type")),
            raw=text,
            expr0=e0, expr1=e1,
            exprs=self.fmt["arg_sep"].join(rexpr),
            target=e0,
            cond=e0,
        )

        if kind == "local" and rexpr:
            base["init"] = self.fmt["init_prefix"] + e0

        if kind == "block":
            items = self.fmt["stmt_sep"].join(self.stmt(c, level + 1) for c in children)
            base.update(items=items, statements=items)
        elif kind == "branch":
            then = self.stmt(children[0], level) if len(children) > 0 else ""
            if len(children) > 1:
                child1 = self.stmt(children[1], level)
                if self.fmt["block_open"]:
                    base["else"] = " " + self.fmt["else_kw"] + " " + child1
                else:
                    base["else"] = ("\n" + self.fmt["indent"] * level +
                                    self.fmt["else_kw"] + child1)
            base["then"] = then
        elif kind == "loop":
            body = self.stmt(children[0], level) if children else ""
            base["body"] = body

        template = self.stmts.get(kind)
        if template is None:
            return text
        return self._format(template, level=level, **base)

    # -- declarations -------------------------------------------------------
    def decl(self, d):
        kind = d.get("kind", "constant")
        raw_name = d.get("name", "")
        name = sanitize(raw_name, self.ident)
        type_str = self.type(d.get("type"))
        params = self.fmt["param_sep"].join(
            self._format(self.decls["param"],
                         type=self.type(p.get("type")),
                         name=sanitize(p.get("name", ""), self.ident))
            for p in d.get("parameters", []))
        signature = name + "(" + params + ")"

        fields = self.fmt["field_sep"].join(
            self._format(self.decls["field"],
                         type=self.type(p.get("type")),
                         name=sanitize(p.get("name", ""), self.ident))
            for p in d.get("parameters", []))

        cases = []
        for pair in d.get("enumerators", []):
            value_node = pair.get("value")
            value = self.expr(value_node) if value_node else ""
            init = self.fmt["init_prefix"] + value if value else ""
            cases.append(self._format(self.decls["enumerator"],
                                      name=sanitize(pair.get("name", ""), self.ident),
                                      value=value, init=init))
        cases_str = self.fmt["case_sep"].join(cases)

        init_node = d.get("initializer")
        init_expr = self.expr(init_node) if init_node else ""
        init = self.fmt["init_prefix"] + init_expr if init_expr else ""

        body_node = d.get("body")
        if body_node and body_node.get("kind") != "block":
            # The core emitter's block() wraps a non-block function body in
            # braces; mirror that so a bare `(return ...)` still gets a body.
            body_node = {"kind": "block", "text": "", "type": None,
                         "expressions": [], "children": [body_node]}
        body = self.stmt(body_node, 0) if body_node else ""

        ctx = dict(
            name=name, text=raw_name, value=raw_name,
            type=type_str, ret=type_str,
            params=params, signature=signature,
            fields=fields, cases=cases_str,
            init=init, expr0=init_expr,
            body=body, raw=d.get("raw", ""),
        )
        template = self.decls.get(kind)
        if template is None:
            return ""
        return self._format(template, **ctx)

    # -- whole unit ---------------------------------------------------------
    def adapt(self):
        parts = []
        pre = self._format(self.t["preamble"]).rstrip("\n")
        if pre:
            parts.append(pre)
        rendered = [self.decl(d) for d in self.amir.get("declarations", [])]
        body = self.fmt["decl_sep"].join(r for r in rendered if r != "")
        if body:
            parts.append(body.rstrip("\n"))
        if self.amir.get("mode") == "cli":
            entry = self.amir.get("entry") or ""
            cli = self._format(self.t["entry"], level=1, text=entry).rstrip("\n")
            if cli:
                parts.append(cli)
        post = self._format(self.t["postamble"]).rstrip("\n")
        if post:
            parts.append(post)
        return "\n".join(parts) + "\n"


def adapt(amir, target, paradigm=None):
    """Render ``amir`` (dict) with ``target`` (:class:`~.targets.Target`)."""
    if isinstance(amir, dict) and amir.get("source_semantics") == "functional-v1":
        from .functional import emit_functional
        return emit_functional(amir, target)
    return Renderer(amir, target, paradigm).adapt()


def adapt_file(amir_path, targets_dir, target_id, out_path=None, schema=None):
    """Convenience: load AMIR + target + paradigm, render, optionally write."""
    from .amir import load_amir
    from .targets import load_target, load_paradigm, default_schema_path
    amir = load_amir(amir_path)
    target = load_target(targets_dir, target_id, schema=schema)
    paradigm = load_paradigm(targets_dir, target.data["paradigm"])
    source = adapt(amir, target, paradigm)
    if out_path is not None:
        import pathlib
        pathlib.Path(out_path).write_text(source, encoding="utf-8")
    return source


# Default schema path is re-exported for callers that want jsonschema checking.
def _schema(targets_dir=None):
    from .targets import default_schema_path
    return default_schema_path(targets_dir)
