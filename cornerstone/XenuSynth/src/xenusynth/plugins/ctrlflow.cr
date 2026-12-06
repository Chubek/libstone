module XenuSynth
  module Plugins
    # Control-flow analysis over the MiniRISC machine IR. This pass builds the
    # basic-block graph, validates its shape, and exposes the derived analyses
    # that scheduling and register allocation depend on.
    #
    # The graph is built eagerly; dominance, loops, and liveness are computed
    # lazily on first use and memoised. All public analysis results use labels
    # (and numeric vreg ids) so they remain stable across pass invocations.
    module CtrlFlow
      record Edge, from : String, to : String do
        def to_s(io : IO) : Nil
          io << @from << " -> " << @to
        end
      end

      class Loop
        getter header : String
        getter blocks : Set(String)
        getter back_edges : Array(Edge)

        def initialize(@header : String, @blocks : Set(String) = Set(String).new,
                       @back_edges : Array(Edge) = [] of Edge)
        end
      end

      class CFG
        getter function : MFunction
        getter successors : Hash(String, Array(String))
        getter predecessors : Hash(String, Array(String))
        getter reachable : Set(String)

        @dominators_cache : Hash(String, Set(String))?
        @idoms_cache : Hash(String, String)?
        @loops_cache : Array(Loop)?
        @live_in_cache : Hash(String, Set(Int32))?
        @live_out_cache : Hash(String, Set(Int32))?

        def initialize(@function : MFunction)
          @successors = {} of String => Array(String)
          @predecessors = {} of String => Array(String)
          @reachable = Set(String).new
          build_graph
        end

        def entry : String?
          @function.entry.try(&.label)
        end

        # Dominator sets over reachable blocks. The entry dominates only
        # itself; every other reachable block starts with the full reachable
        # set and is narrowed to the intersection of its predecessors.
        def dominators : Hash(String, Set(String))
          @dominators_cache ||= compute_dominators
        end

        # Immediate dominators for reachable, non-entry blocks. The entry has
        # no immediate dominator and is intentionally absent from the hash.
        def immediate_dominators : Hash(String, String)
          @idoms_cache ||= compute_immediate_dominators
        end

        # Natural loops, one per header, ordered by header label. A back edge
        # n -> h contributes h plus every block that can reach n without
        # passing through h.
        def loops : Array(Loop)
          @loops_cache ||= compute_loops
        end

        def live_in : Hash(String, Set(Int32))
          ensure_liveness
          @live_in_cache.not_nil!
        end

        def live_out : Hash(String, Set(Int32))
          ensure_liveness
          @live_out_cache.not_nil!
        end

        # Deterministic textual rendering used by `lower --stage=cfg`.
        def to_text : String
          String.build do |io|
            io << "# cfg 1\n"
            io << "function " << @function.name << '\n'
            io << "entry " << (entry || "-") << '\n'
            io << "blocks " << block_labels.size << '\n'

            io << "reachable\n"
            if @reachable.empty?
              io << "  none\n"
            else
              io << "  " << sorted_reachable.join(' ') << '\n'
            end

            io << "successors\n"
            block_labels.each do |label|
              io << "  " << label << " -> " << join_labels(sorted_successors(label)) << '\n'
            end

            io << "predecessors\n"
            block_labels.each do |label|
              io << "  " << label << " -> " << join_labels(sorted_predecessors(label)) << '\n'
            end

            io << "dominators\n"
            if dominators.empty?
              io << "  none\n"
            else
              dominators.keys.sort.each do |label|
                io << "  " << label << " -> " << join_labels(dominators[label].to_a.sort) << '\n'
              end
            end

            io << "idoms\n"
            if immediate_dominators.empty?
              io << "  none\n"
            else
              immediate_dominators.keys.sort.each do |label|
                io << "  " << label << " -> " << immediate_dominators[label] << '\n'
              end
            end

            io << "loops\n"
            if loops.empty?
              io << "  none\n"
            else
              loops.each do |natural_loop|
                io << "  loop header=" << natural_loop.header
                io << " blocks=" << join_labels(natural_loop.blocks.to_a.sort)
                io << " back-edges="
                if natural_loop.back_edges.empty?
                  io << "none"
                else
                  io << natural_loop.back_edges.sort_by { |edge| {edge.from, edge.to} }.map(&.to_s).join(", ")
                end
                io << '\n'
              end
            end

            io << "liveness\n"
            if live_in.empty?
              io << "  none\n"
            else
              live_in.keys.sort.each do |label|
                io << "  " << label
                io << " live-in: " << join_ids(live_in[label])
                io << " live-out: " << join_ids(live_out[label]) << '\n'
              end
            end
          end
        end

        # Deterministic Graphviz rendering. Derived facts (successors,
        # predecessors, idoms, loops, liveness) are embedded in node labels;
        # back edges are drawn dashed.
        def to_dot : String
          back_edges = Set(Edge).new
          loops.each { |natural_loop| natural_loop.back_edges.each { |edge| back_edges << edge } }

          String.build do |io|
            io << "digraph " << dot_quote(@function.name) << " {\n"
            io << "  rankdir=TB;\n"
            io << "  node [shape=box, fontname=\"monospace\"];\n"

            block_labels.each do |label|
              lines = [label]
              lines << "entry" if label == entry

              succ = sorted_successors(label)
              pred = sorted_predecessors(label)
              lines << "succ: #{join_labels(succ)}"
              lines << "pred: #{join_labels(pred)}"
              lines << "idom: #{immediate_dominators[label]? || "-"}"

              natural_loops = loops.select { |natural_loop| natural_loop.blocks.includes?(label) }
              unless natural_loops.empty?
                lines << "loops: #{natural_loops.map(&.header).sort.join(' ')}"
              end

              if @reachable.includes?(label)
                lines << "live-in: #{join_ids(live_in[label])}"
                lines << "live-out: #{join_ids(live_out[label])}"
              end

              io << "  " << dot_quote(label)
              io << " [label=" << dot_quote(lines.join("\n")) << "];\n"
            end

            block_labels.each do |from|
              sorted_successors(from).each do |to|
                io << "  " << dot_quote(from) << " -> " << dot_quote(to)
                if back_edges.includes?(Edge.new(from, to))
                  io << " [style=dashed, label=\"back\"]"
                end
                io << ";\n"
              end
            end

            loops.each do |natural_loop|
              io << "  // loop " << natural_loop.header
              io << " blocks=" << join_labels(natural_loop.blocks.to_a.sort)
              io << " back-edges="
              if natural_loop.back_edges.empty?
                io << "none"
              else
                io << natural_loop.back_edges.sort_by { |edge| {edge.from, edge.to} }.map(&.to_s).join(", ")
              end
              io << '\n'
            end

            io << "}\n"
          end
        end

        # Structural validation. Analyses assume a well-formed function, so
        # callers (and the pipeline) invoke this before consuming the CFG.
        def validate! : Nil
          if @function.blocks.empty?
            raise XenuError.new("E_CFG", "function #{@function.name} has no entry block")
          end

          labels = Set(String).new
          @function.blocks.each do |machine_block|
            if machine_block.label.empty?
              raise XenuError.new("E_CFG",
                "missing block label in function #{@function.name}", machine_block.span)
            end
            unless labels.add?(machine_block.label)
              raise XenuError.new("E_CFG",
                "duplicate block label #{machine_block.label}", machine_block.span)
            end
          end

          @function.blocks.each do |machine_block|
            machine_block.instructions.each_with_index do |instruction, index|
              if instruction.op.branch?
                target = instruction.label
                if target.nil? || !labels.includes?(target)
                  shown = target.nil? ? "nil" : target
                  raise XenuError.new("E_CFG",
                    "block #{machine_block.label} branches to unknown label #{shown}",
                    instruction.span)
                end
              end

              if instruction.op.terminator? && index != machine_block.instructions.size - 1
                raise XenuError.new("E_CFG",
                  "terminator #{instruction.op.mnemonic} is not last in block #{machine_block.label}",
                  instruction.span)
              end
            end
          end
        end

        private def build_graph : Nil
          blocks = @function.blocks

          blocks.each_with_index do |machine_block, index|
            succ = [] of String
            terminator = machine_block.terminator

            if terminator
              case terminator.op
              when MOp::Jmp
                if target = terminator.label
                  add_unique(succ, target)
                end
              when MOp::BrZ, MOp::BrNZ
                if target = terminator.label
                  add_unique(succ, target)
                end
                if fallthrough = blocks[index + 1]?
                  add_unique(succ, fallthrough.label)
                end
              when MOp::Ret, MOp::Halt
                # No successors.
              else
                # A terminator is a branch, Ret, or Halt; no other op can
                # reach this point.
              end
            else
              if fallthrough = blocks[index + 1]?
                add_unique(succ, fallthrough.label)
              end
            end

            @successors[machine_block.label] = succ
          end

          blocks.each do |machine_block|
            @predecessors[machine_block.label] ||= [] of String
          end

          @successors.each do |from, targets|
            targets.each do |to|
              list = @predecessors[to]? || (@predecessors[to] = [] of String)
              add_unique(list, from)
            end
          end

          compute_reachable
        end

        private def compute_reachable : Nil
          entry_label = entry
          return unless entry_label

          seen = Set(String).new
          seen << entry_label
          queue = [entry_label]

          until queue.empty?
            label = queue.shift
            (@successors[label]? || [] of String).each do |succ|
              next unless @successors.has_key?(succ)
              next if seen.includes?(succ)
              seen << succ
              queue << succ
            end
          end

          @reachable = seen
        end

        private def compute_dominators
          result = {} of String => Set(String)
          entry_label = entry
          return result unless entry_label && @reachable.includes?(entry_label)

          order = reachable_order
          order.each do |label|
            result[label] = label == entry_label ? Set{entry_label} : @reachable.dup
          end

          changed = true
          while changed
            changed = false
            order.each do |label|
              next if label == entry_label

              new_set = Set(String).new
              preds = (@predecessors[label]? || [] of String).select { |pred| @reachable.includes?(pred) }

              if preds.empty?
                new_set << label
              else
                first = true
                preds.each do |pred|
                  pred_doms = result[pred]? || Set(String).new
                  if first
                    new_set = pred_doms.dup
                    first = false
                  else
                    new_set &= pred_doms
                  end
                end
                new_set << label
              end

              unless new_set == result[label]
                result[label] = new_set
                changed = true
              end
            end
          end

          result
        end

        private def compute_immediate_dominators
          result = {} of String => String
          dom = dominators
          entry_label = entry

          dom.keys.sort.each do |label|
            next if label == entry_label
            strict = dom[label].dup
            strict.delete(label)
            next if strict.empty?

            idom = strict.to_a.sort.find do |candidate|
              strict.all? { |other| other == candidate || (dom[candidate]? || Set(String).new).includes?(other) }
            end
            result[label] = idom if idom
          end

          result
        end

        private def compute_loops
          dom = dominators
          edges_by_header = {} of String => Array(Edge)
          blocks_by_header = {} of String => Set(String)

          @successors.each do |from, targets|
            next unless @reachable.includes?(from)

            targets.each do |to|
              next unless @reachable.includes?(to)
              # A natural back edge goes n -> h where h dominates n.
              node_doms = dom[from]?
              next unless node_doms && node_doms.includes?(to)

              edge = Edge.new(from, to)
              edges = edges_by_header[to]? || (edges_by_header[to] = [] of Edge)
              blocks = blocks_by_header[to]? || (blocks_by_header[to] = Set{to})

              next if edges.includes?(edge)
              edges << edge
              collect_natural_loop(blocks, from, to)
            end
          end

          edges_by_header.keys.sort.map do |header|
            edges = edges_by_header[header].sort_by { |edge| {edge.from, edge.to} }
            Loop.new(header, blocks_by_header[header], edges)
          end
        end

        private def collect_natural_loop(blocks : Set(String), start : String, header : String) : Nil
          worklist = [start]

          until worklist.empty?
            node = worklist.pop
            next if blocks.includes?(node)

            blocks << node
            next if node == header

            (@predecessors[node]? || [] of String).each do |pred|
              next unless @reachable.includes?(pred)
              worklist << pred unless blocks.includes?(pred)
            end
          end
        end

        private def ensure_liveness : Nil
          return if @live_in_cache && @live_out_cache

          order = reachable_order
          uses = {} of String => Set(Int32)
          defs = {} of String => Set(Int32)

          order.each do |label|
            machine_block = @function.block(label)
            reads = Set(Int32).new
            writes = Set(Int32).new

            if machine_block
              machine_block.instructions.each do |instruction|
                instruction.uses.each do |vreg|
                  reads << vreg.id unless writes.includes?(vreg.id)
                end
                instruction.defs.each { |vreg| writes << vreg.id }
              end
            end

            uses[label] = reads
            defs[label] = writes
          end

          live_in = {} of String => Set(Int32)
          live_out = {} of String => Set(Int32)
          order.each do |label|
            live_in[label] = Set(Int32).new
            live_out[label] = Set(Int32).new
          end

          changed = true
          while changed
            changed = false
            order.reverse_each do |label|
              outgoing = Set(Int32).new
              (@successors[label]? || [] of String).each do |succ|
                next unless @reachable.includes?(succ)
                if succ_in = live_in[succ]?
                  outgoing |= succ_in
                end
              end

              incoming = uses[label].dup
              (outgoing - defs[label]).each { |id| incoming << id }

              unless live_out[label] == outgoing
                live_out[label] = outgoing
                changed = true
              end

              unless live_in[label] == incoming
                live_in[label] = incoming
                changed = true
              end
            end
          end

          @live_out_cache = live_out
          @live_in_cache = live_in
        end

        private def block_labels : Array(String)
          labels = [] of String
          @function.blocks.each { |machine_block| labels << machine_block.label unless labels.includes?(machine_block.label) }
          labels.sort
        end

        private def reachable_order : Array(String)
          @function.blocks.map(&.label).uniq.select { |label| @reachable.includes?(label) }
        end

        private def sorted_reachable : Array(String)
          @reachable.to_a.sort
        end

        private def sorted_successors(label : String) : Array(String)
          (@successors[label]? || [] of String).sort
        end

        private def sorted_predecessors(label : String) : Array(String)
          (@predecessors[label]? || [] of String).sort
        end

        private def join_labels(labels : Array(String)) : String
          labels.empty? ? "none" : labels.join(' ')
        end

        private def join_ids(ids : Set(Int32)) : String
          ids.empty? ? "none" : ids.to_a.sort.join(' ')
        end

        private def add_unique(list : Array(String), value : String) : Nil
          list << value unless list.includes?(value)
        end

        private def dot_quote(value : String) : String
          String.build do |io|
            io << '"'
            value.each_char do |char|
              case char
              when '\\' then io << "\\\\"
              when '"'  then io << "\\\""
              when '\n' then io << "\\n"
              when '\r' then io << "\\r"
              when '\t' then io << "\\t"
              else           io << char
              end
            end
            io << '"'
          end
        end
      end

      def self.build(function : MFunction) : CFG
        CFG.new(function)
      end
    end
  end
end
