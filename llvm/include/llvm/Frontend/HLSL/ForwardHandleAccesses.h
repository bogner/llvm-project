//===- ForwardHandleAccesses.h - Forward resource handles --------*- C++
//-*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#ifndef LLVM_FRONTEND_HLSL_FORWARDHANDLEACCESSES_H
#define LLVM_FRONTEND_HLSL_FORWARDHANDLEACCESSES_H

#include "llvm/ADT/ArrayRef.h"
#include "llvm/ADT/SmallVector.h"
#include "llvm/IR/InstIterator.h"
#include "llvm/IR/IntrinsicInst.h"
#include "llvm/Support/Compiler.h"

namespace llvm {
class AAResults;
class DominatorTree;

namespace hlsl {
namespace detail {
LLVM_ABI bool forwardHandleAccesses(Function &F, DominatorTree &DT,
                                    AAResults &AA,
                                    ArrayRef<IntrinsicInst *> HandleCreations,
                                    ArrayRef<LoadInst *> Loads);
} // namespace detail

/// Forward resource handle loads to locally visible creation intrinsics.
/// DerivedT supplies isResourceHandleType(Type *) and
/// isHandleCreation(const IntrinsicInst *) to recognize its backend's handles.
template <typename DerivedT> class ForwardHandleAccesses {
public:
  bool run(Function &F, DominatorTree &DT, AAResults &AA) {
    auto &Derived = static_cast<DerivedT &>(*this);
    SmallVector<IntrinsicInst *> HandleCreations;
    SmallVector<LoadInst *> Loads;
    for (Instruction &I : instructions(F)) {
      if (auto *II = dyn_cast<IntrinsicInst>(&I)) {
        if (Derived.isHandleCreation(II))
          HandleCreations.push_back(II);
      } else if (auto *LI = dyn_cast<LoadInst>(&I)) {
        if (LI->isSimple() && Derived.isResourceHandleType(LI->getType()))
          Loads.push_back(LI);
      }
    }
    return detail::forwardHandleAccesses(F, DT, AA, HandleCreations, Loads);
  }
};

} // namespace hlsl
} // namespace llvm

#endif // LLVM_FRONTEND_HLSL_FORWARDHANDLEACCESSES_H
