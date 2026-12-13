import assert from "node:assert/strict";

export async function verify(browser, page) {
    const snapshot = () => browser.evaluate(`JSON.stringify({
        scheme: location.protocol,
        count: document.querySelector("#trail-count").textContent,
        rows: [...document.querySelectorAll("#trails li")].map(row => [
            row.dataset.code, row.querySelector("span").textContent, row.dataset.open,
            row.querySelector("small").hidden, getComputedStyle(row.querySelector("small")).display,
        ]),
    })`).then(JSON.parse);
    const rows = [
        ["ridge", "Café Ridge", "yes", true, "none"],
        ["fen", "Fern Fen", "no", false, "inline"],
        ["creek", "Creek Loop", "yes", true, "none"],
    ];
    assert.deepEqual(await snapshot(), {
        scheme: "file:", count: "2 open trails in the catalog", rows,
    }, page);

    async function checkRecommendation(initial, expected) {
        const actual = await browser.evaluate(`(async () => {
            const text = () => document.querySelector("#trail-status").textContent;
            const before = text();
            const form = document.querySelector("#trail-search");
            let canceled;
            form.addEventListener("submit", event => { canceled = event.defaultPrevented; }, {once: true});
            form.querySelector("button").click();
            const pending = text();
            await new Promise(resolve => setTimeout(resolve, 0));
            return JSON.stringify([before, canceled, pending, text()]);
        })()`);
        assert.deepEqual(JSON.parse(actual), [initial, true, "Checking…", expected], page);
    }

    await checkRecommendation("Ready", "Try Café Ridge");
    const clear = `(() => {
        const field = document.querySelector("#trail-code");
        field.focus();
        field.value = "";
        field.dispatchEvent(new InputEvent("input", {bubbles: true}));
    })()`;
    await browser.evaluate(clear);
    await browser.typeText("fen");
    assert.deepEqual((await snapshot()).rows, [rows[1]], page);
    await checkRecommendation("Try Café Ridge", "Sorry: No open trails in these results");

    await browser.evaluate(clear);
    await browser.typeText("creek");
    assert.deepEqual((await snapshot()).rows, [rows[2]], page);
    await checkRecommendation("Sorry: No open trails in these results", "Try Creek Loop");

    await browser.evaluate(clear);
    await browser.typeText("bog");
    assert.deepEqual((await snapshot()).rows, [], page);
    await browser.evaluate(clear);
    assert.deepEqual((await snapshot()).rows, rows, page);
}
