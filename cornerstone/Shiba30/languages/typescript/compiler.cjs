'use strict';

const fs = require('node:fs');
const path = require('node:path');
const { TextDecoder } = require('node:util');

const sourceName = '/input.ts';

function loadCompiler() {
  const aux = path.resolve(__dirname, '../../../../.aux');
  const material = path.join(aux, 'sources-of-truth', 'typscript-material');
  const candidates = [
    'typescript',
    path.resolve(path.dirname(process.execPath), '../lib/node_modules/typescript'),
    '/usr/local/lib/node_modules/typescript',
    '/usr/lib/node_modules/typescript',
    path.join(aux, 'node_modules', 'typescript'),
    path.join(material, 'typescript'),
    path.join(material, 'node_modules', 'typescript'),
    path.join(material, 'TypeScript-Website-2', 'node_modules', 'typescript'),
  ];
  for (const candidate of candidates) {
    let entry;
    try {
      entry = require.resolve(candidate);
    } catch (error) {
      if (error.code !== 'MODULE_NOT_FOUND') throw error;
      continue;
    }

    const ts = require(entry);
    const [major, minor] = String(ts.versionMajorMinor).split('.').map(Number);
    if (major >= 6 || (major === 5 && minor >= 6)) {
      return { ts, libraryDirectory: path.dirname(fs.realpathSync(entry)) };
    }
  }
  throw new Error('TypeScript 5.6 or newer is required; install the official typescript package or set NODE_PATH to its node_modules directory');
}

function readInput() {
  const text = new TextDecoder('utf-8', { fatal: true, ignoreBOM: true })
    .decode(fs.readFileSync(0));
  // Match the compiler's normal BOM handling (including before a shebang),
  // while keeping the BOM bytes in wire offsets.
  return text.startsWith('\uFEFF') ? { text: text.slice(1), bomBytes: 3 } : { text, bomBytes: 0 };
}

function byteOffsets(text, bomBytes) {
  const offsets = new Uint32Array(text.length + 1);
  let bytes = bomBytes;
  for (let i = 0; i < text.length; i++) {
    const code = text.codePointAt(i);
    offsets[i] = bytes;
    if (code > 0xffff) {
      // An offset inside a surrogate pair denotes the start of its UTF-8 scalar.
      offsets[++i] = bytes;
      bytes += 4;
    } else {
      bytes += code < 0x80 ? 1 : code < 0x800 ? 2 : 3;
    }
  }
  offsets[text.length] = bytes;
  return offsets;
}

function parse(ts, text) {
  return ts.createSourceFile(sourceName, text, ts.ScriptTarget.ES2022, true, ts.ScriptKind.TS);
}

function hex(text) {
  return Buffer.from(text, 'utf8').toString('hex') || '-';
}

function errorRecord(ts, diagnostic, offsets) {
  const message = ts.flattenDiagnosticMessageText(diagnostic.messageText, '\n');
  return `ERROR\t${offsets[diagnostic.start] ?? 0}\t${hex(`TS${diagnostic.code}: ${message}`)}\n`;
}

module.exports = { sourceName, loadCompiler, readInput, byteOffsets, parse, hex, errorRecord };
