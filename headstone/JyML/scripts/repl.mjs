import { createWriteStream } from "node:fs";
import { createInterface } from "node:readline";
import { inspect } from "node:util";

// Keep protocol replies off stdout so host functions can use console.log.
const reply = createWriteStream(null, { fd: Number(process.argv[2]) });
const commands = createInterface({ input: process.stdin, crlfDelay: Infinity });

function display(value) {
    if (value === undefined) return "()";
    if (typeof value === "bigint") return value.toString();
    if (typeof value === "function") return "<fun>";
    return inspect(value, { colors: false, depth: 4, customInspect: false });
}

for await (const line of commands) {
    const request = JSON.parse(line);
    let response;
    try {
        if (request.resolve) {
            response = {
                resolved: request.resolve.map(name => import.meta.resolve(name, request.parent)),
            };
        } else {
            const module = await import(request.module);
            response = { values: request.results.map(name => display(module[name])) };
        }
    } catch (error) {
        response = { error: error instanceof Error ? error.stack : display(error) };
    }
    await new Promise(resolve => process.stdout.write("", resolve));
    reply.write(`${JSON.stringify(response)}\n`);
}
reply.end();
