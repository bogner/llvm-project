; RUN: opt -S -mtriple=spirv-unknown-vulkan1.3-compute -passes=spirv-forward-handle-accesses %s | FileCheck %s --implicit-check-not="load target("

%Handles = type { target("spirv.VulkanBuffer", i32, 12, 1), target("spirv.VulkanBuffer", i32, 12, 1) }
@handles = internal global %Handles poison
@implicit = internal global target("spirv.Image", float, 1, 0, 0, 0, 2, 0) poison
@sampler = internal global target("spirv.Sampler") poison
@signed = internal global target("spirv.SignedImage", i32, 1, 0, 0, 0, 2, 0) poison

; The two fields have the same handle type but different definitions. Also
; exercise split SGEPs, equivalent GEPs, and forwarding in an optnone function.
define void @structured_geps() noinline optnone {
; CHECK-LABEL: define void @structured_geps()
; CHECK: [[BUFFER:%.*]] = call target("spirv.VulkanBuffer", i32, 12, 1) @llvm.spv.resource.handlefrombinding.
; CHECK: [[COUNTER:%.*]] = call target("spirv.VulkanBuffer", i32, 12, 1) @llvm.spv.resource.counterhandlefrombinding.
; CHECK: call void @use(target("spirv.VulkanBuffer", i32, 12, 1) [[BUFFER]], target("spirv.VulkanBuffer", i32, 12, 1) [[COUNTER]])
  %buffer = call target("spirv.VulkanBuffer", i32, 12, 1) @llvm.spv.resource.handlefrombinding(i32 0, i32 0, i32 1, i32 0, ptr null)
  %counter = call target("spirv.VulkanBuffer", i32, 12, 1) @llvm.spv.resource.counterhandlefrombinding(target("spirv.VulkanBuffer", i32, 12, 1) %buffer, i32 0, i32 1)
  %buffer.addr = call ptr (ptr, ...) @llvm.structured.gep.p0(ptr elementtype(%Handles) @handles, i32 0)
  %counter.addr = call ptr (ptr, ...) @llvm.structured.gep.p0(ptr elementtype(%Handles) @handles, i32 1)
  store target("spirv.VulkanBuffer", i32, 12, 1) %buffer, ptr %buffer.addr
  store target("spirv.VulkanBuffer", i32, 12, 1) %counter, ptr %counter.addr
  %buffer.load.addr = call ptr (ptr, ...) @llvm.structured.gep.p0(ptr elementtype(%Handles) @handles, i32 0)
  %loaded.buffer = load target("spirv.VulkanBuffer", i32, 12, 1), ptr %buffer.load.addr
  %loaded.counter = load target("spirv.VulkanBuffer", i32, 12, 1), ptr getelementptr (%Handles, ptr @handles, i32 0, i32 1)
  call void @use(target("spirv.VulkanBuffer", i32, 12, 1) %loaded.buffer, target("spirv.VulkanBuffer", i32, 12, 1) %loaded.counter)
  ret void
}

define target("spirv.Image", float, 1, 0, 0, 0, 2, 0) @implicit_binding() {
; CHECK-LABEL: define {{.*}} @implicit_binding()
; CHECK: [[HANDLE:%.*]] = call target("spirv.Image", float, 1, 0, 0, 0, 2, 0) @llvm.spv.resource.handlefromimplicitbinding.
; CHECK: ret target("spirv.Image", float, 1, 0, 0, 0, 2, 0) [[HANDLE]]
  %handle = call target("spirv.Image", float, 1, 0, 0, 0, 2, 0) @llvm.spv.resource.handlefromimplicitbinding(i32 0, i32 0, i32 1, i32 0, ptr null)
  store target("spirv.Image", float, 1, 0, 0, 0, 2, 0) %handle, ptr @implicit
  %loaded = load target("spirv.Image", float, 1, 0, 0, 0, 2, 0), ptr @implicit
  ret target("spirv.Image", float, 1, 0, 0, 0, 2, 0) %loaded
}

define target("spirv.Sampler") @metadata_binding() {
; CHECK-LABEL: define {{.*}} @metadata_binding()
; CHECK: [[HANDLE:%.*]] = call target("spirv.Sampler") @llvm.spv.resource.handlefrombinding.mdname.
; CHECK: ret target("spirv.Sampler") [[HANDLE]]
  %handle = call target("spirv.Sampler") @llvm.spv.resource.handlefrombinding.mdname(i32 0, i32 0, i32 1, i32 0, metadata !"sampler")
  store target("spirv.Sampler") %handle, ptr @sampler
  %loaded = load target("spirv.Sampler"), ptr @sampler
  ret target("spirv.Sampler") %loaded
}

define target("spirv.SignedImage", i32, 1, 0, 0, 0, 2, 0) @metadata_implicit_binding() {
; CHECK-LABEL: define {{.*}} @metadata_implicit_binding()
; CHECK: [[HANDLE:%.*]] = call target("spirv.SignedImage", i32, 1, 0, 0, 0, 2, 0) @llvm.spv.resource.handlefromimplicitbinding.mdname.
; CHECK: ret target("spirv.SignedImage", i32, 1, 0, 0, 0, 2, 0) [[HANDLE]]
  %handle = call target("spirv.SignedImage", i32, 1, 0, 0, 0, 2, 0) @llvm.spv.resource.handlefromimplicitbinding.mdname(i32 0, i32 0, i32 1, i32 0, metadata !"signed")
  store target("spirv.SignedImage", i32, 1, 0, 0, 0, 2, 0) %handle, ptr @signed
  %loaded = load target("spirv.SignedImage", i32, 1, 0, 0, 0, 2, 0), ptr @signed
  ret target("spirv.SignedImage", i32, 1, 0, 0, 0, 2, 0) %loaded
}

declare void @use(target("spirv.VulkanBuffer", i32, 12, 1), target("spirv.VulkanBuffer", i32, 12, 1))
