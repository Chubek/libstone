function equal(actual, expected, label) {
    if (actual !== expected) throw new Error(`${label}: got ${actual}, expected ${expected}`);
}

const get = id => document.getElementById(id);
const text = id => get(id)?.textContent;
const tick = () => new Promise(resolve => setTimeout(resolve, 0));

equal(location.protocol, "file:", "standalone page scheme");
if (page === "counter") {
    equal(text("count"), "0", "initial count");
    get("increment").click();
    get("increment").click();
    equal(text("count"), "2", "two clicks");
} else if (page === "form") {
    equal(text("status"), "Ready", "initial form");
    const submit = () => get("greeting").dispatchEvent(new SubmitEvent("submit", {
        bubbles: true, cancelable: true,
    }));
    equal(submit(), false, "empty submit prevented");
    equal(text("status"), "Checking…", "pending rejection");
    await tick();
    equal(text("status"), "Error: Enter a name", "rejection handled");
    get("name").value = "Ada";
    equal(submit(), false, "valid submit prevented");
    equal(text("status"), "Checking…", "pending success");
    await tick();
    equal(text("status"), "Hello, Ada", "promise fulfilled");
} else if (page === "search") {
    const results = () => [...get("results").querySelectorAll("li")].map(node => node.textContent).join(",");
    const field = get("filter");
    equal(field.value, "ra", "typed search");
    equal(results(), "Grace", "filtered list after typing");
    field.value = "no match";
    field.dispatchEvent(new InputEvent("input", {bubbles: true}));
    equal(results(), "", "empty results");
    equal(field.dispatchEvent(new KeyboardEvent("keydown", {
        key: "Escape", bubbles: true, cancelable: true,
    })), false, "Escape prevented");
    equal(field.value, "", "Escape cleared the input");
    equal(results(), "Ada,Grace,Linus,Margaret", "Escape restored list");
} else if (page === "escape") {
    equal(text("escaped"), "</script><script>window.jymlInjected = true</script><!--🙂", "literal text");
    equal(window.jymlInjected, undefined, "literal cannot end the loader script");
    equal(document.scripts.length, 1, "only the loader script");
} else {
    throw new Error(`Unknown standalone test page ${page}`);
}
