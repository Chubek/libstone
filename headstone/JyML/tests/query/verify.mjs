function equal(actual, expected, label) {
    if (!Object.is(actual, expected)) {
        throw new Error(`${label}: got ${String(actual)}, expected ${String(expected)}`);
    }
}

function list(value) {
    const result = [];
    for (let cell = value; cell !== null; cell = cell.tail) result.push(cell.head);
    return result;
}

function nativeNode(handle) {
    return handle.nodes[0];
}

function sameNodes(actual, expected, label) {
    equal(actual.length, expected.length, `${label} count`);
    actual.forEach((node, i) => equal(node, expected[i], `${label} node ${i}`));
}

function evaluate(context, query, kind, resolver = null) {
    const document = context.nodeType === Node.DOCUMENT_NODE ? context : context.ownerDocument;
    return document.evaluate(query, context, resolver, kind, null);
}

function snapshot(context, query, resolver = null) {
    const result = evaluate(context, query, XPathResult.ORDERED_NODE_SNAPSHOT_TYPE, resolver);
    return Array.from({length: result.snapshotLength}, (_, i) => result.snapshotItem(i));
}

export function verify(program) {
    const handle = program.tree(undefined);
    const context = nativeNode(handle);
    const outside = document.createElement("aside");
    const decoy = document.createElement("span");
    decoy.classList.add("note");
    outside.append(decoy);
    document.body.append(outside, context);

    try {
        const firstQuery = ':scope > div > span.note[data-code^=x]:not(.disabled)';
        const first = program.css_first(handle);
        equal(first.tag, -2n, "CSS select returns Some");
        equal(nativeNode(first.payload), context.querySelector(firstQuery), "CSS first native identity");
        program.replace_selected(handle);
        equal(context.querySelector(firstQuery), nativeNode(first.payload), "query aliases preserve a live node");
        equal(program.css_none(handle).tag, -1n, "CSS missing result is None");
        for (const [run, query] of [
            [program.css_all, firstQuery],
            [program.css_escaped, String.raw`#caf\E9, #with\+plus`],
            [program.css_escaped_tag, String.raw`s\70 an.note, span.other`],
            [program.css_groups, 'div + p.note, p.note ~ em, :is(span, strong)[data-code="x2" i]'],
            [program.css_nth, ':scope span:nth-child(2n + 1)'],
            [program.css_has, 'div:has(> span.note)'],
            [program.css_literal, 'span[data-literal="${literal}"]'],
            [program.css_empty, '.absent'],
            [program.css_scoped, ':scope > .group > .note'],
        ]) {
            sameNodes(list(run(handle)).map(nativeNode), [...context.querySelectorAll(query)], query);
        }
        equal([...context.querySelectorAll(String.raw`#caf\E9, #with\+plus`)].length, 2, "escaped fixture");

        for (const [run, query] of [
            [program.xp_nodes, ".//span[@data-code and contains(@class, 'note')]"],
            [program.xp_axes, "descendant::span[@data-code]/preceding-sibling::span[1] | descendant::em"],
            [program.xp_texts, ".//span/text()"],
            [program.xp_empty, ".//missing"],
            [program.xp_document, "/html/body/aside"],
        ]) {
            sameNodes(list(run(handle)).map(nativeNode), snapshot(context, query), query);
        }
        for (const [run, query, kind, property] of [
            [program.xp_count, 'count(.//span)', XPathResult.NUMBER_TYPE, 'numberValue'],
            [program.xp_string, 'normalize-space(string(.//p[1]))', XPathResult.STRING_TYPE, 'stringValue'],
            [program.xp_bool, "boolean(.//span[@data-code = 'X2']) and count(.//em) = 1",
                XPathResult.BOOLEAN_TYPE, 'booleanValue'],
            [program.xp_number, '(round(4.6) + 2) div 2', XPathResult.NUMBER_TYPE, 'numberValue'],
            [program.xp_nan, "number('not a number')", XPathResult.NUMBER_TYPE, 'numberValue'],
            [program.xp_literal, "concat('${literal}', '\\')",
                XPathResult.STRING_TYPE, 'stringValue'],
        ]) {
            equal(run(handle), evaluate(context, query, kind)[property], query);
        }
        const expectedAttrs = snapshot(context, './/span/@data-code');
        const attributes = list(program.xp_attributes(handle));
        equal(attributes.length, expectedAttrs.length, "attribute count");
        for (let i = 0; i < attributes.length; ++i) {
            const [name, localName, uri, value] = program.attribute_parts(attributes[i]);
            equal(name, expectedAttrs[i].name, "attribute name");
            equal(localName, expectedAttrs[i].localName, "attribute local name");
            equal(uri.tag, -1n, "unqualified attribute namespace");
            equal(value, expectedAttrs[i].value, "attribute value");
        }

        const xml = new DOMParser().parseFromString(
            '<r xmlns:r="urn:jyml:test"><r:entry r:key="v"><r:sub/></r:entry><r:entry/><SPAN/><span/></r>',
            'application/xml');
        const xmlRoot = xml.documentElement;
        sameNodes(list(program.css_upper(xmlRoot)).map(nativeNode),
            [...xmlRoot.querySelectorAll("SPAN")], "native XML selector case");
        const resolver = prefix => xmlRoot.lookupNamespaceURI(prefix);
        const nsPath = '/r/r:entry[r:sub]';
        sameNodes(list(program.xp_namespace(xmlRoot)).map(nativeNode),
            snapshot(xmlRoot, nsPath, resolver), "namespace and owner document");
        const nsAttrs = list(program.xp_ns_attributes(xmlRoot));
        const [expectedAttribute] = snapshot(xmlRoot, '/r/r:entry/@r:key', resolver);
        equal(nsAttrs.length, 1, "namespaced attribute count");
        const [name, localName, uri, value] = program.attribute_parts(nsAttrs[0]);
        equal(name, expectedAttribute.name, "qualified attribute name");
        equal(localName, expectedAttribute.localName, "namespaced attribute local name");
        equal(uri.tag, -2n, "qualified attribute has a namespace");
        equal(uri.payload, expectedAttribute.namespaceURI, "attribute namespace URI");
        equal(value, expectedAttribute.value, "namespaced attribute value");

        try {
            program.xp_unknown_namespace(xmlRoot);
        } catch (error) {
            if (error instanceof DOMException || error instanceof TypeError) return;
            throw error;
        }
        throw new Error("unresolved XPath namespace unexpectedly succeeded");
    } finally {
        outside.remove();
        context.remove();
    }
}
