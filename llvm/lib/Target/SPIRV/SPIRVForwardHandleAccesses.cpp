//===- SPIRVForwardHandleAccesses.cpp -------------------------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#include "SPIRV.h"
#include "llvm/Analysis/AliasAnalysis.h"
#include "llvm/Frontend/HLSL/ForwardHandleAccesses.h"
#include "llvm/IR/Dominators.h"
#include "llvm/IR/IntrinsicsSPIRV.h"

using namespace llvm;

namespace {
class SPIRVForwardHandleAccesses
    : public hlsl::ForwardHandleAccesses<SPIRVForwardHandleAccesses> {
public:
  static bool isResourceHandleType(Type *Ty) {
    auto *ExtTy = dyn_cast<TargetExtType>(Ty);
    if (!ExtTy)
      return false;
    StringRef Name = ExtTy->getName();
    return Name == "spirv.Image" || Name == "spirv.SignedImage" ||
           Name == "spirv.Sampler" || Name == "spirv.VulkanBuffer";
  }

  static bool isHandleCreation(const IntrinsicInst *II) {
    switch (II->getIntrinsicID()) {
    case Intrinsic::spv_resource_handlefrombinding:
    case Intrinsic::spv_resource_handlefrombinding_mdname:
    case Intrinsic::spv_resource_handlefromimplicitbinding:
    case Intrinsic::spv_resource_handlefromimplicitbinding_mdname:
    case Intrinsic::spv_resource_counterhandlefrombinding:
    case Intrinsic::spv_resource_counterhandlefromimplicitbinding:
    case Intrinsic::spv_resource_handlefromheap:
    case Intrinsic::spv_resource_counterhandlefromheap:
      return true;
    default:
      return false;
    }
  }
};
} // namespace

PreservedAnalyses
SPIRVForwardHandleAccessesPass::run(Function &F, FunctionAnalysisManager &AM) {
  if (!SPIRVForwardHandleAccesses().run(F,
                                        AM.getResult<DominatorTreeAnalysis>(F),
                                        AM.getResult<AAManager>(F)))
    return PreservedAnalyses::all();
  return PreservedAnalyses::none();
}
