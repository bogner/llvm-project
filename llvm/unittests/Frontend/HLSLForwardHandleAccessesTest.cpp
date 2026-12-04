//===- HLSLForwardHandleAccessesTest.cpp - Handle forwarding tests
//----------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#include "llvm/Analysis/AliasAnalysis.h"
#include "llvm/Analysis/AssumptionCache.h"
#include "llvm/Analysis/BasicAliasAnalysis.h"
#include "llvm/Analysis/TargetLibraryInfo.h"
#include "llvm/AsmParser/Parser.h"
#include "llvm/Frontend/HLSL/ForwardHandleAccesses.h"
#include "llvm/IR/DiagnosticInfo.h"
#include "llvm/IR/DiagnosticPrinter.h"
#include "llvm/IR/Dominators.h"
#include "llvm/IR/LLVMContext.h"
#include "llvm/IR/Module.h"
#include "llvm/IR/Verifier.h"
#include "llvm/Support/SourceMgr.h"
#include "gtest/gtest.h"

using namespace llvm;

namespace {

// Model handles using i32 and ssa.copy so no target-specific IR is needed.
class TestForwardHandleAccesses
    : public hlsl::ForwardHandleAccesses<TestForwardHandleAccesses> {
public:
  static bool isResourceHandleType(Type *Ty) { return Ty->isIntegerTy(32); }
  static bool isHandleCreation(const IntrinsicInst *II) {
    return II->getIntrinsicID() == Intrinsic::ssa_copy &&
           isResourceHandleType(II->getType());
  }
};

class HLSLForwardHandleAccessesTest : public testing::Test {
protected:
  LLVMContext Context;
  std::unique_ptr<Module> M;
  Function *F = nullptr;
  SmallVector<std::string> Diagnostics;

  HLSLForwardHandleAccessesTest() {
    Context.setDiagnosticHandlerCallBack(
        [](const DiagnosticInfo *DI, void *Opaque) {
          auto *Test = static_cast<HLSLForwardHandleAccessesTest *>(Opaque);
          std::string Message;
          raw_string_ostream OS(Message);
          DiagnosticPrinterRawOStream Printer(OS);
          DI->print(Printer);
          Test->Diagnostics.push_back(std::move(Message));
        },
        this);
  }

  bool parse(StringRef IR) {
    SMDiagnostic Error;
    M = parseAssemblyString(
        (Twine("declare i32 @llvm.ssa.copy.i32(i32)\n") + IR).str(), Error,
        Context);
    if (!M) {
      Error.print("HLSLForwardHandleAccessesTest", errs());
      return false;
    }
    F = M->getFunction("f");
    return F && !verifyModule(*M, &errs());
  }

  Instruction *find(StringRef Name) {
    for (Instruction &I : instructions(F))
      if (I.getName() == Name)
        return &I;
    return nullptr;
  }

  Value *returnedValue() {
    return cast<ReturnInst>(F->back().getTerminator())->getReturnValue();
  }

  bool run() {
    DominatorTree DT(*F);
    AssumptionCache AC(*F);
    TargetLibraryInfoImpl TLII(M->getTargetTriple());
    TargetLibraryInfo TLI(TLII);
    BasicAAResult BAA(M->getDataLayout(), *F, TLI, AC, &DT);
    AAResults AA(TLI);
    AA.addAAResult(BAA);
    bool Changed = TestForwardHandleAccesses().run(*F, DT, AA);
    EXPECT_FALSE(verifyModule(*M, &errs()));
    return Changed;
  }
};

TEST_F(HLSLForwardHandleAccessesTest, Global) {
  ASSERT_TRUE(parse(R"(
    @resource = internal global i32 poison
    define i32 @f(i32 %binding) {
      %handle = call i32 @llvm.ssa.copy.i32(i32 %binding)
      store i32 %handle, ptr @resource
      br label %body
    body:
      %loaded = load i32, ptr @resource
      ret i32 %loaded
    }
  )"));
  Value *Handle = find("handle");
  EXPECT_TRUE(run());
  EXPECT_EQ(returnedValue(), Handle);
  EXPECT_EQ(find("loaded"), nullptr);
}

TEST_F(HLSLForwardHandleAccessesTest, Local) {
  ASSERT_TRUE(parse(R"(
    define i32 @f(i32 %binding) {
      %slot = alloca i32
      %handle = call i32 @llvm.ssa.copy.i32(i32 %binding)
      store i32 %handle, ptr %slot
      %loaded = load i32, ptr %slot
      ret i32 %loaded
    }
  )"));
  Value *Handle = find("handle");
  EXPECT_TRUE(run());
  EXPECT_EQ(returnedValue(), Handle);
  EXPECT_EQ(find("loaded"), nullptr);
}

TEST_F(HLSLForwardHandleAccessesTest, NestedFieldPaths) {
  ASSERT_TRUE(parse(R"(
    %Pair = type { i32, i32 }
    %Root = type { [2 x %Pair] }
    @resource = internal global %Root poison
    define i32 @f(i32 %a, i32 %b) {
      %first = call i32 @llvm.ssa.copy.i32(i32 %a)
      %second = call i32 @llvm.ssa.copy.i32(i32 %b)
      %array = call ptr (ptr, ...) @llvm.structured.gep.p0(ptr elementtype(%Root) @resource, i32 0)
      %element = call ptr (ptr, ...) @llvm.structured.gep.p0(ptr elementtype([2 x %Pair]) %array, i32 1)
      %first.addr = call ptr (ptr, ...) @llvm.structured.gep.p0(ptr elementtype(%Pair) %element, i32 0)
      store i32 %first, ptr %first.addr
      store i32 %second, ptr getelementptr (%Root, ptr @resource, i64 0, i32 0, i64 1, i32 1)
      %first.load.addr = call ptr (ptr, ...) @llvm.structured.gep.p0(ptr elementtype(%Root) @resource, i32 0, i64 1, i32 0)
      %second.load.addr = call ptr (ptr, ...) @llvm.structured.gep.p0(ptr elementtype(%Root) @resource, i32 0, i64 1, i32 1)
      %loaded.first = load i32, ptr %first.load.addr
      %loaded.second = load i32, ptr %second.load.addr
      %sum = add i32 %loaded.first, %loaded.second
      ret i32 %sum
    }
  )"));
  Value *First = find("first");
  Value *Second = find("second");
  EXPECT_TRUE(run());
  auto *Sum = cast<BinaryOperator>(returnedValue());
  EXPECT_EQ(Sum->getOperand(0), First);
  EXPECT_EQ(Sum->getOperand(1), Second);
}

TEST_F(HLSLForwardHandleAccessesTest, IndirectGlobal) {
  ASSERT_TRUE(parse(R"(
    @resource = internal global i32 poison
    define i32 @f(i32 %binding) {
      %address = alloca ptr
      %handle = call i32 @llvm.ssa.copy.i32(i32 %binding)
      store i32 %handle, ptr @resource
      store ptr @resource, ptr %address
      %pointer = load ptr, ptr %address
      %loaded = load i32, ptr %pointer
      ret i32 %loaded
    }
  )"));
  Value *Handle = find("handle");
  EXPECT_TRUE(run());
  EXPECT_EQ(returnedValue(), Handle);
}

TEST_F(HLSLForwardHandleAccessesTest, LocalCopyAndLifetimes) {
  ASSERT_TRUE(parse(R"(
    @resource = internal global i32 poison
    define i32 @f(i32 %binding) {
      %slot = alloca i32
      %handle = call i32 @llvm.ssa.copy.i32(i32 %binding)
      store i32 %handle, ptr @resource
      %loaded = load i32, ptr @resource
      call void @llvm.lifetime.start.p0(ptr %slot)
      store i32 %loaded, ptr %slot
      %copied = load i32, ptr %slot
      call void @llvm.lifetime.end.p0(ptr %slot)
      ret i32 %copied
    }
  )"));
  Value *Handle = find("handle");
  EXPECT_TRUE(run());
  EXPECT_EQ(returnedValue(), Handle);
  EXPECT_EQ(find("loaded"), nullptr);
  EXPECT_EQ(find("copied"), nullptr);
  for (Instruction &I : instructions(F))
    EXPECT_FALSE(isa<LifetimeIntrinsic>(I));
}

TEST_F(HLSLForwardHandleAccessesTest, StructuredPointerSlot) {
  ASSERT_TRUE(parse(R"(
    %Wrapper = type { i32 }
    define i32 @f(i32 %binding) {
      %object = call elementtype(%Wrapper) ptr @llvm.structured.alloca.p0()
      %address = call elementtype(ptr) ptr @llvm.structured.alloca.p0()
      store ptr %object, ptr %address
      %handle = call i32 @llvm.ssa.copy.i32(i32 %binding)
      %field = call ptr (ptr, ...) @llvm.structured.gep.p0(ptr elementtype(%Wrapper) %object, i32 0)
      store i32 %handle, ptr %field
      %pointer = load ptr, ptr %address
      %load.field = call ptr (ptr, ...) @llvm.structured.gep.p0(ptr elementtype(%Wrapper) %pointer, i32 0)
      %loaded = load i32, ptr %load.field
      ret i32 %loaded
    }
  )"));
  Value *Handle = find("handle");
  EXPECT_TRUE(run());
  EXPECT_EQ(returnedValue(), Handle);
}

TEST_F(HLSLForwardHandleAccessesTest, Reassignment) {
  ASSERT_TRUE(parse(R"(
    declare void @use(i32)
    define i32 @f(i32 %a, i32 %b) {
      %slot = alloca i32
      %first = call i32 @llvm.ssa.copy.i32(i32 %a)
      %second = call i32 @llvm.ssa.copy.i32(i32 %b)
      store i32 %first, ptr %slot
      %loaded.first = load i32, ptr %slot
      call void @use(i32 %loaded.first)
      store i32 %second, ptr %slot
      %loaded.second = load i32, ptr %slot
      ret i32 %loaded.second
    }
  )"));
  Value *First = find("first");
  Value *Second = find("second");
  EXPECT_TRUE(run());
  EXPECT_EQ(returnedValue(), Second);
  for (Instruction &I : instructions(F))
    if (auto *Call = dyn_cast<CallInst>(&I))
      if (Call->getCalledFunction()->getName() == "use")
        EXPECT_EQ(Call->getArgOperand(0), First);
  EXPECT_TRUE(Diagnostics.empty());
}

TEST_F(HLSLForwardHandleAccessesTest, UnresolvedGlobal) {
  ASSERT_TRUE(parse(R"(
    @resource = internal global i32 poison
    define i32 @f() {
      %loaded = load i32, ptr @resource
      ret i32 %loaded
    }
  )"));
  Value *Loaded = find("loaded");
  EXPECT_FALSE(run());
  EXPECT_EQ(returnedValue(), Loaded);
  EXPECT_TRUE(Diagnostics.empty());
}

TEST_F(HLSLForwardHandleAccessesTest, ResourceParameter) {
  ASSERT_TRUE(parse(R"(
    define i32 @f(ptr %resource) {
      %loaded = load i32, ptr %resource
      ret i32 %loaded
    }
  )"));
  Value *Loaded = find("loaded");
  EXPECT_FALSE(run());
  EXPECT_EQ(returnedValue(), Loaded);
  EXPECT_TRUE(Diagnostics.empty());
}

TEST_F(HLSLForwardHandleAccessesTest, OtherType) {
  ASSERT_TRUE(parse(R"(
    declare i64 @llvm.ssa.copy.i64(i64)
    @resource = internal global i64 poison
    define i64 @f(i64 %binding) {
      %handle = call i64 @llvm.ssa.copy.i64(i64 %binding)
      store i64 %handle, ptr @resource
      %loaded = load i64, ptr @resource
      ret i64 %loaded
    }
  )"));
  Value *Loaded = find("loaded");
  EXPECT_FALSE(run());
  EXPECT_EQ(returnedValue(), Loaded);
}

TEST_F(HLSLForwardHandleAccessesTest, OtherIntrinsic) {
  ASSERT_TRUE(parse(R"(
    @resource = internal global i32 poison
    define i32 @f(i32 %binding) {
      %value = call i32 @llvm.bswap.i32(i32 %binding)
      store i32 %value, ptr @resource
      br label %body
    body:
      %loaded = load i32, ptr @resource
      ret i32 %loaded
    }
  )"));
  Value *Loaded = find("loaded");
  EXPECT_FALSE(run());
  EXPECT_EQ(returnedValue(), Loaded);
}

TEST_F(HLSLForwardHandleAccessesTest, ConditionalStore) {
  ASSERT_TRUE(parse(R"(
    define i32 @f(i1 %condition, i32 %binding) {
      %slot = alloca i32
      %handle = call i32 @llvm.ssa.copy.i32(i32 %binding)
      br i1 %condition, label %init, label %exit
    init:
      store i32 %handle, ptr %slot
      br label %exit
    exit:
      %loaded = load i32, ptr %slot
      ret i32 %loaded
    }
  )"));
  Value *Loaded = find("loaded");
  EXPECT_FALSE(run());
  EXPECT_EQ(returnedValue(), Loaded);
}

TEST_F(HLSLForwardHandleAccessesTest, EscapedLocal) {
  ASSERT_TRUE(parse(R"(
    declare void @clobber(ptr)
    define i32 @f(i32 %binding) {
      %slot = alloca i32
      %handle = call i32 @llvm.ssa.copy.i32(i32 %binding)
      store i32 %handle, ptr %slot
      call void @clobber(ptr %slot)
      %loaded = load i32, ptr %slot
      ret i32 %loaded
    }
  )"));
  Value *Loaded = find("loaded");
  EXPECT_FALSE(run());
  EXPECT_EQ(returnedValue(), Loaded);
}

TEST_F(HLSLForwardHandleAccessesTest, VolatileLoad) {
  ASSERT_TRUE(parse(R"(
    define i32 @f(i32 %binding) {
      %slot = alloca i32
      %handle = call i32 @llvm.ssa.copy.i32(i32 %binding)
      store i32 %handle, ptr %slot
      %loaded = load volatile i32, ptr %slot
      ret i32 %loaded
    }
  )"));
  Value *Loaded = find("loaded");
  EXPECT_FALSE(run());
  EXPECT_EQ(returnedValue(), Loaded);
}

TEST_F(HLSLForwardHandleAccessesTest, AmbiguousGlobal) {
  ASSERT_TRUE(parse(R"(
    @resource = internal global i32 poison
    define void @f(i32 %a, i32 %b) {
      %first = call i32 @llvm.ssa.copy.i32(i32 %a)
      store i32 %first, ptr @resource
      %second = call i32 @llvm.ssa.copy.i32(i32 %b)
      store i32 %second, ptr @resource
      ret void
    }
  )"));
  run();
  ASSERT_EQ(Diagnostics.size(), 1u);
  EXPECT_EQ(Diagnostics[0],
            "Handle at \"second\" overwrites handle at \"first\"");
}

TEST_F(HLSLForwardHandleAccessesTest, UndominatedCreation) {
  ASSERT_TRUE(parse(R"(
    @resource = internal global i32 poison
    define i32 @f(i32 %binding) {
      %loaded = load i32, ptr @resource
      %handle = call i32 @llvm.ssa.copy.i32(i32 %binding)
      store i32 %handle, ptr @resource
      ret i32 %loaded
    }
  )"));
  Value *Loaded = find("loaded");
  EXPECT_FALSE(run());
  EXPECT_EQ(returnedValue(), Loaded);
  ASSERT_EQ(Diagnostics.size(), 1u);
  EXPECT_EQ(
      Diagnostics[0],
      "Load at \"loaded\" is not dominated by handle creation at \"handle\"");
}

} // namespace
