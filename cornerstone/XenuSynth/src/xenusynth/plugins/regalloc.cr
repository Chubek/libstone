module XenuSynth
  module Plugins
    # Register allocation over machine IR. Virtual registers that survive
    # allocation become physical registers; the rest become frame slots.
    module RegAlloc
      enum LocationKind
        Register
        Stack
      end

      struct Location
        getter kind : LocationKind
        getter register : String?
        getter slot : Int32?

        def initialize(@kind : LocationKind, @register : String? = nil,
                       @slot : Int32? = nil)
        end

        def self.register(name : String) : Location
          new(LocationKind::Register, register: name)
        end

        def self.stack(slot : Int32) : Location
          new(LocationKind::Stack, slot: slot)
        end

        def register? : Bool
          @kind == LocationKind::Register
        end

        def stack? : Bool
          @kind == LocationKind::Stack
        end

        def to_s(io : IO) : Nil
          if register = @register
            io << register
          else
            io << "slot" << @slot
          end
        end
      end

      class Allocation
        getter locations : Hash(Int32, Location)
        getter spilled : Array(Int32)
        getter used_registers : Array(String)
        getter scratch_registers : Array(String)
        getter frame_size : Int32

        def initialize(@locations : Hash(Int32, Location) = {} of Int32 => Location,
                       @spilled : Array(Int32) = [] of Int32,
                       @used_registers : Array(String) = [] of String,
                       @scratch_registers : Array(String) = [] of String,
                       @frame_size : Int32 = 0)
        end

        def location(vreg : VReg) : Location
          @locations[vreg.id]? || raise XenuError.new("E_REGALLOC",
            "no allocation for virtual register #{vreg.name}")
        end

        def to_text : String
          String.build do |io|
            io << "# allocation\n"
            io << "frame " << @frame_size << '\n'
            io << "registers " << @used_registers.join(" ") << '\n'
            io << "scratch " << @scratch_registers.join(" ") << '\n'
            @locations.keys.sort.each do |id|
              io << id << ' ' << @locations[id] << '\n'
            end
            io << "spills " << @spilled.join(" ") << '\n'
          end
        end
      end

      DEFAULT_REGISTERS = 8
      DEFAULT_SCRATCH   = 3

      # A live interval is a conservative inclusive range describing where a
      # virtual register is live. Positions are global instruction indexes in
      # block order; a block's live-in/live-out extends an interval over the
      # whole block, which is what keeps values live across loop back edges.
      struct LiveInterval
        getter id : Int32
        getter start_pos : Int32
        getter end_pos : Int32

        def initialize(@id : Int32, @start_pos : Int32, @end_pos : Int32)
        end
      end

      struct BlockSpan
        getter start_pos : Int32
        getter last_pos : Int32

        def initialize(@start_pos : Int32, @last_pos : Int32)
        end
      end

      extend self

      def allocate(function : MFunction, cfg : CtrlFlow::CFG,
                   options : Hash(String, String) = {} of String => String) : Allocation
        register_count = parse_count(options, "registers", DEFAULT_REGISTERS)
        scratch_count = parse_count(options, "scratch", DEFAULT_SCRATCH)
        allow_spills = parse_spills(options)

        register_names = (0...register_count).map { |index| "r#{index}" }
        scratch_names = (0...scratch_count).map { |index| "r#{register_count + index}" }

        spans = block_spans(function)
        cfg_in = cfg.live_in
        cfg_out = cfg.live_out
        derived_in, derived_out = derive_liveness(function)

        live_in = {} of String => Set(Int32)
        live_out = {} of String => Set(Int32)
        function.blocks.each do |block|
          label = block.label
          live_in[label] = cfg_in[label]? ||
                           derived_in[label]? || Set(Int32).new
          live_out[label] = cfg_out[label]? ||
                            derived_out[label]? || Set(Int32).new
        end

        intervals = build_intervals(function, spans, live_in, live_out)
        ordered = intervals.values
          .select { |interval| interval.start_pos >= 0 }
          .sort_by { |interval| {interval.start_pos, interval.id} }

        assignments, spill_ids = linear_scan(ordered, register_names, allow_spills, function)
        spilled = spill_ids.uniq.sort

        # Virtual registers that never occur in an instruction or live set are
        # dead. Give them a location without letting them interfere with or
        # evict live values.
        dead_ids = intervals.values
          .select { |interval| interval.start_pos < 0 }
          .map(&.id)
          .sort
        dead_ids.each do |id|
          next if assignments.has_key?(id) || spilled.includes?(id)
          if register = register_names.first?
            assignments[id] = register
          elsif allow_spills
            spilled << id
          else
            raise XenuError.new("E_REGALLOC", no_register_message(function, id))
          end
        end

        # Defensive: every virtual register named by the function must have a
        # location even if it never appeared in the interval table.
        function.vregs.each_key do |id|
          next if assignments.has_key?(id) || spilled.includes?(id)
          if register = register_names.first?
            assignments[id] = register
          elsif allow_spills
            spilled << id
          else
            raise XenuError.new("E_REGALLOC", no_register_message(function, id))
          end
        end
        spilled.sort!

        locations = {} of Int32 => Location
        assignments.each { |id, register| locations[id] = Location.register(register) }
        spilled.each_with_index do |id, index|
          locations[id] = Location.stack(function.frame_size + index)
        end

        used_registers = assignments.values.uniq
        used_registers.sort_by! { |name| register_sort_key(name) }

        Allocation.new(
          locations: locations,
          spilled: spilled,
          used_registers: used_registers,
          scratch_registers: scratch_names,
          frame_size: function.frame_size + spilled.size
        )
      end

      private def parse_count(options : Hash(String, String), key : String,
                              fallback : Int32) : Int32
        raw = options[key]?
        return fallback if raw.nil?
        value = raw.strip.to_i?
        if value.nil? || value < 0
          raise XenuError.new("E_REGALLOC",
            "invalid #{key} option #{raw.inspect}: expected a non-negative integer")
        end
        value
      end

      private def parse_spills(options : Hash(String, String)) : Bool
        raw = options["spills"]?
        return true if raw.nil?
        case raw.strip.downcase
        when "on", "true", "yes", "1"
          true
        when "off", "false", "no", "0"
          false
        else
          raise XenuError.new("E_REGALLOC",
            "invalid spills option #{raw.inspect}: expected on or off")
        end
      end

      private def block_spans(function : MFunction) : Hash(String, BlockSpan)
        spans = {} of String => BlockSpan
        cursor = 0
        function.blocks.each do |block|
          count = block.instructions.size
          if count == 0
            spans[block.label] = BlockSpan.new(cursor, cursor)
            cursor += 1
          else
            spans[block.label] = BlockSpan.new(cursor, cursor + count - 1)
            cursor += count
          end
        end
        spans
      end

      private def derive_liveness(function : MFunction) : Tuple(Hash(String, Set(Int32)), Hash(String, Set(Int32)))
        successors = derive_successors(function)
        live_in = {} of String => Set(Int32)
        live_out = {} of String => Set(Int32)
        function.blocks.each do |block|
          live_in[block.label] = Set(Int32).new
          live_out[block.label] = Set(Int32).new
        end

        changed = true
        while changed
          changed = false
          function.blocks.reverse_each do |block|
            label = block.label
            out_set = Set(Int32).new
            successors[label]?.try &.each do |successor|
              live_in[successor]?.try &.each { |id| out_set.add(id) }
            end

            uses = Set(Int32).new
            defs = Set(Int32).new
            block.instructions.each do |instruction|
              instruction.uses.each do |vreg|
                uses.add(vreg.id) unless defs.includes?(vreg.id)
              end
              instruction.defs.each { |vreg| defs.add(vreg.id) }
            end
            in_set = Set(Int32).new
            uses.each { |id| in_set.add(id) }
            out_set.each { |id| in_set.add(id) unless defs.includes?(id) }

            unless in_set == live_in[label] && out_set == live_out[label]
              live_in[label] = in_set
              live_out[label] = out_set
              changed = true
            end
          end
        end

        {live_in, live_out}
      end

      private def derive_successors(function : MFunction) : Hash(String, Array(String))
        labels = Set(String).new
        function.blocks.each { |block| labels.add(block.label) }

        successors = {} of String => Array(String)
        function.blocks.each_with_index do |block, index|
          result = [] of String
          last = block.instructions.last?
          fallthrough = function.blocks[index + 1]?
          if last.nil?
            result << fallthrough.label if fallthrough
          else
            case last.op
            when MOp::Jmp
              target = last.label
              result << target if target && labels.includes?(target)
            when MOp::BrZ, MOp::BrNZ
              target = last.label
              result << target if target && labels.includes?(target)
              result << fallthrough.label if fallthrough
            when MOp::Ret, MOp::Halt
              # No successors.
            else
              result << fallthrough.label if fallthrough
            end
          end
          successors[block.label] = result.uniq
        end
        successors
      end

      private def build_intervals(function : MFunction,
                                  spans : Hash(String, BlockSpan),
                                  live_in : Hash(String, Set(Int32)),
                                  live_out : Hash(String, Set(Int32))) : Hash(Int32, LiveInterval)
        intervals = {} of Int32 => LiveInterval
        function.blocks.each do |block|
          span = spans[block.label]
          block.instructions.each_with_index do |instruction, offset|
            position = span.start_pos + offset
            instruction.uses.each { |vreg| extend_interval(intervals, vreg.id, position) }
            instruction.defs.each { |vreg| extend_interval(intervals, vreg.id, position) }
          end
          live_in[block.label]?.try &.each do |id|
            extend_interval(intervals, id, span.start_pos)
          end
          live_out[block.label]?.try &.each do |id|
            extend_interval(intervals, id, span.last_pos)
          end
        end
        function.vregs.each_key do |id|
          intervals[id] = LiveInterval.new(id, -1, -1) unless intervals.has_key?(id)
        end
        intervals
      end

      private def extend_interval(intervals : Hash(Int32, LiveInterval),
                                  id : Int32, position : Int32) : Nil
        if interval = intervals[id]?
          start_pos = interval.start_pos < position ? interval.start_pos : position
          end_pos = interval.end_pos > position ? interval.end_pos : position
          if start_pos != interval.start_pos || end_pos != interval.end_pos
            intervals[id] = LiveInterval.new(id, start_pos, end_pos)
          end
        else
          intervals[id] = LiveInterval.new(id, position, position)
        end
      end

      private def linear_scan(intervals : Array(LiveInterval),
                              register_names : Array(String),
                              allow_spills : Bool,
                              function : MFunction) : Tuple(Hash(Int32, String), Array(Int32))
        assignments = {} of Int32 => String
        spilled = [] of Int32
        free = register_names.dup
        active = [] of LiveInterval

        intervals.each do |interval|
          active.reject! do |candidate|
            next false unless candidate.end_pos < interval.start_pos
            if register = assignments[candidate.id]?
              free << register
            end
            true
          end
          free.sort_by! { |name| register_sort_key(name) }

          if register = free.shift?
            assignments[interval.id] = register
            active << interval
            active.sort_by! { |candidate| {candidate.end_pos, candidate.id} }
            next
          end

          unless allow_spills
            raise XenuError.new("E_REGALLOC", pressure_message(function, interval.id,
              register_names.size))
          end

          victim = interval
          active.each do |candidate|
            victim = candidate if candidate.end_pos > victim.end_pos
          end

          if victim.id == interval.id
            spilled << interval.id
          else
            spilled << victim.id
            active.reject! { |candidate| candidate.id == victim.id }
            register = assignments.delete(victim.id)
            unless register
              raise XenuError.new("E_REGALLOC",
                "internal allocator state lost the register for v#{victim.id}")
            end
            assignments[interval.id] = register
            active << interval
            active.sort_by! { |candidate| {candidate.end_pos, candidate.id} }
          end
        end

        {assignments, spilled}
      end

      private def register_sort_key(name : String) : Tuple(Int32, String)
        digits = name[/\d+\z/]?
        {digits ? digits.to_i : Int32::MAX, name}
      end

      private def pressure_message(function : MFunction, id : Int32, registers : Int32) : String
        "register pressure exceeds #{registers} allocatable register(s) " \
        "in function #{function.name} at v#{id}; spills are disabled"
      end

      private def no_register_message(function : MFunction, id : Int32) : String
        "no allocatable register for v#{id} in function #{function.name}; " \
        "spills are disabled"
      end
    end
  end
end
