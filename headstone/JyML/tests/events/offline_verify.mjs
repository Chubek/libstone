import assert from "node:assert/strict";
import {readFile} from "node:fs/promises";

const assertions = await readFile(new URL("./offline_assertions.js", import.meta.url), "utf8");

export async function verify(browser, page) {
    if (page === "search") {
        const initial = await browser.evaluate(`(() => {
            document.getElementById("filter").focus();
            return [...document.querySelectorAll("#results li")].map(node => node.textContent).join(",");
        })()`);
        assert.equal(initial, "Ada,Grace,Linus,Margaret", "initial list");
        await browser.typeText("ra");
    }
    const expression = `(async () => { const page = ${JSON.stringify(page)};\n${assertions}\nreturn "ok"; })()`;
    assert.equal(await browser.evaluate(expression), "ok", page);
}
