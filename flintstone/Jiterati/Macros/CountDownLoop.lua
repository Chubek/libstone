local M = ljiterati.macro.new("CountDownLoop")

M.main = function(counter)
    local remaining = ljiterati.insn.local_value(counter)
    local loop_label = ljiterati.label.new("countdown.loop")
    local done_label = ljiterati.label.new("countdown.done")

    ljiterati.insn.label(loop_label)
    ljiterati.insn.load(remaining)
    ljiterati.insn.const_i32(0)
    ljiterati.insn.cmp_eq()
    ljiterati.insn.jump_if(done_label)
    ljiterati.insn.dec(remaining)
    ljiterati.insn.jump(loop_label)
    ljiterati.insn.label(done_label)
    ljiterati.insn.ret_void()
end

return M
