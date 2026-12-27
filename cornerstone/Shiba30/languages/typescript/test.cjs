'use strict';

const assert = require('node:assert/strict');
const { spawnSync } = require('node:child_process');
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const test = require('node:test');

function run(provider, input, cwd) {
  const child = spawnSync(process.execPath, [path.join(__dirname, `${provider}.cjs`)], {
    cwd, input, encoding: 'utf8',
  });
  assert.ifError(child.error);
  assert.equal(child.status, 0, child.stderr);
  assert.equal(child.stderr, '');
  return child.stdout;
}

test('postorder tree uses UTF-8 byte ranges, including BOM and CRLF', () => {
  const input = '\uFEFF#!/usr/bin/env ts-node\r\nconst [ , é] = [1, "🌏"];';
  const lines = run('parser', input).trimEnd().split('\n');
  assert.deepEqual(lines.splice(0, 2), ['SHIBA30-TREE/1', 'AST']);
  const root = lines.pop().split('\t');
  assert.deepEqual(root, ['R', String(lines.length - 1)]);
  const nodes = lines.map(line => line.split('\t'));
  const bytes = Buffer.from(input);
  const parents = Array(nodes.length).fill(0);
  for (const [id, [tag, kind, start, end, text, children]] of nodes.entries()) {
    assert.equal(tag, 'N');
    assert.match(kind, /^[a-zA-Z_][\w.:-]*$/);
    assert.ok(+start <= +end && +end <= bytes.length);
    if (text !== '-') assert.equal(text, bytes.subarray(+start, +end).toString('hex'));
    if (children === '-') continue;
    for (const child of children.split(',').map(Number)) {
      assert.ok(child < id);
      assert.ok(+start <= +nodes[child][2] && +nodes[child][3] <= +end);
      parents[child]++;
    }
  }
  assert.deepEqual(parents, [...Array(nodes.length - 1).fill(1), 0]);
  assert.ok(nodes.some(node => node[1] === 'VariableStatement'));
  assert.ok(nodes.some(node => node[1] === 'Identifier' && node[4] === 'c3a9'));
  assert.deepEqual(nodes.at(-1).slice(1, 4), ['SourceFile', '0', String(bytes.length)]);
});

test('syntax and semantic diagnostics use the original byte offsets', () => {
  const prefix = '\uFEFFconst é = "🌏";\r\nconst ';
  for (const [provider, magic, input, code] of [
    ['parser', 'TREE', `${prefix}= 42;`, 1134],
    ['checker', 'CHECK', `${prefix}x: number = "bad";`, 2322],
  ]) {
    const [header, record, tail] = run(provider, input).split('\n');
    assert.equal(header, `SHIBA30-${magic}/1`);
    const [tag, offset, message] = record.split('\t');
    assert.equal(tag, 'ERROR');
    assert.equal(+offset, Buffer.byteLength(prefix));
    assert.match(Buffer.from(message, 'hex').toString('utf8'), new RegExp(`^TS${code}: `));
    assert.equal(tail, '');
  }
});

test('checker has built-in types and ignores the source directory', t => {
  const directory = fs.mkdtempSync(path.join(os.tmpdir(), 'shiba30-ts-'));
  t.after(() => fs.rmSync(directory, { recursive: true, force: true }));
  fs.writeFileSync(path.join(directory, 'tsconfig.json'), '{"compilerOptions":{"strict":false}}');
  fs.writeFileSync(path.join(directory, 'present.ts'), 'export const value = 42;');
  const check = input => run('checker', input, directory);
  assert.equal(check('const value: Promise<number> = Promise.resolve(1);'), 'SHIBA30-CHECK/1\nCHECKED\n');
  assert.equal(check('/// <reference lib="dom" />\ndocument.title = "title";'), 'SHIBA30-CHECK/1\nCHECKED\n');
  assert.match(check('const value: number = null;'), /^SHIBA30-CHECK\/1\nERROR\t/);
  for (const input of [
    'import { value } from "./present"; value.toFixed();',
    'import "./present";',
    '/// <reference path="./present.ts" />\nconst x = 1;',
    '/// <reference types="node" />\nconst x = 1;',
    '// @ts-nocheck\nconst x: number = "unchecked";',
  ]) {
    assert.equal(check(input), 'SHIBA30-CHECK/1\nINCOMPLETE\n', input);
  }
});
