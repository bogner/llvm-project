; RUN: opt < %s -aa-pipeline=basic-aa -passes=aa-eval -print-all-alias-modref-info -disable-output 2>&1 | FileCheck %s

@a = internal global { i32, [4 x i32] } zeroinitializer
@b = internal global { i32, [4 x i32] } zeroinitializer

declare ptr @llvm.structured.gep.p0(ptr, ...)

; Nested SGEPs retain their underlying globals even with dynamic indices.
define void @distinct_globals(i32 %index) {
; CHECK-LABEL: Function: distinct_globals:
; CHECK: NoAlias: i32* %pa, i32* %pb
  %array_a = call ptr (ptr, ...) @llvm.structured.gep.p0(ptr elementtype({ i32, [4 x i32] }) @a, i32 1)
  %array_b = call ptr (ptr, ...) @llvm.structured.gep.p0(ptr elementtype({ i32, [4 x i32] }) @b, i32 1)
  %pa = call ptr (ptr, ...) @llvm.structured.gep.p0(ptr elementtype([4 x i32]) %array_a, i32 %index)
  %pb = call ptr (ptr, ...) @llvm.structured.gep.p0(ptr elementtype([4 x i32]) %array_b, i32 %index)
  load i32, ptr %pa
  load i32, ptr %pb
  ret void
}

; Knowing the underlying object does not establish a physical offset, even for
; the first field. Do not equate its address with the base or a physical GEP.
define void @unknown_offsets(ptr %base) {
; CHECK-LABEL: Function: unknown_offsets:
; CHECK-DAG: MayAlias: i32* %base, i32* %field
; CHECK-DAG: MayAlias: i32* %field, i32* %physical
  %field = call ptr (ptr, ...) @llvm.structured.gep.p0(ptr elementtype({ i32, i32 }) %base, i32 0)
  %physical = getelementptr i8, ptr %base, i64 4
  load i32, ptr %base
  load i32, ptr %field
  load i32, ptr %physical
  ret void
}
