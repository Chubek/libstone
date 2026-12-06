module XenuSynth
  module Meta
    # Small, deliberately unglamorous text utilities used by the block
    # readers. They understand comments, quoted strings, and balanced
    # parentheses, which is enough for the .xns meta-grammar.
    module Text
      extend self

      record Section, text : String, line : Int32

      def strip_comment(line : String) : String
        in_string = false
        escaped = false
        index = 0
        bytes = line.bytesize
        while index < bytes
          byte = line.byte_at(index)
          if in_string
            if escaped
              escaped = false
            elsif byte == '\\'.ord
              escaped = true
            elsif byte == '"'.ord
              in_string = false
            end
            index += 1
          elsif byte == '"'.ord
            in_string = true
            index += 1
          elsif byte == '-'.ord && index + 1 < bytes && line.byte_at(index + 1) == '-'.ord
            return line.byte_slice(0, index)
          else
            index += 1
          end
        end
        line
      end

      def unquote(text : String) : String
        trimmed = text.strip
        return trimmed unless trimmed.starts_with?('"') && trimmed.ends_with?('"') && trimmed.size >= 2
        body = trimmed[1, trimmed.size - 2]
        result = String::Builder.new
        escaped = false
        body.each_char do |char|
          if escaped
            result << case char
            when 'n'  then '\n'
            when 'r'  then '\r'
            when 't'  then '\t'
            when '\\' then '\\'
            when '"'  then '"'
            else           char
            end
            escaped = false
          elsif char == '\\'
            escaped = true
          else
            result << char
          end
        end
        result.to_s
      end

      # Split at a one-character separator outside strings and brackets.
      def split_top_level(text : String, separator : Char) : Array(String)
        parts = [] of String
        start = 0
        round = 0
        square = 0
        curly = 0
        in_string = false
        escaped = false
        index = 0
        bytes = text.bytesize
        while index < bytes
          byte = text.byte_at(index)
          if in_string
            if escaped
              escaped = false
            elsif byte == '\\'.ord
              escaped = true
            elsif byte == '"'.ord
              in_string = false
            end
            index += 1
            next
          end
          case byte
          when '"'.ord
            in_string = true
          when '('.ord
            round += 1
          when ')'.ord
            round -= 1
          when '['.ord
            square += 1
          when ']'.ord
            square -= 1
          when '{'.ord
            curly += 1
          when '}'.ord
            curly -= 1
          else
            if round == 0 && square == 0 && curly == 0 && byte == separator.ord
              parts << text.byte_slice(start, index - start)
              start = index + 1
            end
          end
          index += 1
        end
        parts << text.byte_slice(start, bytes - start)
        parts
      end

      # Split at a multi-character separator outside strings and brackets.
      def split_top_level(text : String, separator : String) : Array(String)
        parts = [] of String
        start = 0
        round = 0
        square = 0
        curly = 0
        in_string = false
        escaped = false
        index = 0
        bytes = text.bytesize
        sep_size = separator.bytesize

        while index < bytes
          byte = text.byte_at(index)
          if in_string
            if escaped
              escaped = false
            elsif byte == '\\'.ord
              escaped = true
            elsif byte == '"'.ord
              in_string = false
            end
            index += 1
            next
          end

          if round == 0 && square == 0 && curly == 0 &&
             index + sep_size <= bytes &&
             text.byte_slice(index, sep_size) == separator
            parts << text.byte_slice(start, index - start)
            index += sep_size
            start = index
            next
          end

          case byte
          when '"'.ord
            in_string = true
          when '('.ord
            round += 1
          when ')'.ord
            round -= 1
          when '['.ord
            square += 1
          when ']'.ord
            square -= 1
          when '{'.ord
            curly += 1
          when '}'.ord
            curly -= 1
          end
          index += 1
        end
        parts << text.byte_slice(start, bytes - start)
        parts
      end

      def find_top_level(text : String, needle : String) : Int32?
        round = 0
        square = 0
        curly = 0
        in_string = false
        escaped = false
        index = 0
        bytes = text.bytesize
        size = needle.bytesize

        while index < bytes
          byte = text.byte_at(index)
          if in_string
            if escaped
              escaped = false
            elsif byte == '\\'.ord
              escaped = true
            elsif byte == '"'.ord
              in_string = false
            end
            index += 1
            next
          end

          if round == 0 && square == 0 && curly == 0 &&
             index + size <= bytes && text.byte_slice(index, size) == needle
            return index
          end

          case byte
          when '"'.ord
            in_string = true
          when '('.ord
            round += 1
          when ')'.ord
            round -= 1
          when '['.ord
            square += 1
          when ']'.ord
            square -= 1
          when '{'.ord
            curly += 1
          when '}'.ord
            curly -= 1
          end
          index += 1
        end
        nil
      end

      # Group lines into top-level declarations. The .xns convention is
      # simple and useful: a declaration starts at the smallest indentation
      # used by a nonblank line; continuations are indented further.
      def sections(body : String, body_line : Int32) : Array(Section)
        raw_lines = body.lines
        cleaned = raw_lines.map { |line| strip_comment(line) }
        indents = [] of Int32
        cleaned.each do |line|
          next if line.strip.empty?
          indents << indent_width(line)
        end
        return [] of Section if indents.empty?
        base = indents.min

        sections = [] of Section
        current = String::Builder.new
        current_line = body_line
        started = false

        cleaned.each_with_index do |line, offset|
          line_number = body_line + offset
          if line.strip.empty?
            current << '\n' if started
            next
          end
          indent = indent_width(line)
          if indent == base
            if started
              sections << Section.new(current.to_s, current_line)
              current = String::Builder.new
            end
            current_line = line_number
            started = true
            current << line
          elsif started
            current << '\n' << line
          end
        end
        sections << Section.new(current.to_s, current_line) if started
        sections
      end

      # Tabs are common in hand-edited specifications. Count them as tab
      # stops so a continuation line is never mistaken for a declaration.
      private def indent_width(line : String) : Int32
        width = 0
        line.each_char do |char|
          case char
          when ' '
            width += 1
          when '\t'
            width += 8 - (width % 8)
          else
            break
          end
        end
        width
      end
    end
  end
end
