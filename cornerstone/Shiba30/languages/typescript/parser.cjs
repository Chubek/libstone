#!/usr/bin/env node
'use strict';

const { loadCompiler, readInput, byteOffsets, parse, hex, errorRecord } = require('./compiler.cjs');

function frame(ts, node) {
  const children = [];
  ts.forEachChild(node, child => { children.push(child); });
  return { node, children, childIds: [] };
}

function writeTree(ts, source, text, offsets) {
  const kinds = new Map();
  for (const [name, value] of Object.entries(ts.SyntaxKind)) {
    // Enum reverse lookups can use aliases such as FirstStatement.
    if (typeof value === 'number' && !/^(?:First|Last|Count$)/.test(name)) {
      kinds.set(value, name);
    }
  }

  const stack = [frame(ts, source)];
  const records = ['SHIBA30-TREE/1', 'AST'];
  let id = 0;
  while (stack.length) {
    const current = stack[stack.length - 1];
    if (current.childIds.length < current.children.length) {
      stack.push(frame(ts, current.children[current.childIds.length]));
      continue;
    }

    const { node, childIds } = stack.pop();
    const start = node === source ? 0 : node.getStart(source);
    const begin = node === source ? 0 : offsets[start];
    const end = node.getEnd();
    const payload = childIds.length === 0 && node !== source ? hex(text.slice(start, end)) : '-';
    const children = childIds.length === 0 ? '-' : childIds.join(',');
    records.push(`N\t${kinds.get(node.kind)}\t${begin}\t${offsets[end]}\t${payload}\t${children}`);
    if (stack.length) stack[stack.length - 1].childIds.push(id);
    id++;
  }
  records.push(`R\t${id - 1}\n`);
  process.stdout.write(records.join('\n'));
}

function main() {
  const { ts } = loadCompiler();
  const { text, bomBytes } = readInput();
  const source = parse(ts, text);
  const offsets = byteOffsets(text, bomBytes);
  const diagnostic = source.parseDiagnostics[0];
  if (diagnostic) {
    process.stdout.write(`SHIBA30-TREE/1\n${errorRecord(ts, diagnostic, offsets)}`);
    return;
  }
  writeTree(ts, source, text, offsets);
}

try {
  main();
} catch (error) {
  process.stderr.write(`TypeScript parser: ${error.message}\n`);
  process.exitCode = 1;
}
