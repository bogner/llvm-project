// RUN: %clang_cc1 -triple x86_64-unknown-linux-gnu -O1 -disable-llvm-passes -emit-llvm -fexperimental-logical-pointer -o - %s | FileCheck %s

// Ensure that structured allocas are placed in the entry block.

// CHECK-LABEL: define {{.*}} @branch_local(
// CHECK-NEXT: entry:
// CHECK-NEXT: call elementtype(i32) ptr @llvm.structured.alloca.p0()
// CHECK-NEXT: call elementtype(i8) ptr @llvm.structured.alloca.p0()
// CHECK-NEXT: call elementtype(i32) ptr @llvm.structured.alloca.p0()
// CHECK-NEXT: [[VALUE:%.*]] = call elementtype(i32) ptr @llvm.structured.alloca.p0()
// CHECK: br i1 {{%.*}}, label %[[THEN:.*]], label %{{.*}}
// CHECK: [[THEN]]:
// CHECK-NEXT: call void @llvm.lifetime.start.p0(ptr [[VALUE]])
// CHECK: call void @llvm.lifetime.end.p0(ptr [[VALUE]])
// CHECK-NEXT: br label %{{.*}}
int branch_local(_Bool condition, int x) {
  if (condition) {
    int value = x + 1;
    return value;
  }
  return x;
}

// CHECK-LABEL: define {{.*}} @loop_break(
// CHECK-NEXT: entry:
// CHECK-NEXT: call elementtype(i32) ptr @llvm.structured.alloca.p0()
// CHECK-NEXT: [[I:%.*]] = call elementtype(i32) ptr @llvm.structured.alloca.p0()
// CHECK-NEXT: [[CLEANUP_DEST:%.*]] = call elementtype(i32) ptr @llvm.structured.alloca.p0()
// CHECK: call void @llvm.lifetime.start.p0(ptr [[I]])
// CHECK: br label %[[FOR_COND:.*]]
// CHECK: [[FOR_COND]]:
// CHECK: br i1 {{%.*}}, label %{{.*}}, label %[[COND_CLEANUP:.*]]
// CHECK: [[COND_CLEANUP]]:
// CHECK-NEXT: store i32 {{[0-9]+}}, ptr [[CLEANUP_DEST]]
// CHECK-NEXT: br label %[[CLEANUP:.*]]
// CHECK: [[CLEANUP]]:
// CHECK-NEXT: call void @llvm.lifetime.end.p0(ptr [[I]])
// CHECK-NEXT: br label %[[FOR_END:.*]]
// CHECK: [[FOR_END]]:
// CHECK-NEXT: ret void
void loop_break(unsigned n) {
  for (unsigned i = 0; i < 4; ++i) {
    if (i == n)
      break;
  }
}

// CHECK-LABEL: define {{.*}} @unreachable_local(
// CHECK-NEXT: entry:
// CHECK-NEXT: call elementtype(i32) ptr @llvm.structured.alloca.p0()
// CHECK-NEXT: call elementtype(i32) ptr @llvm.structured.alloca.p0()
// CHECK-NEXT: call elementtype(i32) ptr @llvm.structured.alloca.p0()
// CHECK: ret i32 {{%.*}}
int unreachable_local(int x) {
  return x;
  int value = x + 1;
  return value;
}
