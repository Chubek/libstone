require "./ir"
require "./ctrlflow"

module XenuSynth
  module Plugins
    # List scheduling over each basic block.
    #
    # The scheduler builds a dependency DAG for every block from virtual-register
    # accesses (RAW/WAR/WAW) and frame-slot memory accesses. Ready instructions
    # are selected by critical-path priority (longest path to the end of the
    # block), with the original instruction index as the deterministic tie
    # breaker. Terminators stay in their original position at the end of the
    # block.
    module ISched
      extend self

      def schedule(function : MFunction, cfg : CtrlFlow::CFG,
                   options : Hash(String, String) = {} of String => String) : MFunction
        # `cfg` is intentionally not required for scheduling: the dependency
        # graph only needs the instructions in each block. Callers that have no
        # live sets (for example a CFG built from an unanalysed function) work
        # the same way as fully analysed input.

        blocks = [] of MBlock
        cycles = 0_i64
        function.blocks.each do |block|
          instructions = order_block(block)
          cycles += instructions.size
          blocks << MBlock.new(block.label, instructions, block.span)
        end

        estimate = cycles.clamp(0_i64, Int32::MAX.to_i64).to_i32
        MFunction.new(function.name, blocks, function.vregs.dup,
          function.features.dup, function.frame_size, function.result_type,
          estimate)
      end

      # Deterministic topological list order. `successors[i]` lists the nodes
      # that depend on node `i`; `priority[i]` is the critical-path height.
      # Larger priority wins, ties are broken by the smallest node index.
      #
      # This is public so the cycle-detection path can be exercised directly;
      # `schedule` uses it for every block.
      def topological_order(count : Int32, successors : Array(Array(Int32)),
                            priority : Array(Int32)) : Array(Int32)
        return [] of Int32 if count <= 0

        unless successors.size == count && priority.size == count
          raise XenuError.new("E_SCHEDULE", "malformed dependency graph")
        end

        indegree = Array(Int32).new(count, 0)
        successors.each do |targets|
          targets.each do |target|
            unless 0 <= target < count
              raise XenuError.new("E_SCHEDULE",
                "dependency target #{target} is outside the block")
            end
            indegree[target] += 1
          end
        end

        ready = [] of Int32
        count.times { |node| ready << node if indegree[node] == 0 }

        order = [] of Int32
        until ready.empty?
          best = 0
          index = 1
          while index < ready.size
            candidate = ready[index]
            chosen = ready[best]
            if priority[candidate] > priority[chosen] ||
               (priority[candidate] == priority[chosen] && candidate < chosen)
              best = index
            end
            index += 1
          end

          node = ready.delete_at(best)
          order << node
          successors[node].each do |target|
            indegree[target] -= 1
            ready << target if indegree[target] == 0
          end
        end

        unless order.size == count
          raise XenuError.new("E_SCHEDULE", "dependency cycle in basic block")
        end

        order
      end

      private def order_block(block : MBlock) : Array(MInstr)
        instructions = block.instructions
        return [] of MInstr if instructions.empty?

        last_index = instructions.size - 1
        instructions.each_with_index do |instruction, index|
          if instruction.op.terminator? && index != last_index
            raise XenuError.new("E_SCHEDULE",
              "terminator #{instruction.op.mnemonic} in block #{block.label} " \
              "must be the last instruction", instruction.span)
          end
        end

        last = instructions[last_index]
        if last.op.terminator?
          body = instructions[0...last_index]
          scheduled = schedule_body(body)
          scheduled << last
          scheduled
        else
          schedule_body(instructions)
        end
      end

      private def schedule_body(body : Array(MInstr)) : Array(MInstr)
        count = body.size
        return [] of MInstr if count == 0

        successors = Array(Array(Int32)).new(count) { [] of Int32 }
        edge_sets = Array(Set(Int32)).new(count) { Set(Int32).new }

        # Last writer of each vreg id, plus the readers seen since that write.
        last_writer = {} of Int32 => Int32
        readers = {} of Int32 => Array(Int32)

        # Last access to each frame slot. Loads and stores on the same slot are
        # ordered exactly as they appear in the input.
        last_memory = {} of Int32 => Int32

        body.each_with_index do |instruction, index|
          instruction.srcs.each do |src|
            if writer = last_writer[src.id]?
              add_edge(successors, edge_sets, writer, index)
            end
            (readers[src.id] ||= [] of Int32) << index
          end

          if instruction.op.memory?
            if slot = instruction.slot
              if previous = last_memory[slot]?
                add_edge(successors, edge_sets, previous, index)
              end
              last_memory[slot] = index
            end
          end

          if dst = instruction.dst
            if writer = last_writer[dst.id]?
              # WAW: this definition must follow the previous definition.
              add_edge(successors, edge_sets, writer, index)
            end
            if seen = readers[dst.id]?
              # WAR: readers since the previous write must finish first. A
              # read-modify-write instruction is already the current node, so
              # it is not an edge to itself.
              seen.each do |reader|
                add_edge(successors, edge_sets, reader, index) unless reader == index
              end
              seen.clear
            end
            last_writer[dst.id] = index
          end
        end

        heights = Array(Int32).new(count, 1)
        (count - 1).downto(0) do |index|
          best = 0
          successors[index].each do |target|
            target_height = heights[target]
            best = target_height if target_height > best
          end
          heights[index] = best + 1
        end

        order = topological_order(count, successors, heights)
        order.map { |index| body[index] }
      end

      private def add_edge(successors : Array(Array(Int32)),
                           edge_sets : Array(Set(Int32)),
                           from : Int32, to : Int32) : Nil
        return if from == to
        return unless edge_sets[from].add?(to)
        successors[from] << to
      end
    end
  end
end
