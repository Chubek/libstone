module XenuSynth
  module Runtime
    struct Token
      getter type : String
      getter text : String
      getter span : Span
      getter index : Int32

      def initialize(@type : String, @text : String, @span : Span, @index : Int32)
      end

      def eof? : Bool
        @type == "EOF"
      end
    end
  end
end
