module XenuSynth
  # Maps byte offsets to one-based line and Unicode-scalar column numbers.
  class SourceLocator
    @line_starts : Array(Int32)

    def initialize(@text : String)
      @line_starts = [0]
      @text.bytes.each_with_index do |byte, index|
        @line_starts << index + 1 if byte == 10_u8
      end
    end

    def line_col(byte_position : Int32) : {Int32, Int32}
      position = byte_position.clamp(0, @text.bytesize)
      line_index = @line_starts.bsearch_index { |start| start > position }
      line_index = line_index.nil? ? @line_starts.size - 1 : line_index - 1
      line_index = 0 if line_index < 0
      start = @line_starts[line_index]
      column = @text.byte_slice(start, position - start).size + 1
      {line_index + 1, column}
    end

    def span(source : String, start_byte : Int32, end_byte : Int32) : Span
      start_line, start_column = line_col(start_byte)
      end_line, end_column = line_col(end_byte)
      Span.new(source, start_line, start_column, end_line, end_column)
    end
  end

  # Reads the block framing of a .xns file. It intentionally does not know
  # the grammar of any block body.
  module Reader
    extend self

    def read(path : String) : Spec
      unless File.file?(path)
        raise XenuError.new("E_IO", "cannot read specification #{path}")
      end
      read_text(File.read(path), path)
    end

    def read_text(text : String, path : String = "<memory>") : Spec
      locator = SourceLocator.new(text)
      blocks = [] of Block
      index = 0
      i = 0
      bytes = text.bytesize

      while i < bytes
        i = skip_space_and_comments(text, i)
        break if i >= bytes

        header_start = i
        while i < bytes
          if text.byte_at(i) == '{'.ord
            break
          elsif starts_with?(text, i, "--")
            i = skip_line_comment(text, i)
          else
            i += 1
          end
        end
        if i >= bytes
          raise XenuError.new("E_SPEC", "block header has no opening brace",
            locator.span(path, header_start, bytes))
        end

        header = text.byte_slice(header_start, i - header_start).strip
        if header.empty?
          raise XenuError.new("E_SPEC", "empty block header",
            locator.span(path, header_start, i))
        end

        brace = i
        finish = matching_brace(text, brace, locator, path)
        body_start = brace + 1
        body = text.byte_slice(body_start, finish - body_start)
        kind, name = split_header(header)
        body_line, _ = locator.line_col(body_start)
        span = locator.span(path, header_start, finish + 1)
        blocks << Block.new(kind, name, body, span, body_line, blocks.size)
        i = finish + 1
      end

      if blocks.empty?
        raise XenuError.new("E_SPEC", "specification contains no blocks",
          Span.point(path, 1, 1))
      end

      names = blocks.map(&.name).reject(&.empty?).uniq
      if names.size > 1
        raise XenuError.new("E_SPEC",
          "blocks name different profiles: #{names.join(", ")}", blocks.first.span)
      end
      Spec.new(path, names.first? || "", blocks)
    end

    private def split_header(header : String) : {String, String}
      if match = header.match(/\A(.+?)\s+for\s+([A-Za-z_][A-Za-z0-9_]*)\z/)
        {canonical_kind(match[1]), match[2]}
      else
        {canonical_kind(header), ""}
      end
    end

    private def canonical_kind(kind : String) : String
      kind.strip.downcase.gsub(/\s+/, " ")
    end

    private def skip_space_and_comments(text : String, index : Int32) : Int32
      bytes = text.bytesize
      i = index
      if i == 0 && starts_with?(text, 0, "#!")
        i = skip_line_comment(text, i)
      end
      loop do
        while i < bytes && text.byte_at(i).unsafe_chr.ascii_whitespace?
          i += 1
        end
        if starts_with?(text, i, "--")
          i = skip_line_comment(text, i)
        else
          break
        end
      end
      i
    end

    private def skip_line_comment(text : String, index : Int32) : Int32
      i = index
      bytes = text.bytesize
      while i < bytes && text.byte_at(i) != 10_u8
        i += 1
      end
      i
    end

    private def matching_brace(text : String, brace : Int32, locator : SourceLocator,
                               path : String) : Int32
      depth = 1
      i = brace + 1
      bytes = text.bytesize
      in_string = false
      escaped = false

      while i < bytes
        byte = text.byte_at(i)
        if in_string
          if escaped
            escaped = false
          elsif byte == '\\'.ord
            escaped = true
          elsif byte == '"'.ord
            in_string = false
          end
          i += 1
          next
        end

        if byte == '"'.ord
          in_string = true
          i += 1
        elsif starts_with?(text, i, "--")
          i = skip_line_comment(text, i)
        elsif byte == '{'.ord
          depth += 1
          i += 1
        elsif byte == '}'.ord
          depth -= 1
          return i if depth == 0
          i += 1
        else
          i += 1
        end
      end

      raise XenuError.new("E_SPEC", "unterminated block",
        locator.span(path, brace, bytes))
    end

    private def starts_with?(text : String, index : Int32, prefix : String) : Bool
      return false if index + prefix.bytesize > text.bytesize
      text.byte_slice(index, prefix.bytesize) == prefix
    end
  end
end
