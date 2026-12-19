#!/usr/bin/env python3
"""Required real-browser WebGPU execution gate (no simulated fallback)."""
from pathlib import Path
import subprocess
import tempfile

from browser import run_browsers

ROOT = Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory(prefix="jyml-gpu-") as tmp:
    directory = Path(tmp) / "site"
    directory.mkdir()
    source = directory / "gpu.jyml"
    source.write_text('''
import "std:WebGPU" as GPU;;
module G = GPU.Api;;
let available () = G.available ();;
let acquire () = G.open_device ();;
let release device = G.release device;;
let shader = "@group(0) @binding(0) var<storage, read_write> data: array<f32>; @compute @workgroup_size(1) fn main(@builtin(global_invocation_id) id: vec3<u32>) { if (id.x < arrayLength(&data)) { data[id.x] = data[id.x] * 2.0; } }";;
let compute device = G.compute_f32 device shader "main" [|1.0;2.0;3.0;4.0|] 4;;
let render_shader = "@vertex fn vs(@builtin(vertex_index) i: u32) -> @builtin(position) vec4<f32> { var positions = array<vec2<f32>, 3>(vec2<f32>(0.0, 0.5), vec2<f32>(-0.5, -0.5), vec2<f32>(0.5, -0.5)); return vec4<f32>(positions[i], 0.0, 1.0); } @fragment fn fs() -> @location(0) vec4<f32> { return vec4<f32>(1.0, 0.0, 0.0, 1.0); }";;
let draw device = G.render device "gpu" render_shader "vs" "fs" 3 [|0.0;0.0;0.0;1.0|];;
let remove_canvas () = G.unconfigure "gpu";;
''', encoding="utf-8")
    subprocess.run([ROOT / "build/jymlc", source, "-o", directory / "gpu.mjs"], check=True)
    run_browsers(directory, '''
        const p = await import("./gpu.mjs");
        if (!p.available()) throw Error("WebGPU unavailable");
        const device = await p.acquire();
        try {
            const result = await p.compute(device);
            if (JSON.stringify(result) !== "[2,4,6,8]") throw Error("incorrect GPU result");
            const canvas = document.createElement("canvas");
            canvas.id = "gpu";
            document.body.appendChild(canvas);
            // Browser validates shader, vertex draw, presentation and completion.
            await p.draw(device);
            p.remove_canvas();
        } finally { p.release(device); }
    ''')
print("Real WebGPU compute and draw passed")
