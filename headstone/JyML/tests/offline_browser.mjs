// Open standalone file: pages with no web server. The verifier drives the
// page over loopback automation; page requests to HTTP(S) are blocked.
import assert from "node:assert/strict";
import {spawn} from "node:child_process";
import {EventEmitter} from "node:events";
import {basename} from "node:path";
import {pathToFileURL} from "node:url";

class Connection extends EventEmitter {
    #serial = 0;
    #pending = new Map();

    constructor(socket) {
        super();
        this.socket = socket;
        socket.addEventListener("message", event => {
            const message = JSON.parse(event.data);
            if (message.method) this.emit(message.method, message.params);
            const call = this.#pending.get(message.id);
            if (!call) return;
            this.#pending.delete(message.id);
            if (message.error) {
                call.reject(new Error(message.message || message.error.message));
            } else {
                call.resolve(message.result);
            }
        });
        socket.addEventListener("close", () => {
            for (const call of this.#pending.values()) call.reject(new Error("Browser disconnected"));
            this.#pending.clear();
        }, {once: true});
    }

    command(method, params = {}, sessionId) {
        if (this.socket.readyState !== WebSocket.OPEN) throw new Error("Browser disconnected");
        const id = ++this.#serial;
        return new Promise((resolve, reject) => {
            this.#pending.set(id, {resolve, reject});
            this.socket.send(JSON.stringify({id, method, params, sessionId}));
        });
    }
}

async function firefox(connection, externalRequests) {
    const command = connection.command.bind(connection);
    await command("session.new", {capabilities: {alwaysMatch: {}}});
    const {contexts} = await command("browsingContext.getTree");
    const context = contexts[0].context;
    connection.on("network.beforeRequestSent", event => {
        if (!event.isBlocked) return;
        externalRequests.push(event.request.url);
        command("network.failRequest", {request: event.request.request}).catch(() => connection.socket.close());
    });
    await command("session.subscribe", {events: ["network.beforeRequestSent"], contexts: [context]});
    await command("network.addIntercept", {
        phases: ["beforeRequestSent"], contexts: [context],
        urlPatterns: ["http", "https"].map(protocol => ({type: "pattern", protocol})),
    });
    return {
        async navigate(url) {
            await command("browsingContext.navigate", {context, url, wait: "complete"});
        },
        async evaluate(expression) {
            const result = await command("script.evaluate", {target: {context}, expression, awaitPromise: true});
            if (result.type !== "success") throw new Error(JSON.stringify(result.exceptionDetails));
            return result.result.value;
        },
        async typeText(text) {
            await command("input.performActions", {
                context, actions: [{
                    type: "key", id: "keyboard",
                    actions: [...text].flatMap(value => [{type: "keyDown", value}, {type: "keyUp", value}]),
                }],
            });
        },
    };
}

async function chromium(connection, externalRequests, deadline) {
    const {targetInfos} = await connection.command("Target.getTargets");
    const {targetId} = targetInfos.find(target => target.type === "page" && target.url === "about:blank");
    const {sessionId} = await connection.command("Target.attachToTarget", {targetId, flatten: true});
    const command = (method, params) => connection.command(method, params, sessionId);
    connection.on("Fetch.requestPaused", event => {
        externalRequests.push(event.request.url);
        command("Fetch.failRequest", {requestId: event.requestId, errorReason: "InternetDisconnected"})
            .catch(() => connection.socket.close());
    });
    await command("Fetch.enable", {
        patterns: ["http", "https"].map(protocol => ({urlPattern: `${protocol}://*`})),
    });
    await command("Page.enable");
    await command("Page.setLifecycleEventsEnabled", {enabled: true});
    return {
        async navigate(url) {
            const loaded = new Set();
            const onLoad = event => {
                if (event.name === "load") loaded.add(event.loaderId);
            };
            connection.on("Page.lifecycleEvent", onLoad);
            try {
                const {loaderId, errorText} = await command("Page.navigate", {url});
                if (errorText) throw new Error(`${url}: ${errorText}`);
                if (loaded.has(loaderId)) return;
                await new Promise((resolve, reject) => {
                    const finish = error => {
                        connection.off("Page.lifecycleEvent", check);
                        deadline.removeEventListener("abort", abort);
                        if (error) reject(error);
                        else resolve();
                    };
                    const check = () => {
                        if (loaded.has(loaderId)) finish();
                    };
                    const abort = () => finish(deadline.reason);
                    connection.on("Page.lifecycleEvent", check);
                    deadline.addEventListener("abort", abort, {once: true});
                });
            } finally {
                connection.off("Page.lifecycleEvent", onLoad);
            }
        },
        async evaluate(expression) {
            const {result, exceptionDetails} = await command("Runtime.evaluate", {
                expression, awaitPromise: true, returnByValue: true,
            });
            if (exceptionDetails) throw new Error(exceptionDetails.exception?.description || exceptionDetails.text);
            return result.value;
        },
        async typeText(text) {
            for (const key of text) {
                await command("Input.dispatchKeyEvent", {type: "keyDown", key, text: key});
                await command("Input.dispatchKeyEvent", {type: "keyUp", key});
            }
        },
    };
}

const divider = process.argv.indexOf("--", 2);
const [engine, verifier, ...pages] = process.argv.slice(2, divider);
const [executable, ...args] = process.argv.slice(divider + 1);
const {verify} = await import(pathToFileURL(verifier).href);
const processHandle = spawn(executable, [...args, "--remote-debugging-port=0", "about:blank"],
    {stdio: ["ignore", "ignore", "pipe"]});
const closed = new Promise(resolve => processHandle.once("close", resolve));
const deadline = AbortSignal.timeout(45_000);
let log = "";
let socket;

try {
    const pattern = engine === "firefox" ? /WebDriver BiDi listening on (ws:\/\/\S+)\r?\n/
        : /DevTools listening on (ws:\/\/\S+)\r?\n/;
    const endpoint = await new Promise((resolve, reject) => {
        processHandle.stderr.on("data", chunk => {
            log += chunk;
            const match = pattern.exec(log);
            if (match) resolve(match[1]);
        });
        processHandle.once("error", reject);
        processHandle.once("exit", code => reject(new Error(`${engine} exited (${code})`)));
        deadline.addEventListener("abort", () => reject(deadline.reason), {once: true});
    });
    socket = new WebSocket(engine === "firefox" ? `${endpoint}/session` : endpoint);
    await new Promise((resolve, reject) => {
        socket.addEventListener("open", resolve, {once: true});
        socket.addEventListener("error", () => reject(new Error(`Cannot connect to ${engine}`)), {once: true});
        deadline.addEventListener("abort", () => reject(deadline.reason), {once: true});
    });
    deadline.addEventListener("abort", () => socket.close(), {once: true});

    const connection = new Connection(socket);
    const externalRequests = [];
    const browser = engine === "firefox" ? await firefox(connection, externalRequests)
        : await chromium(connection, externalRequests, deadline);
    for (const page of pages) {
        await browser.navigate(pathToFileURL(page).href);
        await verify(browser, basename(page, ".html"));
    }
    assert.deepEqual(externalRequests, [], "standalone pages attempted network access");
} catch (error) {
    console.error(`${engine} browser log:\n${log}`);
    throw error;
} finally {
    socket?.close();
    processHandle.kill();
    await closed;
}
