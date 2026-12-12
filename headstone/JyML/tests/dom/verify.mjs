function equal(actual, expected, label) {
    if (actual !== expected) {
        throw new Error(`${label}: got ${String(actual)}, expected ${String(expected)}`);
    }
}

function assertThrows(call, label) {
    try {
        call();
    } catch (error) {
        if (error instanceof TypeError || error instanceof RangeError) return;
        throw error;
    }
    throw new Error(`${label}: expected an exception`);
}

export function verify(program) {
    const root = document.createElement("main");
    const before = document.createTextNode("before");
    const after = document.createTextNode("after");
    root.append(before);
    document.body.append(root);
    try {
        const first = program.create(undefined);
        const second = program.create(undefined);
        program.mount(root)(first);
        program.mount(root)(second);
        root.append(after);
        const [one, two] = root.querySelectorAll("section");
        equal(root.children.length, 2, "mounted two elements");
        equal(one === two, false, "fresh instances");
        equal(one.getAttribute("class"), "report", "dynamic attribute");
        equal(one.getAttribute("aria-label"), 'A "label"', "decoded static attribute");
        equal(one.getAttribute("id"), "report", "spread attribute");
        equal(one.getAttribute("title"), 'quoted ">', "literal spread value");
        equal(one.hasAttribute("hidden"), false, "false spread Boolean");
        equal(one.firstChild.nodeValue, "\n  ", "literal whitespace");
        equal(one.childNodes[1].nodeValue, "preserved ${as text}", "comment");
        equal(one.querySelector("p").textContent, "Hi & café 🙂 \u2242\u0338 {ok} <b>literal</b>!", "text, escapes, entities");
        equal(one.querySelector("p b"), null, "interpolated strings never become markup");
        equal(one.querySelector("div").textContent, "onetwothree 422.5", "lists, options, numbers");
        equal(one.querySelectorAll("div strong").length, 3, "list and option nodes");
        equal(one.querySelectorAll("br").length, 1, "void element");
        const input = one.querySelector("input");
        equal(input.disabled, true, "true Boolean attribute");
        equal(input.readOnly, true, "present Boolean attribute");
        equal(input.hasAttribute("checked"), false, "false Boolean attribute");
        equal(input.getAttribute("tabindex"), "3", "optional numeric attribute");
        const link = one.querySelector("a");
        equal(link.getAttribute("href"), "/help?q=one&x=two", "relative URL");
        equal(link.hasAttribute("title"), false, "absent optional attribute");
        one.querySelector("p").textContent = "changed";
        equal(two.querySelector("p").textContent.startsWith("Hi &"), true, "independent descendants");

        const fragment = program.create_fragments(undefined);
        program.replace(first)(fragment);
        const nodes = [...root.childNodes];
        equal(nodes.length, 8, "replacement fragment root count");
        equal(nodes[0], before, "preceding sibling preserved");
        equal(nodes[1].nodeValue, " left ", "fragment leading text");
        equal(nodes[2].outerHTML, "<span>middle</span>", "fragment first element");
        equal(nodes[3].nodeType, Node.COMMENT_NODE, "fragment comment");
        equal(nodes[3].nodeValue, "note", "fragment comment body");
        equal(nodes[4].outerHTML, "<em>last</em>", "fragment last element");
        equal(nodes[5].nodeValue, " right ", "fragment trailing text");
        equal(nodes[6], two, "following instance preserved");
        equal(nodes[7], after, "following sibling preserved");
        program.remove(fragment);
        equal(root.childNodes.length, 3, "removal covers all fragment roots");

        const nested = program.nested_template(undefined);
        program.mount(root)(nested);
        equal(root.lastElementChild.outerHTML,
            "<aside> left <span>middle</span><!--note--><em>last</em> right </aside>",
            "template interpolates as ordered roots");
        program.remove(nested);

        const literal = program.literal(undefined);
        program.mount(root)(literal);
        equal(root.lastElementChild.outerHTML, "<em>live</em>", "live dom literal");
        program.remove(literal);

        const body_child = program.mount_body(undefined);
        equal(document.getElementById("from-jyml").parentNode, document.body, "mount from JyML");
        program.remove(body_child);
        equal(document.getElementById("from-jyml"), null, "remove body child");

        equal(program.effect_order(undefined), 1234n, "holes evaluate once in source order");
        const effects = program.create_effects(undefined);
        const other = program.create_effects(undefined);
        program.mount(root)(effects);
        program.mount(root)(other);
        equal(root.lastElementChild.textContent, "onetwo", "lowered effectful children");
        equal(program.effect_order(undefined), 1234n, "repeated creation does not reevaluate holes");
        assertThrows(() => program.with_url("java\nscript:alert(1)"), "obscured script URL");
        assertThrows(() => program.with_url("data:text/html,hello"), "executable data URL");

        const anchor = document.createElement("a");
        const target = document.createElement("span");
        anchor.append(target);
        root.append(anchor);
        assertThrows(() => program.mount(target)(program.button(undefined)), "live ancestor nesting");
        equal(target.childNodes.length, 0, "failed mount leaves parent intact");
    } finally {
        root.remove();
    }
}
