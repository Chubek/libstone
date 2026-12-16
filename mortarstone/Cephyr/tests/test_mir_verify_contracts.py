#!/usr/bin/env python3
"""Structural verification contracts of the Cephyr MIR verifier.

Two independent harnesses are compiled from the real sources:

* the wire model (``ArchonMIRModule``) through ``cephyr_mir_check_contracts``
  in ``src/mir_verify.c``;
* the Sea-of-Nodes graph through ``cephyr::mir::verify_contracts`` in
  ``src/mir_verify.h``.

Every malformed input must be rejected with the documented contract code and a
diagnostic that starts with the stable contract name; every well-formed input
must be accepted.
"""

import argparse
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest


CEPHYR = Path(__file__).resolve().parents[1]
ROOT = CEPHYR.parents[1]
ACSEM = ROOT / "scripts/acsem/acsem.pl"
SCHEMA = CEPHYR / "MIR.acsem"
GENERATE = CEPHYR / "cmake/generate_mir_model.py"
NATIVE = ROOT / "cornerstone/Archon/archon/irgen/native"


WIRE_HARNESS = r"""
#include "mir_verify.h"

#include <NativeInternal.h>

#include <stdio.h>
#include <string.h>

/* The wire harness exercises only the structural contract checker, so the
 * full verifier and the text front end are stubbed out. */
int an_verify(ANContext *ctx, const ArchonMIRModule *module)
{
    (void)ctx;
    (void)module;
    return 1;
}

ArchonBackendStatus archon_backend_compile_text(const char *text, size_t size,
    const ArchonBackendOptions *options, ArchonBackendArtifact *artifact,
    ArchonBackendDiagnostic *diagnostic)
{
    (void)text;
    (void)size;
    (void)options;
    (void)artifact;
    (void)diagnostic;
    return ARCHON_BACKEND_OK;
}

static int failures;

static void expect(const char *name, const ArchonMIRModule *module,
    CephyrMIRContract want)
{
    CephyrMIRContract got = CEPHYR_MIR_CONTRACT_OK;
    ArchonBackendDiagnostic diagnostic;
    ArchonBackendStatus status;
    memset(&diagnostic, 0, sizeof(diagnostic));
    status = cephyr_mir_check_contracts(module, &got, &diagnostic);
    if (got != want) {
        fprintf(stderr, "%s: contract %d, want %d\n", name, (int)got, (int)want);
        ++failures;
        return;
    }
    if (want == CEPHYR_MIR_CONTRACT_OK) {
        if (status != ARCHON_BACKEND_OK) {
            fprintf(stderr, "%s: rejected: %s\n", name, diagnostic.message);
            ++failures;
        }
        return;
    }
    if (status == ARCHON_BACKEND_OK) {
        fprintf(stderr, "%s: accepted\n", name);
        ++failures;
        return;
    }
    if (strncmp(diagnostic.message, cephyr_mir_contract_name(want),
                strlen(cephyr_mir_contract_name(want)))) {
        fprintf(stderr, "%s: message %s does not name %s\n", name,
            diagnostic.message, cephyr_mir_contract_name(want));
        ++failures;
    }
    if (diagnostic.stage != ARCHON_BACKEND_VERIFY) {
        fprintf(stderr, "%s: stage %d\n", name, (int)diagnostic.stage);
        ++failures;
    }
}

/* A well-formed two-block function:
 *   block 0: const 1; br 1 (1)
 *   block 1: param 2; ret 2
 */
static ArchonMIRType types[3] = {ARCHON_MIR_I64, ARCHON_MIR_I64, ARCHON_MIR_I64};
static ArchonMIRInst entry_insts[1];
static ArchonValue entry_params[1];
static ArchonValue edge_args[1];
static ArchonValue block1_params[1];
static ArchonValue repeated_params[2];
static ArchonValue repeated_args[2];
static ArchonMIRBlock blocks[2];
static ArchonMIRFunction functions[1];
static ArchonMIRModule module;

static void build(void)
{
    entry_insts[0] = (ArchonMIRInst){.op = ARCHON_MIR_CONST, .dst = 1, .a = ARCHON_MIR_NONE,
        .b = ARCHON_MIR_NONE, .imm = 7, .symbol = NULL, .args = NULL, .arg_count = 0};
    edge_args[0] = 1;
    block1_params[0] = 2;
    blocks[0] = (ArchonMIRBlock){.params = entry_params, .param_count = 0,
        .insts = entry_insts, .inst_count = 1,
        .term = {.kind = ARCHON_MIR_BR, .value = ARCHON_MIR_NONE,
            .yes = {.target = 1, .args = edge_args, .arg_count = 1},
            .no = {.target = 0, .args = NULL, .arg_count = 0}}};
    blocks[1] = (ArchonMIRBlock){.params = block1_params, .param_count = 1,
        .insts = NULL, .inst_count = 0,
        .term = {.kind = ARCHON_MIR_RETURN, .value = 2,
            .yes = {.target = 0, .args = NULL, .arg_count = 0},
            .no = {.target = 0, .args = NULL, .arg_count = 0}}};
    functions[0] = (ArchonMIRFunction){.name = "f", .result = ARCHON_MIR_I64,
        .types = types, .value_count = 3, .param_count = 1, .blocks = blocks,
        .block_count = 2, .locals = NULL, .local_count = 0};
    module = (ArchonMIRModule){.version = ARCHON_MIR_SCHEMA_VERSION, .functions = functions,
        .function_count = 1, .imports = NULL, .import_count = 0, .globals = NULL,
        .global_count = 0};
}

int main(void)
{
    ArchonMIRModule saved;

    build();
    expect("well-formed", &module, CEPHYR_MIR_CONTRACT_OK);

    build();
    blocks[1].term.kind = (ArchonMIRTermKind)0;
    expect("unknown terminator", &module, CEPHYR_MIR_CONTRACT_BLOCK_SHAPE);

    build();
    functions[0].block_count = 0;
    expect("no blocks", &module, CEPHYR_MIR_CONTRACT_BLOCK_SHAPE);

    build();
    module.version = 99;
    expect("version", &module, CEPHYR_MIR_CONTRACT_BLOCK_SHAPE);

    build();
    blocks[0].term.value = 1;
    expect("br with a value", &module, CEPHYR_MIR_CONTRACT_TERMINATOR_ARITY);

    build();
    blocks[0].term.kind = ARCHON_MIR_CBR;
    blocks[0].term.value = ARCHON_MIR_NONE;
    expect("cbr without a condition", &module, CEPHYR_MIR_CONTRACT_TERMINATOR_ARITY);

    build();
    blocks[1].term.value = ARCHON_MIR_NONE;
    expect("ret without a value", &module, CEPHYR_MIR_CONTRACT_TERMINATOR_ARITY);

    build();
    functions[0].result = ARCHON_MIR_VOID;
    expect("void ret with a value", &module, CEPHYR_MIR_CONTRACT_TERMINATOR_ARITY);

    build();
    functions[0].result = ARCHON_MIR_VOID;
    blocks[1].term.value = ARCHON_MIR_NONE;
    expect("void ret", &module, CEPHYR_MIR_CONTRACT_OK);

    build();
    block1_params[0] = 0;
    expect("block parameter redefines an ABI parameter", &module,
        CEPHYR_MIR_CONTRACT_BLOCK_PARAMETERS);

    build();
    repeated_params[0] = repeated_params[1] = 2;
    repeated_args[0] = repeated_args[1] = 1;
    blocks[1].params = repeated_params;
    blocks[1].param_count = 2;
    blocks[0].term.yes.args = repeated_args;
    blocks[0].term.yes.arg_count = 2;
    expect("duplicate block parameter", &module, CEPHYR_MIR_CONTRACT_BLOCK_PARAMETERS);

    build();
    blocks[0].params = block1_params;
    blocks[0].param_count = 1;
    expect("entry block parameters", &module, CEPHYR_MIR_CONTRACT_BLOCK_PARAMETERS);

    build();
    blocks[1].params = NULL;
    expect("parameter range without storage", &module, CEPHYR_MIR_CONTRACT_BLOCK_PARAMETERS);

    build();
    blocks[0].term.yes.arg_count = 0;
    expect("successor arity", &module, CEPHYR_MIR_CONTRACT_SUCCESSOR_ARITY);

    build();
    blocks[1].param_count = 0;
    expect("destination without parameters", &module, CEPHYR_MIR_CONTRACT_SUCCESSOR_ARITY);

    build();
    blocks[0].term.yes.target = 2;
    expect("successor target", &module, CEPHYR_MIR_CONTRACT_SUCCESSOR_ARITY);

    build();
    blocks[0].term.yes.args = NULL;
    expect("successor argument storage", &module, CEPHYR_MIR_CONTRACT_SUCCESSOR_ARITY);

    saved = module;
    expect("null module", NULL, CEPHYR_MIR_CONTRACT_BLOCK_SHAPE);
    (void)saved;

    if (strcmp(cephyr_mir_contract_name(CEPHYR_MIR_CONTRACT_EFFECT_CHAIN),
               "mir.contract.effect-chain") ||
        strcmp(cephyr_mir_contract_name((CephyrMIRContract)99), "mir.contract.unknown")) {
        fprintf(stderr, "contract names are not stable\n");
        ++failures;
    }
    return failures != 0;
}
"""


GRAPH_HARNESS = r"""
#include "mir_verify.h"

#include <cstdio>
#include <cstring>

/* Only cephyr_mir_contract_name() is needed from the wire translation unit, so
 * the verifier and text front end are stubbed. The declarations use C linkage
 * with opaque pointers because NativeInternal.h is a C header. */
extern "C" {
int an_verify(void *ctx, const ArchonMIRModule *module)
{
    (void)ctx;
    (void)module;
    return 1;
}

ArchonBackendStatus archon_backend_compile_text(const char *text, size_t size,
    const ArchonBackendOptions *options, ArchonBackendArtifact *artifact,
    ArchonBackendDiagnostic *diagnostic)
{
    (void)text;
    (void)size;
    (void)options;
    (void)artifact;
    (void)diagnostic;
    return ARCHON_BACKEND_OK;
}
}

using namespace cephyr::mir;

namespace {

int failures;

void expect(const char *name, const Graph &graph, CephyrMIRContract want)
{
    ContractDiagnostic diagnostic;
    const bool ok = verify_contracts(graph, &diagnostic);
    if (ok != (want == CEPHYR_MIR_CONTRACT_OK) || diagnostic.contract != want) {
        std::fprintf(stderr, "%s: ok=%d contract=%d want=%d (%s)\n", name, ok ? 1 : 0,
                     static_cast<int>(diagnostic.contract), static_cast<int>(want),
                     diagnostic.message);
        ++failures;
        return;
    }
    if (!ok && (!diagnostic.message || !diagnostic.message[0])) {
        std::fprintf(stderr, "%s: empty detail message\n", name);
        ++failures;
    }
    if (!ok && std::strcmp(cephyr_mir_contract_name(want), "mir.contract.unknown") == 0) {
        std::fprintf(stderr, "%s: unstable contract name\n", name);
        ++failures;
    }
}

Input control(NodeId source) { return Input{source, EdgeKind::control}; }
Input data(NodeId source) { return Input{source, EdgeKind::data}; }
Input effect(NodeId source) { return Input{source, EdgeKind::effect}; }

// start -> b0 --br--> b1 --ret--> exit; b1 takes one i64 parameter. Block 0
// holds one pure operation (const) and one ordered operation (store).
Graph good()
{
    Graph g;
    const auto node = [&](NodeKind kind, BlockId block, Opcode opcode = Opcode::invalid,
                          ValueId value = no_value, ValueType type = ValueType::void_) {
        Node n;
        n.kind = kind;
        n.block = block;
        n.opcode = opcode;
        n.value = value;
        n.type = type;
        return g.add_node(std::move(n));
    };
    g.start = node(NodeKind::start, no_block);
    const auto fp = node(NodeKind::parameter, no_block, Opcode::invalid, 0, ValueType::ptr);
    const auto r0 = node(NodeKind::region, 0);
    const auto r1 = node(NodeKind::region, 1);
    const auto t0 = node(NodeKind::terminator, 0, Opcode::br);
    const auto t1 = node(NodeKind::terminator, 1, Opcode::ret);
    const auto c = node(NodeKind::operation, 0, Opcode::const_, 0, ValueType::i64);
    const auto p = node(NodeKind::parameter, 1, Opcode::invalid, 1, ValueType::i64);
    const auto st = node(NodeKind::operation, 0, Opcode::store);
    g.blocks.push_back({r0, t0, {}});
    g.blocks.push_back({r1, t1, g.add_inputs({data(p)})});
    g.nodes[fp].inputs = g.add_inputs({control(g.start)});
    g.nodes[c].inputs = g.add_inputs({control(r0)});
    g.nodes[p].inputs = g.add_inputs({control(r1)});
    g.nodes[st].inputs = g.add_inputs({control(r0), effect(r0), data(fp), data(c)});
    g.successors.push_back({t0, 1, g.add_inputs({data(c)})});
    g.nodes[t0].inputs = g.add_inputs({control(r0), effect(st)});
    g.nodes[t1].inputs = g.add_inputs({control(r1), effect(r1), data(p)});
    g.nodes[r0].inputs = g.add_inputs({control(g.start), effect(g.start)});
    g.nodes[r1].inputs = g.add_inputs({control(t0), effect(t0)});
    return g;
}

} // namespace

int main()
{
    expect("well-formed", good(), CEPHYR_MIR_CONTRACT_OK);

    {
        Graph g = good();
        g.blocks[1].region = g.blocks[0].region; // one region claimed twice.
        expect("shared region", g, CEPHYR_MIR_CONTRACT_BLOCK_SHAPE);
    }
    {
        Graph g = good();
        g.blocks[0].region = g.blocks[0].terminator; // wrong node kind.
        expect("region is a terminator", g, CEPHYR_MIR_CONTRACT_BLOCK_SHAPE);
    }
    {
        Graph g = good();
        Node extra;
        extra.kind = NodeKind::region;
        extra.block = 0;
        g.add_node(std::move(extra)); // a second region for block 0.
        expect("extra region", g, CEPHYR_MIR_CONTRACT_BLOCK_SHAPE);
    }
    {
        Graph g = good();
        Node extra;
        extra.kind = NodeKind::terminator;
        extra.block = 1;
        extra.opcode = Opcode::ret;
        g.add_node(std::move(extra)); // a second terminator for block 1.
        expect("extra terminator", g, CEPHYR_MIR_CONTRACT_BLOCK_SHAPE);
    }
    {
        Graph g = good();
        g.nodes[g.blocks[0].terminator].inputs = g.add_inputs({control(g.blocks[0].region),
                                                               effect(g.blocks[0].region),
                                                               data(0)});
        expect("br with a value", g, CEPHYR_MIR_CONTRACT_TERMINATOR_ARITY);
    }
    {
        Graph g = good();
        g.nodes[g.blocks[1].terminator].opcode = Opcode::cbr;
        g.nodes[g.blocks[1].terminator].inputs = g.add_inputs({control(g.blocks[1].region),
                                                               effect(g.blocks[1].region)});
        expect("cbr without a condition", g, CEPHYR_MIR_CONTRACT_TERMINATOR_ARITY);
    }
    {
        Graph g = good();
        g.nodes[g.blocks[1].terminator].inputs = g.add_inputs({control(g.blocks[1].region),
                                                               effect(g.blocks[1].region),
                                                               data(0), data(1)});
        expect("ret with two values", g, CEPHYR_MIR_CONTRACT_TERMINATOR_ARITY);
    }
    {
        Graph g = good();
        g.blocks[1].parameters = g.add_inputs({data(0), data(1)});
        expect("parameter range length", g, CEPHYR_MIR_CONTRACT_BLOCK_PARAMETERS);
    }
    {
        Graph g = good();
        g.blocks[1].parameters = g.add_inputs({data(g.blocks[1].region)});
        expect("parameter is not a parameter node", g, CEPHYR_MIR_CONTRACT_BLOCK_PARAMETERS);
    }
    {
        Graph g = good();
        const auto store = g.nodes.size() - 1; // the ordered operation.
        g.nodes[store].inputs = g.add_inputs({control(g.blocks[0].region),
                                              data(0), data(1)});
        expect("ordered operation without an effect edge", g,
               CEPHYR_MIR_CONTRACT_EFFECT_CHAIN);
    }
    {
        Graph g = good();
        const auto store = g.nodes.size() - 1;
        g.nodes[g.blocks[0].terminator].inputs =
            g.add_inputs({control(g.blocks[0].region), effect(g.blocks[0].region)});
        (void)store; // the terminator no longer closes the chain.
        expect("terminator does not close the chain", g, CEPHYR_MIR_CONTRACT_EFFECT_CHAIN);
    }
    {
        Graph g = good();
        const auto r0 = g.blocks[0].region;
        Node pure;
        pure.kind = NodeKind::operation;
        pure.block = 0;
        pure.opcode = Opcode::copy;
        pure.value = 2;
        pure.type = ValueType::i64;
        const auto id = g.add_node(std::move(pure));
        g.nodes[id].inputs = g.add_inputs({control(r0), effect(r0), data(0)});
        expect("pure operation carries an effect edge", g, CEPHYR_MIR_CONTRACT_EFFECT_CHAIN);
    }
    {
        Graph g = good();
        g.successors[0].arguments = g.add_inputs({});
        expect("successor arity", g, CEPHYR_MIR_CONTRACT_SUCCESSOR_ARITY);
    }
    {
        Graph g = good();
        g.successors[0].arguments = g.add_inputs({data(0), data(1)});
        expect("successor arity above", g, CEPHYR_MIR_CONTRACT_SUCCESSOR_ARITY);
    }
    {
        Graph g = good();
        g.successors[0].target = no_block;
        expect("successor target", g, CEPHYR_MIR_CONTRACT_SUCCESSOR_ARITY);
    }
    return failures != 0;
}
"""


def build_model_header(out):
    model = out / "MIR.json"
    header = out / "CephyrMIRModel.hpp"
    subprocess.run(["perl", ACSEM, "--emit", "json", SCHEMA, "-o", model], check=True)
    subprocess.run([sys.executable, GENERATE, model, header], check=True)
    return header


class ContractTests(unittest.TestCase):
    def test_wire_contracts(self):
        with tempfile.TemporaryDirectory(prefix="cephyr-mir-contracts-wire-") as tmp:
            out = Path(tmp)
            source = out / "wire_contracts.c"
            source.write_text(WIRE_HARNESS, encoding="ascii")
            exe = out / "wire_contracts"
            subprocess.run(
                [os.environ.get("CC", "cc"), "-std=c99", "-Wall", "-Wextra", "-Werror",
                 "-pedantic", "-I", CEPHYR / "src", "-I", NATIVE,
                 source, CEPHYR / "src/mir_verify.c", "-o", exe],
                check=True,
            )
            subprocess.run([exe], check=True)

    def test_graph_contracts(self):
        with tempfile.TemporaryDirectory(prefix="cephyr-mir-contracts-graph-") as tmp:
            out = Path(tmp)
            build_model_header(out)
            source = out / "graph_contracts.cpp"
            source.write_text(GRAPH_HARNESS, encoding="ascii")
            wire = out / "mir_verify.o"
            subprocess.run(
                [os.environ.get("CC", "cc"), "-std=c99", "-Wall", "-Wextra", "-Werror",
                 "-pedantic", "-I", CEPHYR / "src", "-I", NATIVE, "-c",
                 CEPHYR / "src/mir_verify.c", "-o", wire],
                check=True,
            )
            exe = out / "graph_contracts"
            subprocess.run(
                [os.environ.get("CXX", "c++"), "-std=c++20", "-Wall", "-Wextra", "-Werror",
                 "-pedantic", "-I", out, "-I", CEPHYR / "src", "-I", CEPHYR / "include",
                 "-I", NATIVE, source, wire, "-o", exe],
                check=True,
            )
            subprocess.run([exe], check=True)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--cephyr", type=Path, help="unused; accepted for ctest parity")
    parser.parse_args()
    unittest.main(argv=[sys.argv[0]])


if __name__ == "__main__":
    main()
