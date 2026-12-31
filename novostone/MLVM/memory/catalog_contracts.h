#ifndef MLVM_MEMORY_CATALOG_CONTRACTS_H
#define MLVM_MEMORY_CATALOG_CONTRACTS_H

/*
 * Focused native contracts for the langsys CFG, memory, analysis and
 * optimization catalog entries. Invoke these operations through
 * mlvm_ilkern_run (ir/compiler.h). Payload and result records are immutable
 * across calls; returned result envelopes must be freed by the caller.
 *
 * Named CFG:
 *   {functions:[{name, entry, params:[name|{name,type}], blocks:[
 *      {name, instructions:[{op,result?,operands?,type?}],
 *       successors:[name], condition?, terminator?}]}]}
 * A single function may be passed instead of a module. Instructions use
 * scalar MLVM values; phi operands use incoming:[{block,value}]. Named CFG
 * transformations reject malformed graphs and never reinterpret numeric
 * canonical scalar IDs as named SSA definitions.
 *
 * memory.layout:
 *   {fields:[{name,size,alignment}|{name,type}], target_abi?:{
 *      types:{NAME:{size,alignment}}, pointer_size, pointer_alignment}}
 *   layout_array: {element:{size,alignment}|TYPE, count, target_abi?}
 *   layout_object: optionally header:{size,alignment}|TYPE and vptr:true.
 * All sizes/offsets are bytes; caller supplies ABI facts. Empty aggregates
 * have alignment 1. Object inheritance and automatic vtables are not inferred.
 *
 * memory.allocator:
 *   {allocation?:{size,alignment,storage?,escapes?,result?,value?,arena?},
 *    target_runtime?:{allocate,deallocate,gc_allocate,arena_allocate,
 *                     size_classes:[positive ascending byte counts]}}
 * Storage is heap (default), stack, arena or gc. Runtime call plans require
 * the matching explicit hook name; stack/arena allocation requires
 * escapes:false. A missing size class is returned as null.
 *
 * memory.borrow_checker, validator.ownership and the explicit-path lifetime
 * operations take {owned?:[name],events:[{op,value,result?}]}. Operations
 * are own/alloc, borrow, borrow_mut, end_borrow, use, write, move, drop,
 * and free. This is a linearized path, not whole-CFG borrow inference.
 * place_drops ends live borrows then drops live owners in reverse acquisition
 * order. extend_lifetime takes {value,through}, an inclusive event index,
 * and moves its explicit drop after that point when needed.
 *
 * memory.gc_barrier and memory.sanitizer, dispatched through mlvm_ilkern_run
 * (not the header-only mlvm_catalog_kernel default executor):
 *   {machine_ir:{phase:"pre_abi",memory_annotations_complete:true,
 *                instructions:[{opcode,memory?:{
 *                  kind:"load"|"store"|"allocate"|"free",address,width?,
 *                  value?,pointer?:bool,atomic?:bool},
 *                  safepoint_roots?:[virtual_register]}]},
 *    gc_policy:{read_mode:"observe",write_mode:"post",hooks:{
 *      read,write,safepoint}},
 *    sanitizer_policy:{hooks:{bounds,lifetime,race}}}
 * Width is mandatory and positive except on free. Addresses and pointer
 * values are virtual register names. Runtime hooks are explicit symbols and
 * are responsible for shadow memory, root handling and collector behavior.
 * Calls use BEKERN's pre-ABI {opcode:"call",target,args} representation.
 * Sanitizer arguments are address, width, and event kind (load=0, store=1,
 * allocate=2, free=3). Atomic operations are excluded from race hooks.
 * Only observing read barriers and post-store write barriers are supported.
 *
 * memory.region: {data:MODULE,scopes?:{FUNCTION:[{name,entry,blocks}]}}.
 * Only an allocation marked region_eligible:true with direct scoped uses
 * is considered; release_actions are an explicit edge plan, not injected
 * runtime calls. Identical single-entry scopes can be coalesced.
 *
 * ir.ssa_builder: reachable named pre-SSA CFG, predecessor-free entry,
 * no existing phi nodes, and values initialized on every incoming path.
 * ir.mem2reg: alloca with slot_type i64/f64/bool, direct typed nonvolatile
 * load/store operands [slot] / [slot,value]; unsupported slots are retained.
 * ir.phi_elimination.resolve_parallel_copy: {copies:[{dst,src,type?}]}.
 * Elimination splits ordinary branch edges and resolves parallel copies;
 * the resulting CFG is intentionally no longer SSA.
 * Scalar aggregate replacement accepts an alloca with field_types and
 * field_addr operands [aggregate,constant_index], with nonescaping typed
 * direct loads and stores. Unsupported aggregates are not rewritten.
 *
 * Points-to/effect/escape analyses use named, explicitly modeled IL; points-to
 * is intraprocedural and field-insensitive, escape propagation is direct-call
 * based, and unknown calls/effects are conservative. Storing a reference adds
 * a capture dependency on its destination container; it is considered to
 * escape if that container escapes. validator initialization
 * computes CFG must-definiteness; dominator-tree validation takes {idom} or
 * {dominators} and compares immediate dominators against the actual CFG.
 *
 * All optimization transformations validate named SSA first. SCCP uses
 * integer/bool constants and executable phi edges. Outlining takes
 * {function,block,new_name?} and extracts an ordinary single-exit block with
 * at most one live-out. Unrolling takes {function,header,factor:2..16} and
 * replicates a single-block loop, retaining each guard and updating exit phis.
 * Unswitching takes {function,header} and specializes a single-block loop
 * with an invariant exit condition. Interchange takes {function,outer,inner}
 * and needs libisl, two perfectly nested rectangular loops with fixed
 * bounds and no live-outs. For every memory operation the caller must set
 * verified_accesses:true and provide a nontrapping, complete ISL union-map
 * footprint { S[i,j] -> STORAGE[...] } in access; the footprint must include
 * every byte touched. Libisl checks that original ordered memory hazards
 * remain ordered after interchange. Unmodeled effects are rejected.
 */

#endif
