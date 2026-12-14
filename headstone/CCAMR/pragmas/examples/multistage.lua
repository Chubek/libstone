%{Pragma:MultiStage}
%{Pragma:Symbol}
%{Pragma:Constraint}

local exp = <| 1 + ?x |>
local spliced = { [:x] = 12 } <~ exp  -- Code containing 1 + 12
local result = <~ spliced            -- 13
-- <~ exp                            -- error: unbound hole :x

local fn = (<| function(a) return a + ?x * ?y end |>)
  ~> constraint(x, y)
       x > 12 and y > 0
     end

local partial = { [:x] = 13 } <~ fn   -- contract pending on :y
local ready = { [:y] = 2 } <~ partial
local f = <~ ready
assert(f(4) == 30)

-- { [:x] = 10 } <~ fn                -- error immediately: x > 12 is false

local types = require("types")
local exp2 = (<| ?a + 2 |>)
  ~> constraint(a)
       types.is_integral(a)
     end

-- Syntactic Sugars
local exp2_alt = (<| ?a + 2 |>)
    ~> [ :a | types.is_integral(a) ]
