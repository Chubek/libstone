# Importable domainlets

An importable domainlet is a small form library generated at build time and imported by an
ordinary Tilly program:

```tly
G:Import(){domainlets.geometry};
geometry:RectArea(width: 3, height: 4);   -- prints 12
```

### Sources and build output

Specs live in `domainlet-src/<name>.domain` (JSON). The build runs
`scripts/gen_domainlets.pl`, which writes `domainlets/<name>.lua` and
`domainlets/index.json`. `domainlets/` is generated and ignored by git.

```json
{
  "schema": 1,
  "name": "geometry",
  "description": "Plane geometry helpers",
  "constants": { "Pi": 3.141592653589793 },
  "forms": {
    "RectArea": {
      "args": { "width": "expression", "height": "expression" },
      "result": "width * height"
    },
    "Upper": { "raw": true, "result": "string.upper(payload)" }
  }
}
```

`result` is a trusted Lua expression evaluated inside the generated form
handler. Named arguments and constants are bound as locals; `payload` is
bound when `"raw": true`. Argument types are
`number`, `string`, `boolean`, or `expression` (which accepts a literal or a
Tilly binding name and is resolved from the procedure frame). Constants are
exposed as zero-argument forms. `body` forms are not supported.

Run the generator directly to refresh the output:

```sh
perl scripts/gen_domainlets.pl --source domainlet-src --output domainlets
```

### Importing

The module path is `domainlets.<name>`. The alias defaults to the final
component, so `G:Import(){domainlets.geometry}` binds `geometry`. An explicit
alias works too: `G:Import(Geo){domainlets.geometry}`.

Build-generated domainlets are embedded in the Tilly library bundle, so they
work without configuration. External domainlets are found through the
comma-separated `TILLY_DOMAINLET_PATH` environment variable (directories
containing `<name>.lua`), and through a `domainlets` directory next to the
`tilly` executable. Missing domainlets fail closed with a diagnostic naming
the searched directories. Search order is: embedded modules, then
`TILLY_DOMAINLET_PATH` entries in order, then the executable-relative
directory. A domainlet module is trusted Lua; do not point
`TILLY_DOMAINLET_PATH` at an untrusted directory.

### Generated module shape

The generated file is an ordinary Tilly form module:

```lua
return {
  forms = { RectArea = true, Pi = true },
  options = { RectArea = { width = "expression", height = "expression" } },
  lower = function(f)
    -- returns function(env) ... end
  end,
}
```

`scripts/gen_domainlets.pl` validates names, argument types and results, is
idempotent, and removes stale generated modules when a spec disappears.
`tests/domainlets.sh` covers generation, importing, implicit aliases,
constants, raw payloads, frame binding, the runtime path and missing
domainlets.
