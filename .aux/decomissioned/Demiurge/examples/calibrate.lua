{!Demiurge:"calibrate"}
local d = require("ldemiurge")
local app = d.profiles.create("CLI")
app:import("Calibration")
app:arg("x", "Int", "Measurement")
app:synthesize("y", "affine", "x", 0, 3, 1, 5, 4, 11)
app:let("result", "magnitude", "y")
app:emit("result")
return app
