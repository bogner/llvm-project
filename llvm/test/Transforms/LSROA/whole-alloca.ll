; RUN: opt < %s -passes=logical-sroa -sroa-skip-mem2reg -S | FileCheck %s
; RUN: opt < %s -passes=logical-sroa -S | FileCheck %s

declare ptr @llvm.structured.alloca.p0()
declare ptr @llvm.structured.gep.p0(ptr, ...)

; A whole-object store must prevent splitting, even if all loads use field SGEPs.
define i32 @test_whole_alloca_store({ i32, i32 } %value) {
; CHECK-LABEL: define i32 @test_whole_alloca_store(
; CHECK-SAME: { i32, i32 } [[VALUE:%.*]]) {
; CHECK-NEXT: entry:
; CHECK-NEXT:   [[TMP:%.*]] = call elementtype({ i32, i32 }) ptr @llvm.structured.alloca.p0()
; CHECK-NEXT:   store { i32, i32 } [[VALUE]], ptr [[TMP]], align 4
; CHECK-NEXT:   [[FIELD:%.*]] = call ptr (ptr, ...) @llvm.structured.gep.p0(ptr elementtype({ i32, i32 }) [[TMP]], i32 1)
; CHECK-NEXT:   [[RES:%.*]] = load i32, ptr [[FIELD]], align 4
; CHECK-NEXT:   ret i32 [[RES]]
entry:
  %tmp = call elementtype({ i32, i32 }) ptr @llvm.structured.alloca.p0()
  store { i32, i32 } %value, ptr %tmp
  %field = call ptr (ptr, ...) @llvm.structured.gep.p0(ptr elementtype({ i32, i32 }) %tmp, i32 1)
  %res = load i32, ptr %field
  ret i32 %res
}

; A whole-object load must prevent splitting, even if all stores use field SGEPs.
define { i32, i32 } @test_whole_alloca_load(i32 %a, i32 %b) {
; CHECK-LABEL: define { i32, i32 } @test_whole_alloca_load(
; CHECK-SAME: i32 [[A:%.*]], i32 [[B:%.*]]) {
; CHECK-NEXT: entry:
; CHECK-NEXT:   [[TMP:%.*]] = call elementtype({ i32, i32 }) ptr @llvm.structured.alloca.p0()
; CHECK-NEXT:   [[FIELD0:%.*]] = call ptr (ptr, ...) @llvm.structured.gep.p0(ptr elementtype({ i32, i32 }) [[TMP]], i32 0)
; CHECK-NEXT:   [[FIELD1:%.*]] = call ptr (ptr, ...) @llvm.structured.gep.p0(ptr elementtype({ i32, i32 }) [[TMP]], i32 1)
; CHECK-NEXT:   store i32 [[A]], ptr [[FIELD0]], align 4
; CHECK-NEXT:   store i32 [[B]], ptr [[FIELD1]], align 4
; CHECK-NEXT:   [[RES:%.*]] = load { i32, i32 }, ptr [[TMP]], align 4
; CHECK-NEXT:   ret { i32, i32 } [[RES]]
entry:
  %tmp = call elementtype({ i32, i32 }) ptr @llvm.structured.alloca.p0()
  %field0 = call ptr (ptr, ...) @llvm.structured.gep.p0(ptr elementtype({ i32, i32 }) %tmp, i32 0)
  %field1 = call ptr (ptr, ...) @llvm.structured.gep.p0(ptr elementtype({ i32, i32 }) %tmp, i32 1)
  store i32 %a, ptr %field0
  store i32 %b, ptr %field1
  %res = load { i32, i32 }, ptr %tmp
  ret { i32, i32 } %res
}
