// REQUIRES: directx-registered-target || spirv-registered-target
// RUN: %if directx-registered-target %{ %clang_cc1 -triple dxil-pc-shadermodel6.6-compute -finclude-default-header -O0 -emit-llvm -o - %s | FileCheck %s --check-prefix=DXIL --implicit-check-not="load target(" %}
// RUN: %if directx-registered-target %{ %clang_cc1 -triple dxil-pc-shadermodel6.6-compute -finclude-default-header -O2 -emit-llvm -o - %s | FileCheck %s --check-prefix=DXIL --implicit-check-not="load target(" %}
// RUN: %if spirv-registered-target %{ %clang_cc1 -triple spirv-unknown-vulkan1.3-compute -finclude-default-header -O0 -emit-llvm -o - %s | FileCheck %s --check-prefix=SPV --implicit-check-not="load target(" %}
// RUN: %if spirv-registered-target %{ %clang_cc1 -triple spirv-unknown-vulkan1.3-compute -finclude-default-header -O2 -emit-llvm -o - %s | FileCheck %s --check-prefix=SPV --implicit-check-not="load target(" %}
// RUN: %if spirv-registered-target %{ %clang_cc1 -triple spirv-unknown-vulkan1.3-compute -finclude-default-header -fexperimental-logical-pointer -O0 -emit-llvm -o - %s | FileCheck %s --check-prefix=SPV --implicit-check-not="load target(" %}
// RUN: %if spirv-registered-target %{ %clang_cc1 -triple spirv-unknown-vulkan1.3-compute -finclude-default-header -fexperimental-logical-pointer -O2 -emit-llvm -o - %s | FileCheck %s --check-prefix=SPV --implicit-check-not="load target(" %}

RWStructuredBuffer<float> Output : register(u0);

// DXIL: [[HANDLE:%.*]] = {{.*}}call target("dx.RawBuffer", float, 1, 0) @llvm.dx.resource.handlefrombinding
// DXIL: @llvm.dx.resource.getpointer{{.*}}(target("dx.RawBuffer", float, 1, 0) [[HANDLE]],
// SPV: [[HANDLE:%.*]] = {{.*}}call target("spirv.VulkanBuffer", [0 x float], 12, 1) @llvm.spv.resource.handlefrombinding
// SPV: @llvm.spv.resource.getpointer{{.*}}(target("spirv.VulkanBuffer", [0 x float], 12, 1) [[HANDLE]],
[numthreads(1, 1, 1)]
void main() {
  Output[0] = 1.0;
}
