; RUN: opt < %s -aa-pipeline=basic-aa -passes="early-cse<memssa>" -S | FileCheck %s

@a = internal global { i32, i32 } zeroinitializer
@b = internal global { i32, i32 } zeroinitializer

declare ptr @llvm.structured.gep.p0(ptr, ...)

; A store through an SGEP into another global must not prevent forwarding.
define i32 @forward_across_distinct_global_store(i32 %value, i32 %other) {
; CHECK-LABEL: define i32 @forward_across_distinct_global_store(
; CHECK-SAME: i32 [[VALUE:%.*]], i32 [[OTHER:%.*]]) {
; CHECK: store i32 [[VALUE]], ptr
; CHECK: store i32 [[OTHER]], ptr
; CHECK-NEXT: ret i32 [[VALUE]]
  %pa = call ptr (ptr, ...) @llvm.structured.gep.p0(ptr elementtype({ i32, i32 }) @a, i32 0)
  %pb = call ptr (ptr, ...) @llvm.structured.gep.p0(ptr elementtype({ i32, i32 }) @b, i32 0)
  store i32 %value, ptr %pa
  store i32 %other, ptr %pb
  %res = load i32, ptr %pa
  ret i32 %res
}
