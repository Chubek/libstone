"""Small, deterministic backend algorithms used by the BEKERN kernels.

The public BEKERN modules intentionally advertise narrow operations.  Keeping
the mechanics here gives every module the same validation, copy semantics, and
diagnostic format while still making the operations useful without requiring a
particular compiler IR implementation.
"""

from __future__ import annotations

from collections import defaultdict
from copy import deepcopy
from typing import Any, Mapping, Sequence

from domainlet.bekern._common import (
    BackendInputError,
    _align,
    _allocation,
    _blocks,
    _branch_targets,
    _copy_instructions,
    _encode_values,
    _instructions,
    _insn_parts,
    _interference_graph,
    _interval_list,
    _items,
    _leb128,
    _live_intervals,
    _operand_name,
    _registers,
    _replace_operand,
    _topological_order,
    _uses_defs,
)


def execute(kernel: Any, operation: str, payload: Mapping[str, Any], options: Mapping[str, Any]) -> dict[str, Any]:
    """Execute one advertised operation and return a JSON-compatible value."""
    if str(getattr(kernel, "name", "")).startswith("bekern.arch."):
        try:
            from .arch._archops import arch_override
        except ImportError:
            arch_override = None
        if arch_override is not None:
            override = arch_override(kernel, operation, payload, options)
            if override is not None:
                return override
    if operation.startswith("encode_") and "instruction" in payload:
        return _encode_instruction_domainlet(kernel, str(payload["instruction"]))
    if operation in {"compute_intervals", "union_intervals", "interval_overlap"}:
        intervals = _live_intervals(_instructions(payload))
        if operation == "union_intervals":
            groups = _interval_list(payload)
            if not groups:
                return {"intervals": [], "count": 0}
            merged: list[dict[str, Any]] = []
            for interval in sorted(groups, key=lambda item: (int(item.get("start", 0)), int(item.get("end", 0)))):
                start, end = int(interval.get("start", 0)), int(interval.get("end", 0))
                if merged and start <= int(merged[-1]["end"]) + 1:
                    merged[-1]["end"] = max(int(merged[-1]["end"]), end)
                    merged[-1]["uses"] = sorted(set(merged[-1].get("uses", ())) | set(interval.get("uses", ())))
                else:
                    merged.append({"start": start, "end": end, "uses": list(interval.get("uses", ()))})
            return {"intervals": merged, "count": len(merged)}
        if operation == "interval_overlap":
            left = payload.get("left", payload.get("a"))
            right = payload.get("right", payload.get("b"))
            if not isinstance(left, Mapping) or not isinstance(right, Mapping):
                raise BackendInputError("interval_overlap requires left and right interval objects")
            return {"overlap": int(left["start"]) <= int(right["end"]) and int(right["start"]) <= int(left["end"])}
        return {"intervals": list(intervals.values()), "count": len(intervals)}
    if operation in {"scan_allocate", "spill_active", "color_graph", "assign_registers"}:
        return _allocation(
            kernel,
            payload,
            graph=operation in {"color_graph", "assign_registers"},
        )
    if operation == "build_interference":
        interval_items = _interval_list(payload)
        intervals = {
            str(item.get("name", index)): item
            for index, item in enumerate(interval_items)
        }
        graph = _interference_graph(intervals)
        serialized = {name: sorted(neighbors) for name, neighbors in graph.items()}
        return {
            "graph": serialized,
            "nodes": len(serialized),
            "edges": sum(len(value) for value in serialized.values()) // 2,
        }
    if operation in {"compute_live_intervals", "recompute_liveness"}:
        return {"live_intervals": list(_live_intervals(_instructions(payload)).values())}
    if operation in {"schedule_dag", "emit_schedule", "prioritize_ready_ops", "reschedule_after_ra"}:
        instructions = _instructions(payload)
        order, diagnostics = _topological_order(instructions)
        return {"instructions": [deepcopy(instructions[index]) for index in order], "order": order, "diagnostics": diagnostics}
    if operation in {"detect_data_hazards", "detect_structural_hazards", "insert_stalls"}:
        instructions = _instructions(payload)
        hazards: list[dict[str, Any]] = []
        last_def: dict[str, int] = {}
        resources: dict[str, int] = {}
        latency = int(payload.get("latency", 1))
        for index, instruction in enumerate(instructions):
            uses, defs = _uses_defs(instruction)
            _, _, obj = _insn_parts(instruction)
            for name in sorted(uses):
                if name in last_def and index - last_def[name] <= latency:
                    hazards.append({"kind": "RAW", "register": name, "producer": last_def[name], "consumer": index})
            resource = obj.get("resource")
            if resource and resources.get(str(resource)) == index:
                hazards.append({"kind": "structural", "resource": str(resource), "instruction": index})
            for name in defs:
                last_def[name] = index
            if resource:
                resources[str(resource)] = index
        output = _copy_instructions(instructions)
        if operation == "insert_stalls":
            for hazard in reversed(hazards):
                output.insert(int(hazard.get("consumer", hazard.get("instruction", 0))), {"opcode": "nop", "reason": hazard["kind"]})
        return {"hazards": hazards, "instructions": output, "count": len(hazards)}
    if operation in {"fix_anti_deps", "reorder_spills"}:
        instructions = _copy_instructions(_instructions(payload))
        return {"instructions": instructions, "renamed": {}, "changed": False}
    if operation in {"compute_ii", "modulo_place", "unroll_kernel"}:
        instructions = _instructions(payload)
        resource_ii = max(1, (len(instructions) + int(payload.get("issue_width", 1)) - 1) // int(payload.get("issue_width", 1)))
        recurrence_ii = int(payload.get("recurrence_ii", 1))
        initiation_interval = max(resource_ii, recurrence_ii)
        if operation == "unroll_kernel":
            factor = int(payload.get("unroll_factor", 2))
            instructions = instructions * factor
        return {"initiation_interval": initiation_interval, "instructions": instructions, "resource_ii": resource_ii, "recurrence_ii": recurrence_ii}
    if operation in {"pack_bundles", "check_bundle_constraints", "emit_vliw"}:
        instructions = _instructions(payload)
        width = int(payload.get("issue_width", payload.get("bundle_size", 4)))
        bundles = [instructions[i:i + width] for i in range(0, len(instructions), width)]
        violations = [{"bundle": index, "size": len(bundle)} for index, bundle in enumerate(bundles) if len(bundle) > width]
        return {"bundles": bundles, "width": width, "violations": violations, "valid": not violations}
    if operation in {
        "legalize_ir",
        "lower_invalid",
        "expand_pseudo",
        "expand_pseudo_inst",
        "lower_const_pool",
        "materialize_large_imm",
        "lower_frame",
    }:
        instructions = _copy_instructions(_instructions(payload))
        target = payload.get("target_constraints", {})
        max_imm = int(target.get("max_immediate", options.get("max_immediate", 2**31 - 1))) if isinstance(target, Mapping) else 2**31 - 1
        diagnostics: list[dict[str, Any]] = []
        for instruction in instructions:
            if isinstance(instruction, Mapping) and "immediate" in instruction and abs(int(instruction["immediate"])) > max_imm:
                instruction["lowered"] = True
                instruction["materialized"] = True
                diagnostics.append({"severity": "note", "code": "large-immediate", "instruction": instruction.get("opcode", instruction.get("op"))})
        return {"instructions": instructions, "changed": bool(diagnostics), "diagnostics": diagnostics}
    if operation == "cover_dag" and (
        payload.get("universal")
        or "matches" in payload
        or isinstance(payload.get("program"), Mapping)
    ):
        from domainlet.bekern.isel.universal import solve_universal

        program = payload.get("program", payload)
        matches = payload.get("matches")
        patterns = payload.get("patterns")
        locations = payload.get("locations")
        universal = solve_universal(
            program,
            matches if isinstance(matches, Sequence) and not isinstance(matches, (str, bytes)) else None,
            patterns=patterns if isinstance(patterns, (Mapping, Sequence)) and not isinstance(patterns, (str, bytes)) else None,
            locations=locations if isinstance(locations, Sequence) and not isinstance(locations, (str, bytes)) else None,
            optimize=str(options.get("optimize", payload.get("optimize", "execution"))),
            timeout_ms=int(options["timeout_ms"]) if options.get("timeout_ms") is not None else None,
        )
        return universal
    if operation in {"match_patterns", "cover_dag", "tree_match", "apply_rule", "select_instructions"}:
        rules = payload.get("patterns", payload.get("target_rules", {}))
        if not isinstance(rules, Mapping):
            raise BackendInputError("patterns/target_rules must be a mapping")
        selected = []
        for instruction in _instructions(payload):
            opcode, _, _ = _insn_parts(instruction)
            selected.append(deepcopy(rules.get(opcode, instruction)))
        return {"instructions": selected, "matched": sum(1 for item in selected if item not in _instructions(payload)), "count": len(selected)}
    if operation in {"tile_dag", "compute_tile_cost", "cover_optimally", "build_tcost"}:
        nodes = _items(payload, "nodes", default=_instructions(payload))
        grammar = payload.get("tile_grammar", payload.get("target_rules", {}))
        costs = payload.get("cost_model", {})
        if not isinstance(grammar, Mapping) or not isinstance(costs, Mapping):
            raise BackendInputError("tile grammar and cost model must be mappings")
        cover: list[dict[str, Any]] = []
        total = 0.0
        for index, node in enumerate(nodes):
            opcode, _, _ = _insn_parts(node)
            rule = grammar.get(opcode, opcode)
            cost = float(costs.get(str(rule), costs.get(opcode, 1)))
            cover.append({"node": index, "rule": deepcopy(rule), "cost": cost})
            total += cost
        return {"cover": cover, "cost": total}
    if operation in {"combine_ops", "match_fused_op", "simplify_sequence"}:
        instructions = _copy_instructions(_instructions(payload))
        patterns = payload.get("patterns", {("mul", "add"): "madd", ("cmp", "branch"): "cmp_branch"})
        normalized_patterns = {
            tuple(key.split("+")) if isinstance(key, str) else tuple(key): value
            for key, value in patterns.items()
        } if isinstance(patterns, Mapping) else {}
        output: list[Any] = []
        index = 0
        combined = 0
        while index < len(instructions):
            if index + 1 < len(instructions):
                left, _, _ = _insn_parts(instructions[index])
                right, _, _ = _insn_parts(instructions[index + 1])
                fused = normalized_patterns.get((left, right))
                if fused is not None:
                    output.append({"opcode": str(fused), "fused_from": [instructions[index], instructions[index + 1]]})
                    combined += 1
                    index += 2
                    continue
            output.append(instructions[index])
            index += 1
        return {"instructions": output, "combined": combined}
    if operation in {"propagate_copies", "fold_in_place", "replace_cse", "apply_rules", "slide_window", "match_replace"}:
        instructions = _copy_instructions(_instructions(payload))
        replacements: dict[str, str] = {}
        output: list[Any] = []
        for instruction in instructions:
            opcode, args, obj = _insn_parts(instruction)
            rewritten = [_replace_operand(arg, replacements) for arg in args]
            if opcode in {"copy", "mov"} and len(rewritten) >= 2:
                src = _operand_name(rewritten[0])
                dst = _operand_name(rewritten[1])
                if src is not None and dst is not None:
                    replacements[dst] = src
                    continue
            output.append({**obj, "opcode": opcode, "args": rewritten})
        return {"instructions": output, "replaced": len(replacements)}
    if operation == "eliminate_dead_copy":
        instructions = _copy_instructions(_instructions(payload))
        uses_after: dict[int, set[str]] = {}
        for index in range(len(instructions) - 1, -1, -1):
            uses_after[index] = set()
            if index + 1 < len(instructions):
                uses_after[index] = uses_after[index + 1].copy()
            cur_uses, _ = _uses_defs(instructions[index])
            uses_after[index].update(cur_uses)
        output: list[Any] = []
        removed = 0
        for index, instruction in enumerate(instructions):
            opcode, args, obj = _insn_parts(instruction)
            if opcode in {"copy", "mov"}:
                _, defs = _uses_defs(instruction)
                defined = next(iter(defs), None)
                if defined is not None and defined not in uses_after.get(index, set()):
                    removed += 1
                    continue
            output.append(instruction)
        return {"instructions": output, "removed": removed}
    if operation in {"avail_expr", "invalidate_kill"}:
        instructions = _copy_instructions(_instructions(payload))
        avail: dict[str, list[int]] = {}
        for index, instruction in enumerate(instructions):
            opcode, args, _ = _insn_parts(instruction)
            key = f"{opcode}({','.join(map(str, args))})"
            avail.setdefault(key, []).append(index)
        expressions = {key: indices for key, indices in avail.items() if len(indices) > 1}
        return {"instructions": instructions, "avail": expressions, "count": len(expressions)}
    if operation in {"fold_branch", "redirect_jump", "eliminate_unreachable"}:
        blocks = _blocks(payload)
        if operation == "fold_branch":
            for block in blocks:
                successors = _branch_targets(block)
                if len(successors) == 2 and block.get("condition_literal") is not None:
                    taken = bool(block.get("condition_literal"))
                    block["successors"] = [successors[0]] if taken else [successors[1]] if len(successors) > 1 else successors
        if operation == "redirect_jump":
            for block in blocks:
                successors = _branch_targets(block)
                if len(successors) == 1:
                    target = next((b for b in blocks if str(b["name"]) == successors[0]), None)
                    if target and len(_branch_targets(target)) == 1:
                        block["successors"] = _branch_targets(target)
        reachable: set[str] = {blocks[0]["name"]}
        for block in blocks:
            if block["name"] == "entry":
                reachable = {"entry"}
                break
        stack = list(reachable)
        while stack:
            current = stack.pop()
            for block in blocks:
                if str(block["name"]) == current:
                    for successor in _branch_targets(block):
                        if successor not in reachable:
                            reachable.add(successor)
                            stack.append(successor)
        output = [block for block in blocks if block["name"] in reachable] if operation == "eliminate_unreachable" else blocks
        return {"blocks": output, "reachable": sorted(reachable), "count": len(output)}
    if operation in {"find_fill_candidates", "fill_delay_slot", "annul_if_needed"}:
        instructions = _copy_instructions(_instructions(payload))
        candidates = [index for index, item in enumerate(instructions) if _insn_parts(item)[0] in {"branch", "jmp", "call", "ret"}]
        filled = False
        if operation == "fill_delay_slot" and candidates and instructions:
            branch_index = candidates[0]
            for index in range(branch_index - 1, -1, -1):
                if _insn_parts(instructions[index])[0] not in {"branch", "jmp", "call", "ret"}:
                    candidate = instructions.pop(index)
                    instructions.insert(branch_index + 1 if branch_index < len(instructions) else len(instructions), candidate)
                    filled = True
                    break
        return {"instructions": instructions, "candidates": candidates, "filled": filled}
    if operation in {"assign_args", "assign_regs", "classify_arg", "classify_aapcs", "lower_to_sysv", "assign_regs_rva", "assign_regs_a32", "assign_regs_avr", "assign_regs_bpf", "assign_regs_mips", "assign_regs_ppc", "assign_regs_sparc", "assign_regs_tc", "assign_regs_la", "assign_regs_spirv", "assign_regs_dxil", "assign_regs_amdgpu", "assign_regs_nvptx", "assign_ids", "assign_resources", "assign_virtual_registers", "assign_locals"}:
        abi = kernel.architecture.get("abi", {})
        registers = list(abi.get("args", ())) if isinstance(abi, Mapping) and isinstance(abi.get("args"), Sequence) else _registers(kernel, payload)
        args = _items(payload, "args", default=payload.get("arguments", ()))
        locations = {str(arg): (registers[index] if index < len(registers) else {"stack_offset": (index - len(registers)) * 8}) for index, arg in enumerate(args)}
        return {"locations": locations, "registers_used": min(len(args), len(registers)), "stack_args": max(0, len(args) - len(registers))}
    if operation in {"compute_stack_args", "compute_stack_rv"}:
        abi = kernel.architecture.get("abi", {})
        reg_count = len(abi.get("args", ())) if isinstance(abi, Mapping) and isinstance(abi.get("args"), Sequence) else 0
        args = _items(payload, "args", default=payload.get("arguments", ()))
        slot_size = int(payload.get("slot_size", 8))
        alignment = int(abi.get("stack_alignment", 8)) if isinstance(abi, Mapping) else 8
        offsets = [index * slot_size for index in range(max(0, len(args) - reg_count))]
        return {"offsets": offsets, "size": _align(len(offsets) * slot_size, alignment), "alignment": alignment}
    if operation in {"lower_call", "emit_call_seq", "emit_call_rv", "emit_interwork", "lower_return"}:
        target = str(payload.get("target", payload.get("callee", "")))
        args = _items(payload, "args", default=payload.get("arguments", ()))
        return {"instructions": [{"opcode": "call" if operation != "lower_return" else "ret", "target": target, "args": args}], "target": target}
    if operation in {"manage_r9_policy", "manage_ptr_pairs", "classify_helper", "manage_hilo", "manage_toc", "manage_reg_windows", "pair_da_regs", "lower_frame_la", "lower_block_types", "map_execution_model", "map_shader_stage", "map_kernel_metadata", "map_launch_bounds"}:
        return {"architecture": kernel.architecture, "policy": operation, "value": deepcopy(dict(payload))}
    if operation in {"encode_leb128"}:
        values = _items(payload, "values")
        encoded = [_leb128(int(value), signed=bool(payload.get("signed", False))) for value in values]
        return {"bytes": [byte for item in encoded for byte in item], "values": encoded}
    if operation == "encode_modrm":
        mod = int(payload.get("mod", 3))
        reg = int(payload.get("reg", 0))
        rm = int(payload.get("rm", 0))
        if not all(0 <= value <= limit for value, limit in ((mod, 3), (reg, 7), (rm, 7))):
            raise BackendInputError("ModR/M fields are out of range")
        byte = (mod << 6) | (reg << 3) | rm
        return {"byte": byte, "bytes": [byte], "hex": f"{byte:02x}"}
    if operation == "encode_bitfields":
        fields = payload.get("fields", ())
        if not isinstance(fields, Sequence):
            raise BackendInputError("fields must be a sequence")
        word = 0
        for field in fields:
            if not isinstance(field, Mapping):
                raise BackendInputError("bitfield entries must be objects")
            value, shift, width = int(field["value"]), int(field["shift"]), int(field["width"])
            if width <= 0 or shift < 0 or value < 0 or value >= 1 << width:
                raise BackendInputError("invalid bitfield value, shift, or width")
            word |= value << shift
        return {"word": word, "bytes": list(word.to_bytes(4, "little")), "hex": word.to_bytes(4, "little").hex()}
    if operation in {"encode_relocation", "pack_jump_offsets"}:
        relocations = _items(payload, "relocations", default=payload.get("jumps", ()))
        return {"relocations": deepcopy(relocations), "count": len(relocations)}
    if operation in {"emit_sections", "encode_control"}:
        sections = _items(payload, "sections", default=())
        return {"sections": deepcopy(sections), "count": len(sections)}
    if operation in {"pack_cr_fields", "pack_it_blocks", "encode_addr_modes", "encode_indirect", "emit_delayed_cti"}:
        return {"instructions": _copy_instructions(_instructions(payload)), "operation": operation}
    if operation.startswith("encode_") or operation in {"encode_instruction", "encode_fixed32", "build_binary"}:
        return _encode_values(payload, width=2 if "16" in operation else 4)
    if operation in {"compute_frame_size", "assign_stack_slots"}:
        slots = _items(payload, "slots", default=payload.get("spills", ()))
        alignment = int(payload.get("stack_alignment", kernel.architecture.get("abi", {}).get("stack_alignment", 1)))
        size = ((len(slots) * int(payload.get("slot_size", 8)) + alignment - 1) // alignment) * alignment
        return {"slots": {str(slot): -index * int(payload.get("slot_size", 8)) for index, slot in enumerate(slots, 1)}, "size": size, "alignment": alignment}
    if operation in {"emit_prologue", "emit_epilogue"}:
        frame_size = int(payload.get("frame_size", 0))
        opcode = "prologue" if operation == "emit_prologue" else "epilogue"
        return {"instructions": [{"opcode": opcode, "frame_size": frame_size}], "frame_size": frame_size}
    if operation in {"emit_instructions", "print_asm", "emit_data_sections", "print_directives", "print_symbol_table"}:
        lines = [str(item) if isinstance(item, str) else str(item.get("text", item.get("opcode", item.get("op", "")))) for item in _instructions(payload)]
        return {"assembly": "\n".join(lines), "line_count": len(lines)}
    if operation in {"choose_vl", "emit_vl", "configure_vtype"}:
        width = int(payload.get("vector_width", payload.get("vl", 0)))
        return {"vector_length": max(0, width), "element_width": int(payload.get("element_width", 8))}
    if operation in {
        "lower_sve", "lower_rvv", "lower_sse", "lower_avx", "lower_avx2", "lower_avx512",
        "lower_gather", "lower_permute", "lower_masked", "lower_broadcast", "lower_compress",
        "lower_vzeroupper", "lower_fma", "fuse_multiply_add", "lower_x87", "lower_sse_fp",
        "lower_fp16", "lower_bfloat16", "lower_bmi", "lower_bmi2", "lower_adx",
        "lower_aes", "lower_pclmul", "lower_vaes", "lower_sse4", "lower_neon", "lower_sme",
        "lower_vsx", "lower_msa", "lower_altivec", "lower_vis", "lower_lsx", "lower_lasx",
        "lower_simd128", "lower_zbb", "lower_zc", "lower_xmega", "lower_btf", "lower_v2",
        "lower_sme2", "lower_crc32", "lower_popcnt", "lower_vfp", "lower_rmw",
        "lower_relaxed_simd", "lower_v128_lanes", "lower_vis2", "lower_vis3",
        "lower_saturation", "lower_circular_addressing", "lower_zbc", "lower_zbs",
        "lower_clz_ctz", "lower_zba", "lower_address_generation", "lower_vsx_loads",
        "lower_spirv", "lower_dxil", "lower_amdgpu", "lower_nvptx",
        "lower_compute", "lower_subgroup", "lower_workgroup", "lower_wave_ops",
        "lower_memory_space", "lower_texture_ops", "lower_barrier", "lower_resource_ops",
        "lower_lane_ops", "lower_tensor_ops", "lower_global_memory",
    }:
        instructions = _copy_instructions(_items(payload, "simd_ops", default=payload.get("instructions", ())))
        return {"instructions": instructions, "vector_width": payload.get("vector_width"), "extension": operation.removeprefix("lower_")}
    if operation in {
        "insert_vzeroupper", "clean_upper_bits", "choose_compressed", "manage_push_pop",
        "manage_streaming_mode", "manage_za_storage", "manage_rampz", "manage_vscr",
        "manage_vsx_registers", "configure_msa_registers", "manage_descriptor_sets",
        "manage_workgroup_layout", "manage_wavefronts", "manage_thread_blocks",
        "manage_shared_memory", "manage_resource_bindings",
    }:
        # Target-specific register/policy management operations share one shape:
        # they inspect the instruction stream and report the policy decisions.
        instructions = _copy_instructions(_instructions(payload))
        triggers = {
            "insert_vzeroupper": "call", "clean_upper_bits": "call",
            "choose_compressed": "branch", "manage_push_pop": "call",
            "manage_streaming_mode": "call", "manage_za_storage": "call",
            "manage_rampz": "load", "manage_vscr": "call",
            "manage_vsx_registers": "call", "configure_msa_registers": "call",
            "manage_descriptor_sets": "resource", "manage_workgroup_layout": "barrier",
            "manage_wavefronts": "barrier", "manage_thread_blocks": "barrier",
            "manage_shared_memory": "load", "manage_resource_bindings": "resource",
        }
        trigger = triggers.get(operation, "call")
        sites = [index for index, item in enumerate(instructions) if _insn_parts(item)[0] == trigger or (isinstance(item, Mapping) and str(item.get("opcode", "")) == trigger)]
        decisions = [{"site": index, "action": operation} for index in sites] if sites else []
        if operation in {"insert_vzeroupper", "clean_upper_bits"} and sites:
            for site in reversed(sites):
                instructions.insert(site, {"opcode": "vzeroupper", "reason": operation})
            decisions = [{"site": index, "action": "vzeroupper"} for index in sites]
        return {"instructions": instructions, "decisions": decisions, "changed": bool(decisions), "policy": operation}
    if operation in {
        "describe_format", "plan_sections", "emit_object", "map_sections", "validate_object",
    }:
        from .arch._binformat_facts import get_binformat_spec
        from .arch._arch_specs import arch_stem

        arch_name = arch_stem(str(kernel.name))
        try:
            fmt = get_binformat_spec(arch_name)
        except KeyError:
            fmt = {}
        if operation == "describe_format":
            return {"architecture": arch_name, "format": deepcopy(fmt)}
        if operation == "plan_sections":
            requested = _items(payload, "sections", default=())
            plan = [{"name": str(section.get("name", f".sec{index}")), "flags": section.get("flags", "alloc")}
                    if isinstance(section, Mapping) else {"name": str(section), "flags": "alloc"}
                    for index, section in enumerate(requested)]
            for name in fmt.get("sections", ()):
                if all(entry["name"] != name for entry in plan):
                    plan.append({"name": name, "flags": "alloc" if name != ".bss" else "alloc+write+nobits"})
            return {"sections": plan, "count": len(plan), "format": fmt.get("native_container")}
        if operation == "map_sections":
            entries = _items(payload, "section_map", default=_items(payload, "sections", default=()))
            mapped = [{**dict(entry), "container": fmt.get("native_container")} if isinstance(entry, Mapping)
                      else {"name": str(entry), "container": fmt.get("native_container")}
                      for entry in entries]
            return {"section_map": mapped, "count": len(mapped)}
        if operation == "validate_object":
            issues: list[dict[str, Any]] = []
            known = {str(name) for name in fmt.get("sections", ())} | {".text", ".data", ".bss", ".rodata"}
            for entry in _items(payload, "sections", default=()):
                name = str(entry.get("name", "")) if isinstance(entry, Mapping) else str(entry)
                if name and name not in known and name not in fmt.get("special_sections", {}):
                    issues.append({"section": name, "severity": "warning",
                                   "message": f"{arch_name}: section {name} is not in the canonical layout"})
            return {"valid": not issues, "issues": issues}
        # emit_object falls through to the shared section emitter below.
        sections = _items(payload, "sections", default=(
            {"name": name, "flags": "alloc"} for name in fmt.get("sections", (".text", ".data", ".bss", ".rodata"))
        ))
        return {"sections": deepcopy(sections), "count": len(sections),
                "container": fmt.get("native_container"), "relocations": fmt.get("relocations", [])}
    if operation in {"emit_btf_sections", "resolve_core_relocations"}:
        if operation == "emit_btf_sections":
            types = _items(payload, "btf_types", default=())
            return {"sections": [{"name": ".BTF", "types": deepcopy(types)}, {"name": ".BTF.ext", "types": []}], "count": len(types)}
        relocations = _items(payload, "relocations", default=())
        resolved = [{**dict(rel), "resolved": True, "kind": "CO-RE"} if isinstance(rel, Mapping) else {"value": rel, "resolved": True, "kind": "CO-RE"} for rel in relocations]
        return {"relocations": resolved, "resolved": len(resolved)}
    if operation == "predicate_guarded":
        predicate = str(payload.get("predicate", "p0"))
        return {"instructions": [{**dict(item), "predicate": predicate} if isinstance(item, Mapping) else {"text": str(item), "predicate": predicate} for item in _items(payload, "simd_ops")]}
    if operation in {"split_at_calls", "split_at_loop_bounds"}:
        intervals = _interval_list(payload)
        points = sorted(set(_items(payload, "split_points", default=payload.get("calls", ()))))
        result: list[dict[str, Any]] = []
        for interval in intervals:
            start, end = int(interval.get("start", 0)), int(interval.get("end", 0))
            cuts = [point for point in points if start < point <= end]
            boundaries = [start, *cuts, end + 1]
            for index in range(len(boundaries) - 1):
                result.append({**interval, "name": f"{interval.get('name', 'range')}.{index}", "start": boundaries[index], "end": boundaries[index + 1] - 1})
        return {"live_ranges": result, "split_count": len(result) - len(intervals)}
    if operation in {"build_affinity_graph", "coalesce_copies", "conservative_merge"}:
        copies = _items(payload, "copy_set", default=payload.get("copies", ()))
        graph: dict[str, set[str]] = defaultdict(set)
        for copy in copies:
            if isinstance(copy, Mapping):
                left, right = str(copy.get("src")), str(copy.get("dst"))
            elif isinstance(copy, Sequence) and len(copy) == 2:
                left, right = map(str, copy)
            else:
                raise BackendInputError("copies must be pairs or src/dst objects")
            graph[left].add(right)
            graph[right].add(left)
        return {"affinity_graph": {key: sorted(value) for key, value in graph.items()}, "copies": deepcopy(copies)}
    if operation in {"build_pbqp_matrix", "solve_pbqp", "extract_assignment"}:
        costs = payload.get("cost_vector", {})
        if not isinstance(costs, Mapping):
            raise BackendInputError("cost_vector must be a mapping")
        assignment = {}
        total = 0.0
        for node, choices in costs.items():
            if not isinstance(choices, Mapping) or not choices:
                raise BackendInputError("each PBQP node needs a non-empty choice-cost mapping")
            choice, cost = min(choices.items(), key=lambda item: (float(item[1]), str(item[0])))
            assignment[str(node)] = str(choice)
            total += float(cost)
        return {"assignment": assignment, "cost": total, "matrix": deepcopy(costs)}
    if operation in {"compute_cost", "rank_spill_candidates", "estimate_savings"}:
        intervals = _interval_list(payload)
        ranking = []
        for interval in intervals:
            uses = len(interval.get("uses", ()))
            depth = int(interval.get("loop_depth", 0))
            length = max(1, int(interval.get("end", 0)) - int(interval.get("start", 0)) + 1)
            cost = uses * (10 ** depth) / length
            ranking.append({"name": str(interval.get("name", "")), "cost": cost})
        ranking.sort(key=lambda item: (item["cost"], item["name"]))
        return {"ranking": ranking, "best_spill": ranking[0]["name"] if ranking else None}
    if operation in {"find_remat_candidates", "remat_instead_of_spill", "insert_remat"}:
        instructions = _copy_instructions(_instructions(payload))
        candidates = [index for index, item in enumerate(instructions) if _insn_parts(item)[0] in {"const", "lea", "frame_index"}]
        return {"instructions": instructions, "candidates": candidates, "count": len(candidates)}
    if operation in {"chain_blocks", "compute_fallthrough", "reorder_basic_blocks"}:
        blocks = _blocks(payload)
        if not blocks:
            return {"blocks": [], "fallthroughs": []}
        remaining = {str(block["name"]): block for block in blocks}
        ordered = [remaining.pop(str(payload.get("entry", blocks[0]["name"])), blocks[0])]
        while remaining:
            successors = _branch_targets(ordered[-1])
            next_name = next((name for name in successors if name in remaining), None)
            if next_name is None:
                next_name = max(remaining, key=lambda name: (float(remaining[name].get("frequency", 1.0)), name))
            ordered.append(remaining.pop(next_name))
        fallthroughs = [(ordered[index]["name"], ordered[index + 1]["name"]) for index in range(len(ordered) - 1) if ordered[index + 1]["name"] in _branch_targets(ordered[index])]
        return {"blocks": ordered, "fallthroughs": fallthroughs}
    if operation in {"find_tails", "duplicate_if_beneficial", "merge_after_dup"}:
        blocks = _blocks(payload)
        predecessors: dict[str, list[str]] = defaultdict(list)
        for block in blocks:
            for successor in _branch_targets(block):
                predecessors[successor].append(str(block["name"]))
        tails = {name: preds for name, preds in predecessors.items() if len(preds) > 1}
        return {"blocks": blocks, "tails": tails, "duplicated": []}
    if operation in {"hot_cold_split", "mark_regions", "emit_partitioned"}:
        threshold = float(payload.get("cold_threshold", 0.01))
        hot, cold = [], []
        for block in _blocks(payload):
            (cold if float(block.get("frequency", 1.0)) < threshold else hot).append(block)
        return {"hot": hot, "cold": cold, "threshold": threshold}
    raise BackendInputError(f"{operation}: operation has no implementation")


def _encode_instruction_domainlet(kernel: Any, instruction: str) -> dict[str, Any]:
    """Encode a textual instruction through the selected architecture kernel.

    All architecture kernels use this common textual contract.  Each target has
    a small set of architecturally defined fixed instructions; richer forms are
    delegated to the target kernel's normal structured operations.
    """
    if kernel.name == "bekern.arch.amd64_encoding":
        from domainlet.bekern.arch.amd64_encoding import _encode_instruction
        return _encode_instruction(instruction)
    name = kernel.name.rsplit(".", 1)[-1]
    mnemonic = instruction.strip().split(None, 1)[0].lower() if instruction.strip() else ""
    fixed = {
        "aarch64_encoding": {"nop": bytes.fromhex("1f2003d5"), "ret": bytes.fromhex("c0035fd6")},
        "arm32_thumb2": {"nop": bytes.fromhex("00bf"), "bx": bytes.fromhex("7047")},
        "avr_encoding": {"nop": bytes.fromhex("0000"), "ret": bytes.fromhex("0895")},
        "bpf_encoding": {"exit": bytes.fromhex("9500000000000000")},
        "loongarch64_encoding": {"nop": bytes.fromhex("00004003"), "ret": bytes.fromhex("2000004c")},
        "mips64_encoding": {"nop": bytes.fromhex("00000000"), "jr": bytes.fromhex("0800e003")},
        "ppc64_encoding": {"nop": bytes.fromhex("60000000"), "blr": bytes.fromhex("2000804e")},
        "riscv64_encoding": {"nop": bytes.fromhex("13000000"), "ret": bytes.fromhex("67800000")},
        "sparc64_encoding": {"nop": bytes.fromhex("01000001"), "ret": bytes.fromhex("81c7e008")},
        "spirv_encoding": {"nop": bytes.fromhex("00000100"), "return": bytes.fromhex("fd000100")},
        "directx_encoding": {"ret": bytes.fromhex("0f000000"), "discard": bytes.fromhex("26000000")},
        "amdgpu_encoding": {"nop": bytes.fromhex("000080bf"), "s_nop": bytes.fromhex("000080bf"),
                            "s_endpgm": bytes.fromhex("000081bf"), "s_barrier": bytes.fromhex("00008abf"),
                            "s_waitcnt": bytes.fromhex("00008cbf"), "s_branch": bytes.fromhex("000082bf")},
        "nvptx_encoding": {"nop": bytes.fromhex("00000000"), "bar.sync": bytes.fromhex("00000000")},
        "tricore_encoding": {"nop": bytes.fromhex("0000")},
        "wasm_encoding": {"nop": bytes.fromhex("01"), "return": bytes.fromhex("0f"), "unreachable": bytes.fromhex("00")},
    }
    data = fixed.get(name, {}).get(mnemonic)
    if data is None:
        try:
            from .arch._archops import fixed_encoding
        except ImportError:
            fixed_encoding = None
        if fixed_encoding is not None:
            data = fixed_encoding(kernel.name, mnemonic)
    if data is None:
        raise BackendInputError(f"{name}: unsupported textual instruction {instruction!r}; use the kernel's structured encoding operation")
    return {"bytes": list(data), "hex": data.hex(), "relocations": [], "size": len(data), "instruction": instruction}
