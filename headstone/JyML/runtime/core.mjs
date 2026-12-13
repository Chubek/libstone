// Stage 2 primitive operations used through typed functional-v1 imports.
const digits = text => text.replace(/_/g, "");

export const parse_int = text => BigInt(digits(text));
export const parse_float = text => Number(digits(text));
export const float_of_int = value => Number(value);
export const int_of_float = value => BigInt(Math.trunc(value));
export const float_add = left => right => left + right;
export const float_sub = left => right => left - right;
export const float_mul = left => right => left * right;
export const float_div = left => right => left / right;
export const concat_string = left => right => left + right;

const escapes = {
    "\\": "\\", '"': '"', "'": "'", n: "\n", r: "\r", t: "\t", "0": "\0",
};

function decode(text, start) {
    let result = "";
    for (let i = start; i < text.length - 1; ++i) {
        const char = text[i];
        if (char !== "\\") {
            result += char;
            continue;
        }
        const escape = text[++i];
        if (escape === "x") {
            result += String.fromCharCode(parseInt(text.slice(i + 1, i + 3), 16));
            i += 2;
        } else if (escape === "u") {
            const end = text.indexOf("}", i + 2);
            result += String.fromCodePoint(parseInt(text.slice(i + 2, end), 16));
            i = end;
        } else {
            result += escapes[escape];
        }
    }
    return result;
}

export const parse_string = text => decode(text, 1);
export const parse_char = text => decode(text, 1);
export const parse_bytes = text => Uint8Array.from(decode(text, 2), char => char.charCodeAt(0));

// Aggregates are opaque to functional-v1. The source checker gives each
// construction, observation, and mutation a concrete import signature.
export const data_empty = () => [];
export const data_push = target => value => {
    target.push(value);
    return target;
};
export const data_slot = target => index => target[index];
export const data_concat = left => right => {
    for (const item of right) left.push(item);
    return left;
};
export const record_empty = () => Object.create(null);
export const record_put = target => field => value => {
    target[field] = value;
    return target;
};
export const record_get = target => field => target[field];
export const record_merge = left => right => Object.assign(left, right);

export const list_nil = () => null;
export const list_cons = head => tail => ({head, tail});
export const list_empty = list => list === null;
export const list_head = list => list.head;
export const list_tail = list => list.tail;

export const variant_make = tag => payload => ({tag, payload});
export const variant_tag = variant => variant.tag;
export const variant_payload = variant => variant.payload;
export const match_fail = () => {
    throw new TypeError("JyML pattern did not match");
};

export const ref = value => ({value});
export const ref_get = cell => cell.value;
export const ref_set = cell => value => {
    cell.value = value;
};

export const string_equal = a => b => a === b;
export const char_equal = string_equal;
export const float_equal = a => b => a === b;
export const bytes_equal = a => b =>
    a.length === b.length && a.every((byte, index) => byte === b[index]);

export const list_fold_left = step => initial => list => {
    let result = initial;
    for (let cell = list; cell !== null; cell = cell.tail) {
        result = step(result)(cell.head);
    }
    return result;
};

export const list_reverse = list =>
    list_fold_left(result => value => list_cons(value)(result))(null)(list);

export const list_map = fn => list => {
    const reversed = list_fold_left(result => value => list_cons(fn(value))(result))(null)(list);
    return list_reverse(reversed);
};

export const list_length = list => list_fold_left(count => () => count + 1n)(0n)(list);
export const list_append = left => right =>
    list_fold_left(result => value => list_cons(value)(result))(right)(list_reverse(left));

function checkedIndex(index, length, allowEnd = false) {
    if (index < 0n || index > BigInt(length) || (!allowEnd && index === BigInt(length))) {
        throw new RangeError("JyML collection index out of bounds");
    }
    return Number(index);
}

export const array_length = array => BigInt(array.length);
export const array_get = array => index => array[checkedIndex(index, array.length)];
export const array_set = array => index => value => {
    array[checkedIndex(index, array.length)] = value;
};

export const string_length = text => BigInt(Array.from(text).length);
export const string_get = text => index => array_get(Array.from(text))(index);
export const string_concat = concat_string;
export const string_slice = text => start => end => {
    const scalars = Array.from(text);
    const first = checkedIndex(start, scalars.length, true);
    const last = checkedIndex(end, scalars.length, true);
    if (first > last) throw new RangeError("JyML string slice ends before it starts");
    return scalars.slice(first, last).join("");
};

// Keep the runtime subset in sync with src/Markup.am8. Runtime checks are
// necessary for spread values and descriptions assembled by interpolation.
const wordSet = words => new Set(words.split(" "));
const phrasingTags = wordSet(
    "a abbr b br button canvas cite code del em i img input kbd label mark q s samp select " +
    "small span strong sub sup textarea time u var wbr");
const flowTags = wordSet(
    "article aside blockquote caption col colgroup dd div dl dt fieldset figcaption figure footer " +
    "form h1 h2 h3 h4 h5 h6 header hr legend li main nav ol optgroup option p pre section table " +
    "tbody td tfoot th thead tr ul");
const voidTags = wordSet("br col hr img input wbr");
const globalTextAttrs = wordSet("id class title lang dir role tabindex");
const globalBoolAttrs = wordSet("hidden inert");
const textAttrs = {
    a: "download hreflang rel",
    button: "name type value",
    canvas: "width height",
    col: "span",
    colgroup: "span",
    img: "alt width height loading decoding",
    input: "name value placeholder autocomplete minlength maxlength type min max step pattern size accept",
    label: "for",
    li: "value",
    ol: "start type",
    optgroup: "label",
    option: "value label",
    select: "name size",
    td: "colspan rowspan headers",
    textarea: "name placeholder autocomplete minlength maxlength rows cols",
    th: "colspan rowspan headers scope",
    time: "datetime",
};
const boolAttrs = {
    button: "disabled",
    fieldset: "disabled",
    input: "disabled required multiple readonly checked",
    ol: "reversed",
    optgroup: "disabled",
    option: "disabled selected",
    select: "disabled required multiple",
    textarea: "disabled required readonly",
};

function domAttributeKind(tag, name) {
    if (globalTextAttrs.has(name) || /^(?:aria|data)-[a-z0-9_-]+$/.test(name) ||
        (Object.hasOwn(textAttrs, tag) && textAttrs[tag].split(" ").includes(name))) {
        return "text";
    }
    if (globalBoolAttrs.has(name) ||
        (Object.hasOwn(boolAttrs, tag) && boolAttrs[tag].split(" ").includes(name))) {
        return "bool";
    }
    if ((tag === "a" && name === "href") || (tag === "img" && name === "src")) return "url";
    throw new TypeError(`JyML DOM: unsafe attribute ${name} on <${tag}>`);
}

function checkedURL(name, value) {
    const url = value.replace(/^ +/, "");
    const scheme = /^[^/?#]*:/.test(url);
    const network = /^https?:\/\/[^ /?#]+(?=[/?#]|$)/i.test(url);
    const link = name === "href" && /^(?:mailto|tel):/i.test(url);
    if (/[\x00-\x1f\x7f\\]/.test(value) || url.startsWith("//") ||
        (scheme && !network && !link)) {
        throw new TypeError(`JyML DOM: unsafe URL for ${name}`);
    }
    // WHATWG parsing also verifies host syntax and the normalized scheme.
    // Keep the original value for setAttribute, including relative spelling.
    let parsed;
    try {
        parsed = new URL(url, "https://jyml.invalid/");
    } catch {
        throw new TypeError(`JyML DOM: invalid URL for ${name}`);
    }
    if (!["http:", "https:"].includes(parsed.protocol) && !link) {
        throw new TypeError(`JyML DOM: unsafe URL for ${name}`);
    }
    return value;
}

const descriptions = new WeakSet();
const emptyDOMArray = Object.freeze([]);

function description(fields) {
    const value = Object.freeze(fields);
    descriptions.add(value);
    return value;
}

function textDescription(kind, text) {
    if (typeof text !== "string") throw new TypeError("JyML DOM: expected text");
    return description({kind, text});
}

export const dom_text = text => textDescription("text", text);
export const dom_comment = text => textDescription("comment", text);
export const dom_children_empty = () => null;
export const dom_attrs_empty = () => null;
export const dom_identity = value => value;

function isGroup(value) {
    return value.kind === "fragment" || value.kind === "template";
}

function collectChildren(children, value) {
    const pending = [value];
    while (pending.length) {
        const child = pending.pop();
        if (descriptions.has(child)) {
            if (isGroup(child)) {
                for (const root of child.children) children.push(root);
            } else {
                children.push(child);
            }
        } else if (typeof child === "string" || typeof child === "bigint" ||
            typeof child === "number") {
            children.push(dom_text(String(child)));
        } else if (child === null || child?.tag === -1n) {
            // The empty list and None each contribute no child.
        } else if (child?.tag === -2n) {
            pending.push(child.payload);
        } else if (child && Object.hasOwn(child, "head") && Object.hasOwn(child, "tail")) {
            pending.push(child.tail, child.head);
        } else {
            throw new TypeError("JyML DOM: invalid child");
        }
    }
}

// Persistent accumulators preserve left-to-right evaluation without copying
// all prior siblings for each interpolation or attribute.
export const dom_children_add = children => value => {
    const items = [];
    collectChildren(items, value);
    return items.length ? Object.freeze({items: Object.freeze(items), previous: children}) : children;
};

function flattenDOMEntries(entries) {
    if (entries === null) return emptyDOMArray;
    const segments = [];
    for (let entry = entries; entry !== null; entry = entry.previous) segments.push(entry.items);
    const items = [];
    for (let i = segments.length - 1; i >= 0; --i) {
        for (const item of segments[i]) items.push(item);
    }
    return Object.freeze(items);
}

function attributeEntry(name, value) {
    if (typeof name !== "string" || !/^[a-z][a-z0-9_-]*$/.test(name)) {
        throw new TypeError("JyML DOM: invalid attribute name");
    }
    if (value?.tag === -1n) return Object.freeze([name, null]);
    if (value?.tag === -2n) value = value.payload;
    if (!["string", "boolean", "number", "bigint"].includes(typeof value)) {
        throw new TypeError(`JyML DOM: invalid value for attribute ${name}`);
    }
    return Object.freeze([name, value]);
}

export const dom_attr_value = attrs => name => value =>
    Object.freeze({items: Object.freeze([attributeEntry(name, value)]), previous: attrs});
export const dom_attr_string = dom_attr_value;
export const dom_attr_bool = dom_attr_value;

export const dom_attr_spread = attrs => record => {
    const items = Object.entries(record).map(([name, value]) => attributeEntry(name, value));
    return items.length ? Object.freeze({items: Object.freeze(items), previous: attrs}) : attrs;
};

const eventNames = wordSet("click input keydown submit");
const inputEventTags = wordSet("input select textarea");

function checkEventTarget(tag, name) {
    if (!eventNames.has(name) ||
        (name === "input" && !inputEventTags.has(tag)) ||
        (name === "submit" && tag !== "form")) {
        throw new TypeError(`JyML DOM: unsupported ${name} handler on <${tag}>`);
    }
}

export const dom_attr_event = attrs => name => callback => {
    if (typeof callback !== "function") throw new TypeError("JyML DOM: expected an event callback");
    const item = Object.freeze([name, callback]);
    return Object.freeze({items: Object.freeze([item]), previous: attrs});
};

function frozenEntries(values) {
    return Object.freeze(Array.from(values, entry => Object.freeze(entry)));
}

function elementBindings(tag, attrs) {
    const values = new Map();
    const events = new Map();
    for (const [name, value] of flattenDOMEntries(attrs)) {
        if (typeof value === "function") {
            checkEventTarget(tag, name);
            events.set(name, value);
            continue;
        }
        const kind = domAttributeKind(tag, name);
        if (value === null || (kind === "bool" && value === false)) {
            values.delete(name);
        } else if (kind === "bool" && value === true) {
            values.set(name, "");
        } else if (kind === "url" && typeof value === "string") {
            values.set(name, checkedURL(name, value));
        } else if (kind === "text" && typeof value !== "boolean") {
            values.set(name, String(value));
        } else {
            throw new TypeError(`JyML DOM: invalid value for ${kind} attribute ${name} on <${tag}>`);
        }
    }
    return {attributes: frozenEntries(values), events: frozenEntries(events)};
}

const phrasingParents = wordSet(
    "abbr b button cite code em h1 h2 h3 h4 h5 h6 i kbd label mark p pre q " +
    "s samp small span strong sub sup time u var");
const interactiveTags = wordSet("a button input label select textarea");
const elementOnlyParents = {
    colgroup: wordSet("col"),
    dl: wordSet("dt dd"),
    ol: wordSet("li"),
    optgroup: wordSet("option"),
    select: wordSet("option optgroup"),
    table: wordSet("caption colgroup thead tbody tfoot tr"),
    tbody: wordSet("tr"),
    tfoot: wordSet("tr"),
    thead: wordSet("tr"),
    tr: wordSet("td th"),
    ul: wordSet("li"),
};
const childParentRules = new Map();
for (const [parent, children] of Object.entries(elementOnlyParents)) {
    for (const child of children) {
        if (!childParentRules.has(child)) childParentRules.set(child, new Set());
        childParentRules.get(child).add(parent);
    }
}
childParentRules.set("legend", new Set(["fieldset"]));
childParentRules.set("figcaption", new Set(["figure"]));
const interactive = 1;
const label = 2;
const form = 4;
const nonPhrasing = 8;
const headerFooter = 16;
const sectionHeading = 32;
const table = 64;
const tabIndexAttribute = 128;
const sectionHeadingTags = wordSet("article aside h1 h2 h3 h4 h5 h6 nav section");

function tagFlags(tag) {
    let flags = phrasingTags.has(tag) ? 0 : nonPhrasing;
    if (interactiveTags.has(tag)) flags |= interactive;
    if (tag === "label") flags |= label;
    if (tag === "form") flags |= form;
    if (tag === "footer" || tag === "header") flags |= headerFooter;
    if (sectionHeadingTags.has(tag)) flags |= sectionHeading;
    if (tag === "table") flags |= table;
    return flags;
}

function forbiddenDescendants(tag) {
    let flags = phrasingParents.has(tag) ? nonPhrasing : 0;
    if (tag === "a" || tag === "button") flags |= interactive | tabIndexAttribute;
    if (tag === "label") flags |= label;
    if (tag === "form") flags |= form;
    if (tag === "dt" || tag === "th") flags |= headerFooter | sectionHeading;
    if (tag === "footer" || tag === "header") flags |= headerFooter;
    if (tag === "caption") flags |= table;
    return flags;
}

function validDOMChild(parent, childKind, childTag, flags, text) {
    if (voidTags.has(parent)) return false;
    const restricted = Object.hasOwn(elementOnlyParents, parent) ? elementOnlyParents[parent] : null;
    if (childKind === "comment") return true;
    if (childKind === "text") return !restricted || /^[\t\n\f\r ]*$/.test(text);
    if (parent === "textarea" || parent === "option") return false;
    if (restricted && !restricted.has(childTag)) return false;
    const allowedParents = childParentRules.get(childTag);
    if (allowedParents && !allowedParents.has(parent)) return false;
    return !(forbiddenDescendants(parent) & flags);
}

function invalidDOMChild(parent, childKind, childTag) {
    const child = childKind === "element" ? `<${childTag}>` : childKind;
    return new TypeError(`JyML DOM: invalid nesting of ${child} under <${parent}>`);
}

export const dom_element = tag => attrs => children => {
    if (!phrasingTags.has(tag) && !flowTags.has(tag)) {
        throw new TypeError(`JyML DOM: unsafe tag ${tag}`);
    }
    const {attributes, events} = elementBindings(tag, attrs);
    const roots = flattenDOMEntries(children);
    let flags = tagFlags(tag);
    if (attributes.some(([name]) => name === "tabindex")) flags |= tabIndexAttribute;
    for (const child of roots) {
        if (!validDOMChild(tag, child.kind, child.tag, child.flags, child.text)) {
            throw invalidDOMChild(tag, child.kind, child.tag);
        }
        flags |= child.flags ?? 0;
    }
    return description({kind: "element", tag, attributes, events, children: roots, flags});
};

export const dom_fragment = children =>
    description({kind: "fragment", children: flattenDOMEntries(children)});
export const dom_template = children =>
    description({kind: "template", children: flattenDOMEntries(children)});
export const dom_template_node = value =>
    dom_template(dom_children_add(dom_children_empty())(value));

export const dom_document = () => {
    if (!globalThis.document) throw new TypeError("JyML DOM: a browser document is required");
    return globalThis.document;
};

function makeDOMNode(doc, value) {
    if (value.kind === "text") return doc.createTextNode(value.text);
    if (value.kind === "comment") return doc.createComment(value.text);
    const element = doc.createElement(value.tag);
    for (const [name, text] of value.attributes) element.setAttribute(name, text);
    for (const [name, callback] of value.events) addEventBinding(element, name, callback);
    return element;
}

function instantiateDOM(doc, value) {
    const root = makeDOMNode(doc, value);
    const pending = [[root, value]];
    while (pending.length) {
        const [parent, item] = pending.pop();
        for (const child of item.children ?? emptyDOMArray) {
            const node = makeDOMNode(doc, child);
            Node.prototype.appendChild.call(parent, node);
            if (child.kind === "element") pending.push([node, child]);
        }
    }
    return root;
}

const handleRoots = new WeakMap();
const disposedNodes = new WeakSet();

function liveHandle(nodes, emptyPosition) {
    for (const node of nodes) checkLiveNode(node);
    Object.freeze(nodes);
    const handle = Object.freeze({nodes});
    handleRoots.set(handle, nodes.length ? nodes : [emptyPosition]);
    return handle;
}

export const dom_create = value => {
    if (!descriptions.has(value)) throw new TypeError("JyML DOM: expected a description");
    const doc = dom_document();
    const descriptionsToCreate = isGroup(value) ? value.children : [value];
    const nodes = descriptionsToCreate.map(root => instantiateDOM(doc, root));
    // Empty descriptions still have a replaceable position after mounting.
    return liveHandle(nodes, nodes.length ? undefined : doc.createTextNode(""));
};

export const dom_nodes = handle => {
    liveRoots(handle);
    return handle.nodes;
};

function checkLiveNode(node) {
    if (disposedNodes.has(node)) throw new TypeError("JyML DOM: instance has been disposed");
}

function liveRoots(handle) {
    const roots = handleRoots.get(handle);
    if (!roots) throw new TypeError("JyML DOM: expected a live instance");
    for (const node of roots) checkLiveNode(node);
    return roots;
}

function mountTarget(target) {
    if (handleRoots.has(target)) {
        const roots = liveRoots(target);
        if (roots.length !== 1) throw new TypeError("JyML DOM: expected one parent element");
        target = roots[0];
    }
    if (target && nativeNodeType(target) === 9) target = target.body;
    checkLiveNode(target);
    const type = target ? nativeNodeType(target) : 0;
    if (type !== 1 && type !== 11) {
        throw new TypeError("JyML DOM: expected a parent element or document fragment");
    }
    return target;
}

function liveNodeFlags(root) {
    let flags = tagFlags(nativeElementProperty(root, "localName"));
    if (Element.prototype.hasAttribute.call(root, "tabindex")) flags |= tabIndexAttribute;
    for (const child of Element.prototype.querySelectorAll.call(root, "*")) {
        flags |= tagFlags(nativeElementProperty(child, "localName"));
        if (Element.prototype.hasAttribute.call(child, "tabindex")) flags |= tabIndexAttribute;
    }
    return flags;
}

function visitSubtree(roots, visit) {
    const pending = roots.slice();
    while (pending.length) {
        const node = pending.pop();
        visit(node);
        for (const child of nativeNodeProperty(node, "childNodes")) pending.push(child);
    }
}

function syncMountedBindings(node) {
    if (nodeBindings.has(node)) syncEventBindings(node, nativeNodeProperty(node, "isConnected"));
}

function insertDOM(parent, handle, before = null) {
    const roots = liveRoots(handle);
    for (const root of roots) {
        if (Node.prototype.contains.call(root, parent)) {
            throw new TypeError("JyML DOM: cannot mount under a descendant");
        }
    }
    if (nativeNodeType(parent) === 1) {
        const tag = nativeElementProperty(parent, "localName");
        if (tag === "script" || tag === "style") {
            throw new TypeError(`JyML DOM: unsafe mount target <${tag}>`);
        }
        let forbidden = 0;
        for (let ancestor = nativeNodeProperty(parent, "parentElement"); ancestor;
            ancestor = nativeNodeProperty(ancestor, "parentElement")) {
            forbidden |= forbiddenDescendants(nativeElementProperty(ancestor, "localName"));
        }
        for (const root of handle.nodes) {
            const type = nativeNodeType(root);
            const kind = type === 1 ? "element" : type === 3 ? "text" : "comment";
            const childTag = kind === "element" ? nativeElementProperty(root, "localName") : undefined;
            const flags = kind === "element" ? liveNodeFlags(root) : 0;
            if ((flags & forbidden) ||
                !validDOMChild(tag, kind, childTag, flags, nativeNodeProperty(root, "nodeValue"))) {
                throw invalidDOMChild(tag, kind, childTag);
            }
        }
    }
    const doc = nativeNodeType(parent) === 9 ? parent : nativeNodeProperty(parent, "ownerDocument");
    const batch = doc.createDocumentFragment();
    for (const root of roots) batch.appendChild(root);
    Node.prototype.insertBefore.call(parent, batch, before);
    visitSubtree(roots, syncMountedBindings);
}

export const dom_mount = target => handle => {
    insertDOM(mountTarget(target), handle);
};

function detachableRoots(handle) {
    const roots = liveRoots(handle);
    if (roots.some(root => nativeNodeType(root) === 9)) {
        throw new TypeError("JyML DOM: cannot detach a document");
    }
    return roots;
}

function detachRoots(roots) {
    for (const root of roots) {
        const parent = nativeNodeProperty(root, "parentNode");
        if (parent) Node.prototype.removeChild.call(parent, root);
    }
}

export const dom_remove = handle => {
    const roots = detachableRoots(handle);
    visitSubtree(roots, node => syncEventBindings(node, false));
    detachRoots(roots);
};

export const dom_dispose = handle => {
    const roots = detachableRoots(handle);
    visitSubtree(roots, node => {
        for (const binding of nodeBindings.get(node) ?? emptyDOMArray) removeEventBinding(binding);
        disposedNodes.add(node);
    });
    detachRoots(roots);
};

export const dom_replace = old => replacement => {
    const roots = liveRoots(old);
    const replacementRoots = liveRoots(replacement);
    if (roots.length === replacementRoots.length &&
        roots.every((root, index) => root === replacementRoots[index])) return;
    // Query handles can overlap an instance without being the same handle.
    const oldRoots = new Set(roots);
    if (replacementRoots.some(root => oldRoots.has(root))) {
        throw new TypeError("JyML DOM: cannot replace an instance with overlapping roots");
    }
    const parent = nativeNodeProperty(roots[0], "parentNode");
    if (!parent || roots.some(root => nativeNodeProperty(root, "parentNode") !== parent)) {
        throw new TypeError("JyML DOM: cannot replace an unmounted or split instance");
    }
    if (nativeNodeType(parent) === 9) {
        // A document enforces child count and order. Let the native operation
        // validate the replacement before it detaches either live subtree.
        if (roots.length !== 1 || replacementRoots.length !== 1) {
            throw new TypeError("JyML DOM: document child replacement needs single-root instances");
        }
        Node.prototype.replaceChild.call(parent, replacementRoots[0], roots[0]);
        visitSubtree(replacementRoots, syncMountedBindings);
        visitSubtree(roots, node => syncEventBindings(node, false));
        return;
    }
    insertDOM(parent, replacement, roots[0]);
    dom_remove(old);
};

// Registrations belong to native nodes. A selector handle that aliases an
// existing node participates in its lifecycle without reinstalling its handlers.
const nodeBindings = new WeakMap();
const listenerBindings = new WeakMap();
const eventValues = new WeakMap();

function wrapEvent(event, name, node) {
    const value = Object.freeze({});
    eventValues.set(value, {
        event,
        name,
        key: name === "keydown" ? event.key ?? "" : undefined,
        inputValue: name === "input" ? node.value : undefined,
    });
    return value;
}

function eventValue(value, name) {
    const data = eventValues.get(value);
    if (!data || (name && data.name !== name)) {
        throw new TypeError(`JyML DOM: expected ${name ?? "an"} event`);
    }
    return data;
}

export const event_prevent_default = value => {
    eventValue(value).event.preventDefault();
};
export const event_key = value => eventValue(value, "keydown").key;
export const event_input_value = value => eventValue(value, "input").inputValue;

function setEventBindingActive(binding, active) {
    if (binding.active === active) return;
    const {node, name, invoke} = binding;
    if (active) EventTarget.prototype.addEventListener.call(node, name, invoke);
    else EventTarget.prototype.removeEventListener.call(node, name, invoke);
    binding.active = active;
}

function syncEventBindings(node, active) {
    for (const binding of nodeBindings.get(node) ?? emptyDOMArray) {
        setEventBindingActive(binding, active);
    }
}

function addEventBinding(node, name, callback, token) {
    let bindings = nodeBindings.get(node);
    if (!bindings) {
        bindings = new Set();
        nodeBindings.set(node, bindings);
    }
    const invoke = event => {
        if (nativeNodeProperty(node, "isConnected")) callback(wrapEvent(event, name, node));
    };
    const binding = {node, name, invoke, token, active: false};
    setEventBindingActive(binding, nativeNodeProperty(node, "isConnected"));
    bindings.add(binding);
    if (token) listenerBindings.set(token, binding);
}

function removeEventBinding(binding) {
    setEventBindingActive(binding, false);
    const bindings = nodeBindings.get(binding.node);
    bindings.delete(binding);
    if (bindings.size === 0) nodeBindings.delete(binding.node);
    if (binding.token) listenerBindings.delete(binding.token);
}

function liveHTMLElement(handle, tag) {
    const roots = liveRoots(handle);
    const node = roots[0];
    if (roots.length !== 1 || nativeNodeType(node) !== 1 ||
        nativeElementProperty(node, "namespaceURI") !== "http://www.w3.org/1999/xhtml" ||
        (tag && nativeElementProperty(node, "localName") !== tag)) {
        throw new TypeError(`JyML DOM: expected a single ${tag ? `<${tag}>` : "HTML"} element`);
    }
    return node;
}

function nativeElementProperty(element, name) {
    return Object.getOwnPropertyDescriptor(Element.prototype, name).get.call(element);
}

function eventSubscription(name) {
    return handle => callback => {
        const node = liveHTMLElement(handle);
        checkEventTarget(nativeElementProperty(node, "localName"), name);
        if (typeof callback !== "function") throw new TypeError("JyML DOM: expected an event callback");
        const token = Object.freeze({});
        addEventBinding(node, name, callback, token);
        return token;
    };
}

export const event_on_click = eventSubscription("click");
export const event_on_input = eventSubscription("input");
export const event_on_keydown = eventSubscription("keydown");
export const event_on_submit = eventSubscription("submit");
export const event_remove = token => {
    const binding = listenerBindings.get(token);
    if (!binding) throw new TypeError("JyML DOM: expected a live listener");
    removeEventBinding(binding);
};

export const input_value = handle => liveHTMLElement(handle, "input").value;
export const input_set_value = handle => value => {
    liveHTMLElement(handle, "input").value = value;
};
export const button_disabled = handle => liveHTMLElement(handle, "button").disabled;
export const button_set_disabled = handle => disabled => {
    liveHTMLElement(handle, "button").disabled = disabled;
};
export const form_reset = handle => {
    HTMLFormElement.prototype.reset.call(liveHTMLElement(handle, "form"));
};
export const form_request_submit = handle => {
    HTMLFormElement.prototype.requestSubmit.call(liveHTMLElement(handle, "form"));
};
export const canvas_width = handle => BigInt(liveHTMLElement(handle, "canvas").width);
export const canvas_height = handle => BigInt(liveHTMLElement(handle, "canvas").height);
export const canvas_fill_rect = handle => x => y => width => height => {
    const context = liveHTMLElement(handle, "canvas").getContext("2d");
    if (!context) throw new TypeError("JyML DOM: a 2D canvas context is required");
    context.fillRect(x, y, width, height);
};

// JyML maps promises without flattening the payload type. Protect promises and
// records with a callable `then` from native adoption; all other payloads cross
// the JS boundary directly.
const promisePayloads = new WeakMap();

function packPromiseValue(value) {
    if (typeof value?.then !== "function") return value;
    const capsule = Object.freeze(Object.create(null));
    promisePayloads.set(capsule, value);
    return capsule;
}

function unpackPromiseValue(value) {
    return promisePayloads.get(value) ?? value;
}

function rejectionText(reason) {
    try {
        const message = reason?.message;
        return typeof message === "string" ? message : String(reason);
    } catch {
        return "Promise rejected";
    }
}

export const promise_resolve = value => Promise.resolve(packPromiseValue(value));
export const promise_reject = reason => Promise.reject(reason);
export const promise_then = callback => promise =>
    Promise.resolve(promise).then(value => packPromiseValue(callback(unpackPromiseValue(value))));
export const promise_catch = callback => promise =>
    Promise.resolve(promise).catch(reason => packPromiseValue(callback(rejectionText(reason))));
export const promise_observe = success => failure => promise => {
    Promise.resolve(promise).then(value => success(unpackPromiseValue(value)),
        reason => failure(rejectionText(reason)));
};

// Query descriptors are immutable and can be passed independently of their
// evaluation context. The source stays verbatim for the native engines.
const selectors = new WeakMap();
const xpaths = new WeakMap();

export const dom_selector = source => {
    const selector = Object.freeze({});
    selectors.set(selector, source);
    return selector;
};

// The compiler supplies the XPath AST's result-kind name.
export const dom_xpath = kind => source => {
    const xpath = Object.freeze({});
    xpaths.set(xpath, {kind, source});
    return xpath;
};

function nativeNodeProperty(node, name) {
    if (!globalThis.Node) throw new TypeError("JyML DOM: browser nodes are required");
    // A native getter checks the WebIDL brand and also accepts other realms.
    return Object.getOwnPropertyDescriptor(Node.prototype, name).get.call(node);
}

function nativeNodeType(node) {
    return nativeNodeProperty(node, "nodeType");
}

function queryContext(value) {
    if (!handleRoots.has(value)) {
        checkLiveNode(value);
        return value;
    }
    liveRoots(value);
    const {nodes} = value;
    if (nodes.length !== 1) throw new TypeError("JyML DOM: a query needs exactly one context root");
    return nodes[0];
}

function selectorContext(node) {
    switch (nativeNodeType(node)) {
    case 1: return Element.prototype;
    case 9: return Document.prototype;
    case 11: return DocumentFragment.prototype;
    default: throw new TypeError("JyML DOM: CSS requires an element, document, or document fragment");
    }
}

function selectorSource(selector) {
    if (!selectors.has(selector)) throw new TypeError("JyML DOM: expected a CSS selector");
    return selectors.get(selector);
}

function option(value) {
    return value === null ? variant_make(-1n)(undefined) : variant_make(-2n)(value);
}

function orderedList(length, at) {
    let list = list_nil();
    for (let index = length - 1; index >= 0; --index) list = list_cons(at(index))(list);
    return list;
}

export const dom_select = context => selector => {
    const node = queryContext(context);
    const match = selectorContext(node).querySelector.call(node, selectorSource(selector));
    return option(match === null ? null : liveHandle([match]));
};

export const dom_select_all = context => selector => {
    const node = queryContext(context);
    const matches = selectorContext(node).querySelectorAll.call(node, selectorSource(selector));
    return orderedList(matches.length, index => liveHandle([matches[index]]));
};

function xpathDocument(node) {
    switch (nativeNodeType(node)) {
    case 9: return node;
    // Element, attribute, text, CDATA, processing instruction, and comment.
    case 1: case 2: case 3: case 4: case 7: case 8:
        return nativeNodeProperty(node, "ownerDocument");
    default: throw new TypeError("JyML DOM: unsupported XPath context node");
    }
}

function attribute(node) {
    if (nativeNodeType(node) !== 2) throw new TypeError("JyML DOM: expected an attribute");
    return node;
}

export const attribute_name = node => attribute(node).name;
export const attribute_local_name = node => attribute(node).localName;
export const attribute_namespace_uri = node => option(attribute(node).namespaceURI);
export const attribute_value = node => attribute(node).value;

export const dom_evaluate = context => xpath => {
    const query = xpaths.get(xpath);
    if (!query) throw new TypeError("JyML DOM: expected an XPath expression");
    const node = queryContext(context);
    const doc = xpathDocument(node);
    const resolve = prefix => prefix === "xml" ? "http://www.w3.org/XML/1998/namespace" :
        Node.prototype.lookupNamespaceURI.call(node, prefix);
    const {kind, source} = query;
    const isNodeSet = kind === "node-set" || kind === "attribute-set";
    const result = Document.prototype.evaluate.call(doc, source, node, resolve,
        isNodeSet ? XPathResult.ORDERED_NODE_SNAPSHOT_TYPE : XPathResult.ANY_TYPE, null);
    if (kind === "node-set") {
        return orderedList(result.snapshotLength, index => liveHandle([result.snapshotItem(index)]));
    }
    if (kind === "attribute-set") {
        return orderedList(result.snapshotLength, index => attribute(result.snapshotItem(index)));
    }
    if (kind === "string" && result.resultType === XPathResult.STRING_TYPE) return result.stringValue;
    if (kind === "number" && result.resultType === XPathResult.NUMBER_TYPE) return result.numberValue;
    if (kind === "boolean" && result.resultType === XPathResult.BOOLEAN_TYPE) return result.booleanValue;
    throw new TypeError("JyML DOM: native XPath result does not match the inferred type");
};
