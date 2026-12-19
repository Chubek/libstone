import assert from "node:assert/strict";
import * as w from "../runtime/wasm.mjs";
import * as gpu from "../runtime/webgpu.mjs";
import * as std from "../runtime/stdlib.mjs";
// WASM module exposing memory with one page and maximum two.
const bytes = Uint8Array.of(0,97,115,109,1,0,0,0,5,4,1,1,1,2,7,10,1,6,109,101,109,111,114,121,2,0);
assert(w.wasm_validate(bytes));
const instance = w.wasm_instantiate(bytes);
assert.equal(w.wasm_memory_size(instance)("memory"),65536n);
w.wasm_write(instance)("memory")(4n)(Uint8Array.of(1,2,3));
assert.deepEqual(w.wasm_read(instance)("memory")(4n)(3n),Uint8Array.of(1,2,3));
assert.throws(() => w.wasm_read(instance)("memory")(65535n)(2n), RangeError);
assert.equal(w.wasm_memory_grow(instance)("memory")(1n),1n);
assert.equal(w.wasm_memory_size(instance)("memory"),131072n);
w.wasm_release(instance);
assert.throws(() => w.wasm_memory_size(instance)("memory"));
assert(!w.wasm_validate(Uint8Array.of(1,2,3)));
assert.throws(() => w.wasm_instantiate(Uint8Array.of(1,2,3)));
assert.equal(std.shell_quote("a'b"), "'a'\\''b'");
assert.equal(std.hex(await std.crypto_sha256(new TextEncoder().encode("abc"))),
    "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
assert.equal(std.toml_flat('x = "a"').payload,'{"x":"a"}');
assert.equal(std.yaml_flat("a: 1\na: 2").tag,-4n);
assert.equal(std.toml_flat("[section]").tag,-4n);
if (!gpu.gpu_available()) await assert.rejects(gpu.gpu_open(), /unavailable/);
console.log("Platform native host assertions passed");

// A deterministic fake WebGPU host validates that the runtime drives the
// native API protocol, copies buffers, scopes errors and releases resources.
// It does not claim shader/hardware conformance.
const created = [];
let lastDevice;
globalThis.GPUBufferUsage = {STORAGE:1, COPY_SRC:2, COPY_DST:4, MAP_READ:8};
globalThis.GPUMapMode = {READ:1};
class Buffer {
    constructor(size) { this.data = new ArrayBuffer(size); this.destroyed = false; created.push(this); }
    async mapAsync() { this.mapped = true; }
    getMappedRange() { assert(this.mapped); return this.data; }
    unmap() { this.mapped = false; }
    destroy() { this.destroyed = true; }
}
class Device {
    limits = {maxStorageBufferBindingSize:1024, maxBufferSize:1024, maxComputeWorkgroupsPerDimension:16};
    scopes = [];
    lost = new Promise(resolve => { this.lose = resolve; });
    queue = {
        writeBuffer(b, offset, data) { new Float32Array(b.data, offset).set(data); },
        submit(commands) { commands.forEach(command => command()); },
        async onSubmittedWorkDone() {}
    };
    createBuffer({size}) { return new Buffer(size); }
    createShaderModule({code}) { return {getCompilationInfo: async () => ({messages: code === "bad" ? [{type:"error",message:"bad shader"}] : []})}; }
    async createComputePipelineAsync() { return {getBindGroupLayout: () => 0}; }
    async createRenderPipelineAsync() { return {}; }
    createBindGroup({entries}) { return entries[0].resource.buffer; }
    pushErrorScope(scope) { this.scopes.push(scope); }
    async popErrorScope() { assert(this.scopes.pop()); return null; }
    createCommandEncoder() {
        const operations = [];
        return {
            beginComputePass() {
                let storage, groups;
                return {setPipeline(){},setBindGroup(_, data){storage=data;},
                    dispatchWorkgroups(n){groups=n;},
                    end(){operations.push(() => {
                        const array = new Float32Array(storage.data);
                        for (let i=0; i<Math.min(groups,array.length);i++) array[i]*=2;
                    });}};
            },
            beginRenderPass({colorAttachments}) {
                assert.equal(colorAttachments[0].loadOp,"clear");
                return {setPipeline(){},draw(n){assert.equal(n,3);},end(){}};
            },
            copyBufferToBuffer(source, _, dest) { operations.push(() => new Uint8Array(dest.data).set(new Uint8Array(source.data))); },
            finish(){return () => operations.forEach(op => op());}
        };
    }
    destroy(){this.lose({reason:"destroyed"});}
}
Object.defineProperty(globalThis, "navigator", {configurable:true,value:{gpu:{
    requestAdapter:async () => ({requestDevice:async () => (lastDevice=new Device())}),
    getPreferredCanvasFormat:()=> "bgra8unorm"
}}});
const context = {configure(){}, getCurrentTexture(){return {createView(){return {};}};}, unconfigure(){}};
globalThis.document = {getElementById:name => name === "canvas" ? {localName:"canvas",getContext:()=>context} : null};
const device = await gpu.gpu_open();
assert.deepEqual(await gpu.gpu_compute_f32(device)("valid")("main")([1,2,3])(3n),[2,4,6]);
assert(created.every(b => b.destroyed));
assert.equal(lastDevice.scopes.length,0);
await assert.rejects(gpu.gpu_compute_f32(device)("bad")("main")([1])(1n),/bad shader/);
await assert.rejects(gpu.gpu_compute_f32(device)("valid")("main")([1])(17n),/workgroup/);
await gpu.gpu_render(device)("canvas")("valid")("vertex")("fragment")(3n)([0,0,0,1]);
gpu.gpu_unconfigure("canvas");
gpu.gpu_release(device);
await assert.rejects(gpu.gpu_compute_f32(device)("valid")("main")([1])(1n),/released/);
assert.equal(std.json_parse("9007199254740993").tag,-4n);
console.log("WebGPU simulated host lifecycle assertions passed");
