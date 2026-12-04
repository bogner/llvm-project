//===- DXILForwardHandleAccesses.cpp --------------------------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#include "DirectX.h"
#include "llvm/Analysis/AliasAnalysis.h"
#include "llvm/Analysis/DXILResource.h"
#include "llvm/Frontend/HLSL/ForwardHandleAccesses.h"
#include "llvm/IR/Dominators.h"
#include "llvm/IR/IntrinsicsDirectX.h"
#include "llvm/InitializePasses.h"
#include "llvm/Pass.h"

using namespace llvm;

namespace {
class DXILForwardHandleAccesses
    : public hlsl::ForwardHandleAccesses<DXILForwardHandleAccesses> {
public:
  static bool isResourceHandleType(Type *Ty) {
    return isa<dxil::AnyResourceExtType>(Ty);
  }

  static bool isHandleCreation(const IntrinsicInst *II) {
    switch (II->getIntrinsicID()) {
    case Intrinsic::dx_resource_handlefrombinding:
    case Intrinsic::dx_resource_handlefromimplicitbinding:
    case Intrinsic::dx_resource_handlefromheap:
      return true;
    default:
      return false;
    }
  }
};

class DXILForwardHandleAccessesLegacy : public FunctionPass {
public:
  static char ID;

  DXILForwardHandleAccessesLegacy() : FunctionPass(ID) {
    initializeDXILForwardHandleAccessesLegacyPass(
        *PassRegistry::getPassRegistry());
  }

  bool runOnFunction(Function &F) override {
    return DXILForwardHandleAccesses().run(
        F, getAnalysis<DominatorTreeWrapperPass>().getDomTree(),
        getAnalysis<AAResultsWrapperPass>().getAAResults());
  }

  StringRef getPassName() const override {
    return "DXIL Forward Handle Accesses";
  }

  void getAnalysisUsage(AnalysisUsage &AU) const override {
    AU.addRequired<DominatorTreeWrapperPass>();
    AU.addRequired<AAResultsWrapperPass>();
  }
};
} // namespace

char DXILForwardHandleAccessesLegacy::ID = 0;

INITIALIZE_PASS_BEGIN(DXILForwardHandleAccessesLegacy,
                      "dxil-forward-handle-accesses",
                      "DXIL Forward Handle Accesses", false, false)
INITIALIZE_PASS_DEPENDENCY(DominatorTreeWrapperPass)
INITIALIZE_PASS_DEPENDENCY(AAResultsWrapperPass)
INITIALIZE_PASS_END(DXILForwardHandleAccessesLegacy,
                    "dxil-forward-handle-accesses",
                    "DXIL Forward Handle Accesses", false, false)

FunctionPass *llvm::createDXILForwardHandleAccessesLegacyPass() {
  return new DXILForwardHandleAccessesLegacy();
}

PreservedAnalyses
DXILForwardHandleAccessesPass::run(Function &F, FunctionAnalysisManager &AM) {
  if (!DXILForwardHandleAccesses().run(F,
                                       AM.getResult<DominatorTreeAnalysis>(F),
                                       AM.getResult<AAManager>(F)))
    return PreservedAnalyses::all();
  return PreservedAnalyses::none();
}
