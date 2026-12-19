// Browser WebGPU host bridge: explicit device lifetime and in-place f32 compute.
const devices = new Map();
let next = 1n;
function device(id) {
    const value = devices.get(id);
    if (!value) throw new TypeError("JyML WebGPU: unknown, lost or released device");
    return value;
}
export const gpu_available = () => typeof globalThis.navigator?.gpu?.requestAdapter === "function";
export const gpu_open = async () => {
    if (!gpu_available()) throw new Error("JyML WebGPU: unavailable (secure context and adapter required)");
    const adapter = await navigator.gpu.requestAdapter();
    if (!adapter) throw new Error("JyML WebGPU: no adapter");
    const acquired = await adapter.requestDevice();
    const id = next++;
    devices.set(id, acquired);
    acquired.lost.then(() => devices.delete(id));
    return id;
};
export const gpu_release = id => { const acquired = device(id); devices.delete(id); acquired.destroy(); };
export const gpu_compute_f32 = id => source => entry => input => async groups => {
    // Snapshot synchronously, before asynchronous pipeline creation.
    const values = Float32Array.from(input);
    return compute(device(id), source, entry, values, groups);
};
async function compute(gpu, source, entry, values, groups) {
    if (!values.length) throw new RangeError("JyML WebGPU: empty storage buffer");
    if (groups < 1n || groups > BigInt(gpu.limits.maxComputeWorkgroupsPerDimension))
        throw new RangeError("JyML WebGPU: invalid workgroup count");
    const size = values.byteLength;
    if (size > Math.min(gpu.limits.maxStorageBufferBindingSize, gpu.limits.maxBufferSize))
        throw new RangeError("JyML WebGPU: buffer exceeds device limits");
    // All error scopes are pushed/popped in one synchronous turn, even when
    // several computations overlap. Pipeline errors reject asynchronously.
    const shader = gpu.createShaderModule({code: source});
    const info = await shader.getCompilationInfo();
    const errors = info.messages.filter(message => message.type === "error");
    if (errors.length) throw new Error(errors.map(x => x.message).join("\n"));
    const pipeline = await gpu.createComputePipelineAsync({
        layout: "auto", compute: {module: shader, entryPoint: entry}
    });
    let storage, readback, mapped = false, scopedError;
    try {
        gpu.pushErrorScope("validation");
        gpu.pushErrorScope("out-of-memory");
        try {
            storage = gpu.createBuffer({size, usage: GPUBufferUsage.STORAGE | GPUBufferUsage.COPY_SRC | GPUBufferUsage.COPY_DST});
            readback = gpu.createBuffer({size, usage: GPUBufferUsage.MAP_READ | GPUBufferUsage.COPY_DST});
            gpu.queue.writeBuffer(storage, 0, values);
            const binding = gpu.createBindGroup({layout: pipeline.getBindGroupLayout(0),
                entries: [{binding: 0, resource: {buffer: storage}}]});
            const encoder = gpu.createCommandEncoder();
            const pass = encoder.beginComputePass();
            pass.setPipeline(pipeline);
            pass.setBindGroup(0, binding);
            pass.dispatchWorkgroups(Number(groups));
            pass.end();
            encoder.copyBufferToBuffer(storage, 0, readback, 0, size);
            gpu.queue.submit([encoder.finish()]);
        } finally {
            scopedError = Promise.all([gpu.popErrorScope(), gpu.popErrorScope()]);
        }
        const failures = await scopedError;
        if (failures.some(Boolean)) throw new Error(failures.filter(Boolean).map(x => x.message).join("\n"));
        await readback.mapAsync(GPUMapMode.READ);
        mapped = true;
        return Array.from(new Float32Array(readback.getMappedRange()));
    } finally {
        if (mapped) readback.unmap();
        readback?.destroy();
        storage?.destroy();
    }
}

function canvasById(name) {
    const canvas = globalThis.document?.getElementById(name);
    if (!canvas || typeof canvas.getContext !== "function" || canvas.localName !== "canvas")
        throw new TypeError("JyML WebGPU: canvas not found: " + name);
    const context = canvas.getContext("webgpu");
    if (!context) throw new Error("JyML WebGPU: canvas has no WebGPU context");
    return context;
}
// A draw without vertex buffers: shaders may derive geometry from vertex_index.
export const gpu_render = id => canvas => source => vertex => fragment => vertices => async color => {
    const gpu = device(id);
    const rgba = Array.from(color);
    if (rgba.length !== 4 || rgba.some(x => !Number.isFinite(x) || x < 0 || x > 1))
        throw new RangeError("JyML WebGPU: clear color must have four components in [0,1]");
    if (vertices < 1n || vertices > 4294967295n)
        throw new RangeError("JyML WebGPU: vertex count out of range");
    const context = canvasById(canvas);
    const format = navigator.gpu.getPreferredCanvasFormat();
    const shader = gpu.createShaderModule({code: source});
    const info = await shader.getCompilationInfo();
    const errors = info.messages.filter(message => message.type === "error");
    if (errors.length) throw new Error(errors.map(x => x.message).join("\n"));
    const pipeline = await gpu.createRenderPipelineAsync({
        layout: "auto", vertex: {module: shader, entryPoint: vertex},
        fragment: {module: shader, entryPoint: fragment, targets: [{format}]},
        primitive: {topology: "triangle-list"}
    });
    gpu.pushErrorScope("validation");
    let validation;
    try {
        context.configure({device: gpu, format, alphaMode: "premultiplied"});
        const encoder = gpu.createCommandEncoder();
        const pass = encoder.beginRenderPass({colorAttachments: [{
            view: context.getCurrentTexture().createView(),
            clearValue: {r: rgba[0], g: rgba[1], b: rgba[2], a: rgba[3]},
            loadOp: "clear", storeOp: "store"
        }]});
        pass.setPipeline(pipeline);
        pass.draw(Number(vertices));
        pass.end();
        gpu.queue.submit([encoder.finish()]);
    } finally { validation = gpu.popErrorScope(); }
    const error = await validation;
    if (error) throw new Error(error.message);
    await gpu.queue.onSubmittedWorkDone();
};
export const gpu_unconfigure = name => { canvasById(name).unconfigure(); };
