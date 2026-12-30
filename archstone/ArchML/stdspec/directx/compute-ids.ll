; Standalone LLVM IR fixture for selected lowered DXIL calls.
; Parsed and verified as LLVM IR; this is not a complete DXIL shader module.
target triple = "dxilv1.0-pc-shadermodel6.0-compute"

declare i32 @dx.op.threadId.i32(i32, i32)
declare i32 @dx.op.groupId.i32(i32, i32)
declare i32 @dx.op.threadIdInGroup.i32(i32, i32)
declare i32 @dx.op.flattenedThreadIdInGroup.i32(i32)

; Keep the four values observable without adding resource operations.
define i32 @compute_ids() {
entry:
  %dispatch_x = call i32 @dx.op.threadId.i32(i32 93, i32 0)
  %group_y = call i32 @dx.op.groupId.i32(i32 94, i32 1)
  %local_z = call i32 @dx.op.threadIdInGroup.i32(i32 95, i32 2)
  %group_index = call i32 @dx.op.flattenedThreadIdInGroup.i32(i32 96)
  %a = add i32 %dispatch_x, %group_y
  %b = add i32 %local_z, %group_index
  %c = add i32 %a, %b
  ret i32 %c
}
