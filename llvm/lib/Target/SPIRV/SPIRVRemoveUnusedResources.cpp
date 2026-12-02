//===- SPIRVRemoveUnusedResources.cpp - Remove unused resources ----------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// \file Pass for removing unused resources and their associated
// global variables
//
//===----------------------------------------------------------------------===//

#include "SPIRV.h"
#include "SPIRVSubtarget.h"
#include "llvm/ADT/STLExtras.h"
#include "llvm/ADT/SetVector.h"
#include "llvm/ADT/SmallVector.h"
#include "llvm/IR/GlobalVariable.h"
#include "llvm/IR/InstIterator.h"
#include "llvm/IR/Instructions.h"
#include "llvm/IR/IntrinsicInst.h"
#include "llvm/IR/IntrinsicsSPIRV.h"
#include "llvm/IR/Module.h"
#include "llvm/Pass.h"

#define DEBUG_TYPE "spirv-remove-unused-resources"

using namespace llvm;

static bool
collectDeadResourceUsers(GlobalVariable *GV,
                         SmallVectorImpl<Instruction *> &DeadInstructions) {
  SmallVector<Value *> Worklist{GV};
  while (!Worklist.empty()) {
    Value *Ptr = Worklist.pop_back_val();
    for (User *U : Ptr->users()) {
      if (auto *SGEP = dyn_cast<StructuredGEPInst>(U)) {
        Worklist.push_back(SGEP);
      } else if (auto *SI = dyn_cast<StoreInst>(U)) {
        if (!SI->isSimple() || SI->getPointerOperand() != Ptr ||
            SI->getValueOperand() == Ptr)
          return false;
      } else {
        return false;
      }
      DeadInstructions.push_back(cast<Instruction>(U));
    }
  }
  return true;
}

static bool removeUnusedResources(Module &M) {
  if (!M.getContext()
           .getLibraryOptions()
           .get<SPIRVOptions>()
           .enable_remove_unused_resources)
    return false;

  SmallVector<IntrinsicInst *> Handles;
  SmallVector<IntrinsicInst *> CounterHandles;
  SmallSetVector<GlobalVariable *, 4> ResourceGlobals;

  for (Function &F : M) {
    for (Instruction &I : instructions(F)) {
      if (auto *II = dyn_cast<IntrinsicInst>(&I)) {
        switch (II->getIntrinsicID()) {
        default:
          continue;
        case Intrinsic::spv_resource_handlefrombinding_mdname:
        case Intrinsic::spv_resource_handlefromimplicitbinding_mdname:
          Handles.push_back(II);
          break;
        case Intrinsic::spv_resource_counterhandlefrombinding:
        case Intrinsic::spv_resource_counterhandlefromimplicitbinding:
          CounterHandles.push_back(II);
          break;
        }
      }
    }
  }

  for (IntrinsicInst *Handle : concat<IntrinsicInst *>(Handles, CounterHandles))
    for (User *U : Handle->users()) {
      auto *SI = dyn_cast<StoreInst>(U);
      if (!SI || SI->getValueOperand() != Handle)
        continue;
      Value *Ptr = SI->getPointerOperand();
      while (auto *SGEP = dyn_cast<StructuredGEPInst>(Ptr))
        Ptr = SGEP->getPointerOperand();
      if (auto *GV = dyn_cast<GlobalVariable>(Ptr))
        if (GV->hasLocalLinkage())
          ResourceGlobals.insert(GV);
    }

  bool Changed = false;
  for (GlobalVariable *GV : ResourceGlobals) {
    SmallVector<Instruction *> DeadInstructions;
    if (!collectDeadResourceUsers(GV, DeadInstructions))
      continue;

    for (Instruction *I : reverse(DeadInstructions))
      I->eraseFromParent();
    GV->eraseFromParent();
    Changed = true;
  }

  auto VisitHandle = [&](Instruction *Handle) {
    if (Handle->use_empty()) {
      Handle->eraseFromParent();
      Changed = true;
    }
  };

  // Visit implicit counters first since they may use other handles
  // that are otherwise dead
  for (auto *Counter : CounterHandles)
    VisitHandle(Counter);
  for (auto *Handle : Handles)
    VisitHandle(Handle);

  return Changed;
}

PreservedAnalyses
SPIRVRemoveUnusedResourcesPass::run(Module &M, ModuleAnalysisManager &AM) {
  return removeUnusedResources(M) ? PreservedAnalyses::none()
                                  : PreservedAnalyses::all();
}

namespace {
class SPIRVRemoveUnusedResourcesLegacy : public ModulePass {
public:
  SPIRVRemoveUnusedResourcesLegacy() : ModulePass(ID) {}

  bool runOnModule(Module &M) override { return removeUnusedResources(M); }

  StringRef getPassName() const override {
    return "SPIRV Remove Unused Resources";
  }

  static char ID;
};
char SPIRVRemoveUnusedResourcesLegacy::ID = 0;
} // namespace

INITIALIZE_PASS(SPIRVRemoveUnusedResourcesLegacy, DEBUG_TYPE,
                "SPIRV Remove Unused Resources", false, false)

ModulePass *llvm::createSPIRVRemoveUnusedResourcesLegacyPass() {
  return new SPIRVRemoveUnusedResourcesLegacy();
}
