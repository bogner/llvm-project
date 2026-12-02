; RUN: opt -S -passes=spirv-lower-resource-names,spirv-remove-unused-resources %s | FileCheck %s --implicit-check-not=@dead_live --implicit-check-not=@dead_nested

target triple = "spirv1.6-unknown-vulkan1.3-compute"

%Buffer = type { target("spirv.VulkanBuffer", [0 x float], 12, 1) }
%Pair = type { target("spirv.VulkanBuffer", [0 x float], 12, 1), i32 }
%Nested = type { i32, [2 x { target("spirv.VulkanBuffer", [0 x float], 12, 1), target("spirv.VulkanBuffer", i32, 12, 1) }] }

@dead_live = internal global %Buffer poison
@dead_nested = internal global %Nested poison
@read = internal global %Buffer poison
@escaped = internal global %Buffer poison
@volatile = internal global %Buffer poison
@external = global %Buffer poison
@read_sibling = internal global %Pair poison
@atomic_sibling = internal global %Pair poison
@.str = private constant [2 x i8] c"r\00"

; CHECK: @read = internal global %Buffer poison
; CHECK: @escaped = internal global %Buffer poison
; CHECK: @volatile = internal global %Buffer poison
; CHECK: @external = global %Buffer poison
; CHECK: @read_sibling = internal global %Pair poison
; CHECK: @atomic_sibling = internal global %Pair poison

; Remove the dead storage copy, not the live resource handle.
define float @live_handle() {
; CHECK-LABEL: define float @live_handle()
; CHECK: [[HANDLE:%.*]] = call target("spirv.VulkanBuffer", [0 x float], 12, 1) @llvm.spv.resource.handlefrombinding.mdname
; CHECK-NEXT: [[PTR:%.*]] = call ptr addrspace(11) @llvm.spv.resource.getpointer{{.*}}(target("spirv.VulkanBuffer", [0 x float], 12, 1) [[HANDLE]], i32 0)
; CHECK-NEXT: [[VALUE:%.*]] = load float, ptr addrspace(11) [[PTR]]
; CHECK-NEXT: ret float [[VALUE]]
  %handle = call target("spirv.VulkanBuffer", [0 x float], 12, 1) @llvm.spv.resource.handlefrombinding(i32 0, i32 0, i32 1, i32 0, ptr @.str)
  %field = call ptr (ptr, ...) @llvm.structured.gep.p0(ptr elementtype(%Buffer) @dead_live, i32 0)
  store target("spirv.VulkanBuffer", [0 x float], 12, 1) %handle, ptr %field
  %ptr = call ptr addrspace(11) @llvm.spv.resource.getpointer.p11(target("spirv.VulkanBuffer", [0 x float], 12, 1) %handle, i32 0)
  %value = load float, ptr addrspace(11) %ptr
  ret float %value
}

; Check shared SGEPs, multiple stores of one handle, dynamic array indexing,
; and removal of the counter before its otherwise-unused buffer handle.
define void @nested_handles(i32 %index) {
; CHECK-LABEL: define void @nested_handles(
; CHECK-NEXT: ret void
  %handle = call target("spirv.VulkanBuffer", [0 x float], 12, 1) @llvm.spv.resource.handlefrombinding(i32 0, i32 1, i32 1, i32 0, ptr @.str)
  %counter = call target("spirv.VulkanBuffer", i32, 12, 1) @llvm.spv.resource.counterhandlefrombinding(target("spirv.VulkanBuffer", [0 x float], 12, 1) %handle, i32 0, i32 2)
  %payload = call ptr (ptr, ...) @llvm.structured.gep.p0(ptr elementtype(%Nested) @dead_nested, i32 0)
  store i32 42, ptr %payload
  %array = call ptr (ptr, ...) @llvm.structured.gep.p0(ptr elementtype(%Nested) @dead_nested, i32 1)
  %element = call ptr (ptr, ...) @llvm.structured.gep.p0(ptr elementtype([2 x { target("spirv.VulkanBuffer", [0 x float], 12, 1), target("spirv.VulkanBuffer", i32, 12, 1) }]) %array, i32 %index)
  %field = call ptr (ptr, ...) @llvm.structured.gep.p0(ptr elementtype({ target("spirv.VulkanBuffer", [0 x float], 12, 1), target("spirv.VulkanBuffer", i32, 12, 1) }) %element, i32 0)
  %counter_field = call ptr (ptr, ...) @llvm.structured.gep.p0(ptr elementtype({ target("spirv.VulkanBuffer", [0 x float], 12, 1), target("spirv.VulkanBuffer", i32, 12, 1) }) %element, i32 1)
  store target("spirv.VulkanBuffer", [0 x float], 12, 1) %handle, ptr %field
  store target("spirv.VulkanBuffer", [0 x float], 12, 1) %handle, ptr %field
  store target("spirv.VulkanBuffer", i32, 12, 1) %counter, ptr %counter_field
  ret void
}

; A surviving load must keep the entire storage tree.
define target("spirv.VulkanBuffer", [0 x float], 12, 1) @loaded_handle() {
; CHECK-LABEL: define {{.*}} @loaded_handle()
; CHECK: [[FIELD:%.*]] = call ptr (ptr, ...) @llvm.structured.gep.p0(ptr elementtype(%Buffer) @read, i32 0)
; CHECK-NEXT: store target("spirv.VulkanBuffer", [0 x float], 12, 1) {{.*}}, ptr [[FIELD]]
; CHECK-NEXT: [[LOADED:%.*]] = load target("spirv.VulkanBuffer", [0 x float], 12, 1), ptr [[FIELD]]
; CHECK-NEXT: ret target("spirv.VulkanBuffer", [0 x float], 12, 1) [[LOADED]]
  %handle = call target("spirv.VulkanBuffer", [0 x float], 12, 1) @llvm.spv.resource.handlefrombinding(i32 0, i32 3, i32 1, i32 0, ptr @.str)
  %field = call ptr (ptr, ...) @llvm.structured.gep.p0(ptr elementtype(%Buffer) @read, i32 0)
  store target("spirv.VulkanBuffer", [0 x float], 12, 1) %handle, ptr %field
  %loaded = load target("spirv.VulkanBuffer", [0 x float], 12, 1), ptr %field
  ret target("spirv.VulkanBuffer", [0 x float], 12, 1) %loaded
}

define void @escaping_pointer() {
; CHECK-LABEL: define void @escaping_pointer()
; CHECK: [[FIELD:%.*]] = call ptr (ptr, ...) @llvm.structured.gep.p0(ptr elementtype(%Buffer) @escaped, i32 0)
; CHECK-NEXT: store target("spirv.VulkanBuffer", [0 x float], 12, 1) {{.*}}, ptr [[FIELD]]
; CHECK-NEXT: call void @escape(ptr [[FIELD]])
  %handle = call target("spirv.VulkanBuffer", [0 x float], 12, 1) @llvm.spv.resource.handlefrombinding(i32 0, i32 4, i32 1, i32 0, ptr @.str)
  %field = call ptr (ptr, ...) @llvm.structured.gep.p0(ptr elementtype(%Buffer) @escaped, i32 0)
  store target("spirv.VulkanBuffer", [0 x float], 12, 1) %handle, ptr %field
  call void @escape(ptr %field)
  ret void
}

define void @volatile_store() {
; CHECK-LABEL: define void @volatile_store()
; CHECK: [[FIELD:%.*]] = call ptr (ptr, ...) @llvm.structured.gep.p0(ptr elementtype(%Buffer) @volatile, i32 0)
; CHECK-NEXT: store volatile target("spirv.VulkanBuffer", [0 x float], 12, 1) {{.*}}, ptr [[FIELD]]
  %handle = call target("spirv.VulkanBuffer", [0 x float], 12, 1) @llvm.spv.resource.handlefrombinding(i32 0, i32 5, i32 1, i32 0, ptr @.str)
  %field = call ptr (ptr, ...) @llvm.structured.gep.p0(ptr elementtype(%Buffer) @volatile, i32 0)
  store volatile target("spirv.VulkanBuffer", [0 x float], 12, 1) %handle, ptr %field
  ret void
}

define void @external_storage() {
; CHECK-LABEL: define void @external_storage()
; CHECK: [[FIELD:%.*]] = call ptr (ptr, ...) @llvm.structured.gep.p0(ptr elementtype(%Buffer) @external, i32 0)
; CHECK-NEXT: store target("spirv.VulkanBuffer", [0 x float], 12, 1) {{.*}}, ptr [[FIELD]]
  %handle = call target("spirv.VulkanBuffer", [0 x float], 12, 1) @llvm.spv.resource.handlefrombinding(i32 0, i32 6, i32 1, i32 0, ptr @.str)
  %field = call ptr (ptr, ...) @llvm.structured.gep.p0(ptr elementtype(%Buffer) @external, i32 0)
  store target("spirv.VulkanBuffer", [0 x float], 12, 1) %handle, ptr %field
  ret void
}

; Check all branches of the SGEP tree, not just the handle's store destination.
define i32 @read_sibling_field() {
; CHECK-LABEL: define i32 @read_sibling_field()
; CHECK: [[FIELD:%.*]] = call ptr (ptr, ...) @llvm.structured.gep.p0(ptr elementtype(%Pair) @read_sibling, i32 0)
; CHECK-NEXT: store target("spirv.VulkanBuffer", [0 x float], 12, 1) {{.*}}, ptr [[FIELD]]
; CHECK-NEXT: [[SIBLING:%.*]] = call ptr (ptr, ...) @llvm.structured.gep.p0(ptr elementtype(%Pair) @read_sibling, i32 1)
; CHECK-NEXT: [[VALUE:%.*]] = load i32, ptr [[SIBLING]]
; CHECK-NEXT: ret i32 [[VALUE]]
  %handle = call target("spirv.VulkanBuffer", [0 x float], 12, 1) @llvm.spv.resource.handlefrombinding(i32 0, i32 7, i32 1, i32 0, ptr @.str)
  %field = call ptr (ptr, ...) @llvm.structured.gep.p0(ptr elementtype(%Pair) @read_sibling, i32 0)
  store target("spirv.VulkanBuffer", [0 x float], 12, 1) %handle, ptr %field
  %sibling = call ptr (ptr, ...) @llvm.structured.gep.p0(ptr elementtype(%Pair) @read_sibling, i32 1)
  %value = load i32, ptr %sibling
  ret i32 %value
}

define void @atomic_sibling_store() {
; CHECK-LABEL: define void @atomic_sibling_store()
; CHECK: [[FIELD:%.*]] = call ptr (ptr, ...) @llvm.structured.gep.p0(ptr elementtype(%Pair) @atomic_sibling, i32 0)
; CHECK-NEXT: store target("spirv.VulkanBuffer", [0 x float], 12, 1) {{.*}}, ptr [[FIELD]]
; CHECK-NEXT: [[SIBLING:%.*]] = call ptr (ptr, ...) @llvm.structured.gep.p0(ptr elementtype(%Pair) @atomic_sibling, i32 1)
; CHECK-NEXT: store atomic i32 42, ptr [[SIBLING]] seq_cst, align 4
  %handle = call target("spirv.VulkanBuffer", [0 x float], 12, 1) @llvm.spv.resource.handlefrombinding(i32 0, i32 8, i32 1, i32 0, ptr @.str)
  %field = call ptr (ptr, ...) @llvm.structured.gep.p0(ptr elementtype(%Pair) @atomic_sibling, i32 0)
  store target("spirv.VulkanBuffer", [0 x float], 12, 1) %handle, ptr %field
  %sibling = call ptr (ptr, ...) @llvm.structured.gep.p0(ptr elementtype(%Pair) @atomic_sibling, i32 1)
  store atomic i32 42, ptr %sibling seq_cst, align 4
  ret void
}

declare void @escape(ptr)
