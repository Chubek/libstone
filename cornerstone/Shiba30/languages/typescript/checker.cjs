#!/usr/bin/env node
'use strict';

const fs = require('node:fs');
const path = require('node:path');
const { sourceName, loadCompiler, readInput, byteOffsets, parse, errorRecord } = require('./compiler.cjs');

function makeHost(ts, source, libraryDirectory) {
  // The compiler sees only virtual files. In particular, paths in imports and
  // references never become filesystem paths outside the trusted compiler package.
  const libraryRoot = '/lib';
  const libraryFiles = new Map();
  function readFile(file) {
    if (file === sourceName) return source.text;
    if (!/^\/lib\/lib(?:\.[a-z0-9]+)*\.d\.ts$/.test(file)) return undefined;
    if (!libraryFiles.has(file)) {
      const diskPath = path.join(libraryDirectory, path.basename(file));
      try {
        libraryFiles.set(file, fs.readFileSync(diskPath, 'utf8'));
      } catch (error) {
        if (error.code !== 'ENOENT') throw error;
        libraryFiles.set(file, undefined);
      }
    }
    return libraryFiles.get(file);
  }

  return {
    getSourceFile(file, target) {
      if (file === sourceName) return source;
      const text = readFile(file);
      return text === undefined ? undefined : ts.createSourceFile(file, text, target);
    },
    getDefaultLibFileName: options => `${libraryRoot}/${ts.getDefaultLibFileName(options)}`,
    getDefaultLibLocation: () => libraryRoot,
    getCurrentDirectory: () => '/',
    getDirectories: () => [],
    directoryExists: name => name === '/' || name === libraryRoot,
    fileExists: file => readFile(file) !== undefined,
    resolveModuleNameLiterals: literals => literals.map(() => ({ resolvedModule: undefined })),
    readFile,
    getCanonicalFileName: name => name,
    useCaseSensitiveFileNames: () => true,
    getNewLine: () => '\n',
    writeFile() { throw new Error('emit is disabled'); },
  };
}

function result() {
  const { ts, libraryDirectory } = loadCompiler();
  const { text, bomBytes } = readInput();
  const source = parse(ts, text);
  const report = diagnostic => errorRecord(ts, diagnostic, byteOffsets(text, bomBytes));
  if (source.parseDiagnostics.length) return report(source.parseDiagnostics[0]);
  if (source.checkJsDirective?.enabled === false || source.hasNoDefaultLib ||
      source.referencedFiles.length || source.typeReferenceDirectives.length) {
    return 'INCOMPLETE\n';
  }

  const options = {
    strict: true,
    noEmit: true,
    target: ts.ScriptTarget.ES2022,
    module: ts.ModuleKind.ESNext,
    moduleResolution: ts.ModuleResolutionKind.Bundler,
    lib: ['lib.es2022.d.ts'],
    types: [],
    noResolve: true,
    noUncheckedSideEffectImports: true,
    skipLibCheck: true,
  };
  const host = makeHost(ts, source, libraryDirectory);
  const program = ts.createProgram([sourceName], options, host);
  const errors = ts.getPreEmitDiagnostics(program).filter(d => d.category === ts.DiagnosticCategory.Error);
  // Unresolved modules can change types throughout the file and cause
  // secondary errors. Diagnose only when the isolated check could finish.
  // TS 6 gives unresolved side-effect imports their own diagnostic (TS2882).
  const unresolved = new Set([2307, 2664, 2792, 2882]);
  if (errors.some(d => d.file !== source || unresolved.has(d.code))) return 'INCOMPLETE\n';
  return errors.length ? report(errors[0]) : 'CHECKED\n';
}

try {
  process.stdout.write(`SHIBA30-CHECK/1\n${result()}`);
} catch (error) {
  process.stderr.write(`TypeScript checker: ${error.message}\n`);
  process.stdout.write('SHIBA30-CHECK/1\nINCOMPLETE\n');
}
