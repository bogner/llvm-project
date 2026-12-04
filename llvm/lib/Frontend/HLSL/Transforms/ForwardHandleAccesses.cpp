//===- ForwardHandleAccesses.cpp ------------------------------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#include "llvm/Frontend/HLSL/ForwardHandleAccesses.h"
#include "llvm/ADT/DenseMap.h"
#include "llvm/ADT/STLExtras.h"
#include "llvm/ADT/SmallPtrSet.h"
#include "llvm/ADT/SmallVector.h"
#include "llvm/Analysis/AliasAnalysis.h"
#include "llvm/Analysis/Loads.h"
#include "llvm/IR/DiagnosticInfo.h"
#include "llvm/IR/Dominators.h"
#include "llvm/IR/InstrTypes.h"
#include "llvm/IR/Instructions.h"
#include "llvm/IR/IntrinsicInst.h"
#include "llvm/IR/Intrinsics.h"
#include "llvm/IR/Module.h"
#include "llvm/IR/Operator.h"
#include <optional>

#define DEBUG_TYPE "hlsl-forward-handle-accesses"

using namespace llvm;

namespace {

static void diagnoseAmbiguousHandle(IntrinsicInst *NewII,
                                    IntrinsicInst *PrevII) {
  Function *F = NewII->getFunction();
  LLVMContext &Context = F->getParent()->getContext();
  Context.diagnose(DiagnosticInfoGeneric(
      Twine("Handle at \"") + NewII->getName() + "\" overwrites handle at \"" +
      PrevII->getName() + "\""));
}

static void diagnoseUndominatedLoad(LoadInst *LI, IntrinsicInst *Handle) {
  Function *F = LI->getFunction();
  LLVMContext &Context = F->getParent()->getContext();
  Context.diagnose(DiagnosticInfoGeneric(
      LI, Twine("Load at \"") + LI->getName() +
              "\" is not dominated by handle creation at \"" +
              Handle->getName() + "\""));
}

struct HandleAddress {
  Value *Object;
  SmallVector<Value *, 4> Indices;
};

static Value *getStoredPointer(LoadInst *LI, BatchAAResults &AA) {
  BasicBlock::iterator BBI(LI);
  if (Value *Loaded =
          FindAvailableLoadedValue(LI, LI->getParent(), BBI, 0, &AA, nullptr))
    return Loaded;

  // Alias analysis does not yet identify structured allocas as distinct
  // objects. A non-escaping, single-store pointer slot needs no alias query.
  Value *Slot = LI->getPointerOperand();
  if (!isa<StructuredAllocaInst>(Slot) || !LI->isSimple())
    return nullptr;
  StoreInst *Store = nullptr;
  for (User *U : Slot->users()) {
    if (isa<LoadInst>(U))
      continue;
    auto *SI = dyn_cast<StoreInst>(U);
    if (!SI || SI->getPointerOperand() != Slot ||
        SI->getValueOperand() == Slot || Store || !SI->isSimple())
      return nullptr;
    Store = SI;
  }
  if (Store && Store->getParent() == LI->getParent() && Store->comesBefore(LI))
    return Store->getValueOperand();
  return nullptr;
}

static std::optional<HandleAddress> getHandleAddress(Value *Ptr,
                                                     BatchAAResults &AA) {
  if (auto *GV = dyn_cast<GlobalVariable>(Ptr))
    return HandleAddress{GV, {}};
  if (isa<AllocaInst, StructuredAllocaInst>(Ptr))
    return HandleAddress{Ptr, {}};

  Value *Base;
  SmallVector<Value *, 4> Indices;
  if (auto *SGEP = dyn_cast<StructuredGEPInst>(Ptr)) {
    Base = SGEP->getPointerOperand();
    append_range(Indices, SGEP->indices());
  } else if (auto *GEP = dyn_cast<GEPOperator>(Ptr)) {
    auto *Offset = dyn_cast<ConstantInt>(GEP->getOperand(1));
    if (!Offset || !Offset->isZero())
      return std::nullopt;
    Base = GEP->getPointerOperand();
    append_range(Indices, drop_begin(GEP->indices()));
  } else if (isa<BitCastOperator, AddrSpaceCastOperator>(Ptr)) {
    return getHandleAddress(cast<Operator>(Ptr)->getOperand(0), AA);
  } else if (auto *LI = dyn_cast<LoadInst>(Ptr)) {
    if (Value *Loaded = getStoredPointer(LI, AA))
      return getHandleAddress(Loaded, AA);
    return std::nullopt;
  } else {
    return std::nullopt;
  }

  if (any_of(Indices, [](Value *Index) { return !isa<ConstantInt>(Index); }))
    return std::nullopt;

  auto Address = getHandleAddress(Base, AA);
  if (!Address)
    return std::nullopt;
  append_range(Address->Indices, Indices);
  return Address;
}

static void canonicalizeHandleAddress(HandleAddress &Address) {
  // With opaque pointers, ordinary GEPs to the first field may have already
  // folded away. Compare addresses only for loads/stores of the same handle
  // type.
  while (!Address.Indices.empty()) {
    auto *Index = dyn_cast<ConstantInt>(Address.Indices.back());
    if (!Index || !Index->isZero())
      break;
    Address.Indices.pop_back();
  }
  for (Value *&Index : Address.Indices)
    if (auto *CI = dyn_cast<ConstantInt>(Index))
      Index = ConstantInt::get(Type::getInt64Ty(CI->getContext()),
                               CI->getSExtValue());
}

static bool hasKnownLocalUses(Value *Object, BatchAAResults &AA) {
  SmallVector<Value *> Worklist{Object};
  SmallPtrSet<Value *, 16> Visited;
  while (!Worklist.empty()) {
    Value *Ptr = Worklist.pop_back_val();
    if (!Visited.insert(Ptr).second)
      continue;
    for (User *U : Ptr->users()) {
      if (isa<LoadInst, LifetimeIntrinsic>(U))
        continue;
      if (isa<GetElementPtrInst, StructuredGEPInst, BitCastInst,
              AddrSpaceCastInst>(U)) {
        auto Address = getHandleAddress(cast<Value>(U), AA);
        if (!Address || Address->Object != Object)
          return false;
        Worklist.push_back(cast<Value>(U));
        continue;
      }
      auto *SI = dyn_cast<StoreInst>(U);
      if (!SI)
        return false;
      if (SI->getPointerOperand() == Ptr && SI->getValueOperand() != Ptr)
        continue;
      Value *Slot = SI->getPointerOperand();
      if (!isa<AllocaInst, StructuredAllocaInst>(Slot))
        return false;
      for (User *SlotUser : Slot->users()) {
        if (SlotUser == SI || isa<LifetimeIntrinsic>(SlotUser))
          continue;
        auto *LI = dyn_cast<LoadInst>(SlotUser);
        if (!LI)
          return false;
        auto Address = getHandleAddress(LI, AA);
        if (!Address || Address->Object != Object)
          return false;
        Worklist.push_back(LI);
      }
    }
  }
  return true;
}

struct HandleBinding {
  SmallVector<Value *, 4> Indices;
  IntrinsicInst *Handle;
};

using HandleMapTy = DenseMap<Value *, SmallVector<HandleBinding, 1>>;

static void processHandle(IntrinsicInst *II, HandleMapTy &HandleMap,
                          BatchAAResults &AA) {
  for (User *U : II->users())
    if (auto *SI = dyn_cast<StoreInst>(U))
      if (auto Address = getHandleAddress(SI->getPointerOperand(), AA)) {
        canonicalizeHandleAddress(*Address);
        auto &Bindings = HandleMap[Address->Object];
        auto It = find_if(Bindings, [&](const HandleBinding &Binding) {
          return Binding.Indices == Address->Indices;
        });
        if (It == Bindings.end())
          Bindings.push_back({std::move(Address->Indices), II});
        else if (It->Handle != II) {
          if (isa<GlobalVariable>(Address->Object))
            diagnoseAmbiguousHandle(II, It->Handle);
          else
            It->Handle = nullptr;
        }
      }
}

} // namespace

bool llvm::hlsl::detail::forwardHandleAccesses(
    Function &F, DominatorTree &DT, AAResults &AAR,
    ArrayRef<IntrinsicInst *> HandleCreations, ArrayRef<LoadInst *> Loads) {
  bool Changed = false;
  BatchAAResults AA(AAR);

  HandleMapTy HandleMap;
  SmallVector<StoreInst *> HandleStores;
  DenseMap<Value *, bool> KnownLocalUses;
  DenseMap<AllocaInst *, SmallVector<IntrinsicInst *>> LifeTimeIntrinsicMap;
  for (IntrinsicInst *II : HandleCreations)
    processHandle(II, HandleMap, AA);
  for (BasicBlock &BB : F)
    for (Instruction &Inst : BB) {
      if (auto *II = dyn_cast<LifetimeIntrinsic>(&Inst))
        if (auto *Alloca = dyn_cast<AllocaInst>(II->getArgOperand(0)))
          LifeTimeIntrinsicMap[Alloca].push_back(II);
      if (auto *SI = dyn_cast<StoreInst>(&Inst))
        HandleStores.push_back(SI);
    }

  for (LoadInst *LI : Loads) {
    Value *V = LI->getPointerOperand();
    auto Address = getHandleAddress(V, AA);
    auto *GV = Address ? dyn_cast<GlobalVariable>(Address->Object) : nullptr;

    // If we didn't find the global, we may need to walk through a level of
    // indirection. This generally happens at -O0.
    if (!GV) {
      if (auto *NestedLI = dyn_cast<LoadInst>(V)) {
        BasicBlock::iterator BBI(NestedLI);
        Value *Loaded = FindAvailableLoadedValue(
            NestedLI, NestedLI->getParent(), BBI, 0, &AA, nullptr);
        GV = dyn_cast_or_null<GlobalVariable>(Loaded);
      } else if (auto *NestedAlloca = dyn_cast<AllocaInst>(V)) {

        for (auto *User : NestedAlloca->users()) {
          auto *Store = dyn_cast<StoreInst>(User);
          if (!Store)
            continue;

          Value *StoredVal = Store->getValueOperand();
          if (!StoredVal)
            continue;

          // Try direct global match
          GV = dyn_cast<GlobalVariable>(StoredVal);
          if (GV)
            break;

          // If it's a load, check its source
          if (auto *Load = dyn_cast<LoadInst>(StoredVal)) {
            GV = dyn_cast<GlobalVariable>(Load->getPointerOperand());
            if (GV)
              break;

            // If loading from an unmodified stack copy of the global, reuse the
            // global's value. Note: we are just repeating what we are doing for
            // the load case for the alloca store pattern.
            BasicBlock::iterator BBI(Load);
            Value *Loaded = FindAvailableLoadedValue(Load, Load->getParent(),
                                                     BBI, 0, &AA, nullptr);
            GV = dyn_cast<GlobalVariable>(Loaded);
            if (GV)
              break;
          }
        }
      }
    }

    if (GV && (!Address || Address->Object != GV))
      Address = HandleAddress{GV, {}};
    IntrinsicInst *Handle = nullptr;
    BasicBlock::iterator BBI(LI);
    if (Value *Available =
            FindAvailableLoadedValue(LI, LI->getParent(), BBI, 0, &AA, nullptr))
      Handle = dyn_cast<IntrinsicInst>(Available);
    bool AvailableInBlock = Handle != nullptr;
    if (Address) {
      canonicalizeHandleAddress(*Address);
      if (auto It = HandleMap.find(Address->Object);
          !Handle && It != HandleMap.end())
        for (const HandleBinding &Binding : It->second)
          if (Binding.Handle && Binding.Indices == Address->Indices &&
              Binding.Handle->getType() == LI->getType()) {
            Handle = Binding.Handle;
            break;
          }
    }
    if (Handle && Address && !isa<GlobalVariable>(Address->Object) &&
        !AvailableInBlock) {
      auto [It, Inserted] = KnownLocalUses.try_emplace(Address->Object, false);
      if (Inserted)
        It->second = hasKnownLocalUses(Address->Object, AA);
      bool DominatingStore = false;
      for (StoreInst *SI : HandleStores) {
        auto StoredAddress = getHandleAddress(SI->getPointerOperand(), AA);
        if (!StoredAddress || StoredAddress->Object != Address->Object)
          continue;
        canonicalizeHandleAddress(*StoredAddress);
        if (StoredAddress->Indices != Address->Indices &&
            !SI->getValueOperand()->getType()->isAggregateType())
          continue;
        Value *Stored = SI->getValueOperand();
        if (Stored != Handle && !isa<PoisonValue>(Stored)) {
          Handle = nullptr;
          break;
        }
        DominatingStore |= Stored == Handle && DT.dominates(SI, LI);
      }
      if (!DominatingStore || !It->second)
        Handle = nullptr;
    }
    // Resource parameters and globals initialized in another function may not
    // have a local handle definition, particularly when compiling libraries.
    if (!Handle)
      continue;

    if (!DT.dominates(Handle, LI)) {
      diagnoseUndominatedLoad(LI, Handle);
      continue;
    }

    if (auto *Alloca = dyn_cast<AllocaInst>(V))
      if (auto It = LifeTimeIntrinsicMap.find(Alloca);
          It != LifeTimeIntrinsicMap.end()) {
        for (IntrinsicInst *II : It->second)
          II->eraseFromParent();
        LifeTimeIntrinsicMap.erase(It);
      }

    LLVM_DEBUG(dbgs() << "Replacing uses of " << V->getName() << " at "
                      << LI->getName() << " with " << Handle->getName()
                      << "\n");
    LI->replaceAllUsesWith(Handle);
    LI->eraseFromParent();
    processHandle(Handle, HandleMap, AA);
    Changed = true;
  }

  return Changed;
}
