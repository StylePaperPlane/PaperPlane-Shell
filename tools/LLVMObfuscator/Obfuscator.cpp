#include "llvm/ADT/DenseMap.h"
#include "llvm/ADT/DenseSet.h"
#include "llvm/ADT/SmallVector.h"
#include "llvm/IR/BasicBlock.h"
#include "llvm/IR/Constants.h"
#include "llvm/IR/DerivedTypes.h"
#include "llvm/IR/Function.h"
#include "llvm/IR/GlobalVariable.h"
#include "llvm/IR/IRBuilder.h"
#include "llvm/IR/InstIterator.h"
#include "llvm/IR/Instructions.h"
#include "llvm/IR/IntrinsicInst.h"
#include "llvm/IR/Module.h"
#include "llvm/Passes/PassBuilder.h"
#include "llvm/Passes/PassPlugin.h"
#include "llvm/Transforms/Utils/BasicBlockUtils.h"
#include "llvm/Transforms/Utils/ModuleUtils.h"

using namespace llvm;

namespace {

constexpr StringLiteral OpaqueZeroName("__rpc_obf_opaque_zero");
constexpr StringLiteral OpaqueScratchName("__rpc_obf_opaque_scratch");
constexpr StringLiteral ModuleMarkerName("__rpc_obf_module_marker");
constexpr unsigned MaxFlattenedBlocks = 768;

bool HasUnsupportedControlFlow(const Function &F) {
  if (F.hasPersonalityFn()) {
    return true;
  }

  for (const BasicBlock &BB : F) {
    if (BB.isEHPad()) {
      return true;
    }

    const Instruction *Terminator = BB.getTerminator();
    if (!isa<BranchInst>(Terminator) && !isa<SwitchInst>(Terminator) &&
        !isa<ReturnInst>(Terminator) && !isa<UnreachableInst>(Terminator)) {
      return true;
    }

    for (const Instruction &I : BB) {
      if (isa<LandingPadInst>(I) || isa<CatchPadInst>(I) ||
          isa<CleanupPadInst>(I) || isa<ResumeInst>(I)) {
        return true;
      }

      const auto *Intrinsic = dyn_cast<IntrinsicInst>(&I);
      if (Intrinsic != nullptr &&
          Intrinsic->getFunction()->getName().starts_with("llvm.coro.")) {
        return true;
      }
    }
  }

  return false;
}

bool IsFunctionCandidate(const Function &F) {
  return !F.isDeclaration() && !F.hasAvailableExternallyLinkage() &&
         !F.hasFnAttribute(Attribute::Naked) &&
         !F.hasFnAttribute(Attribute::OptimizeNone);
}

GlobalVariable *GetOpaqueGlobal(Module &M, StringRef Name) {
  if (GlobalVariable *Existing = M.getGlobalVariable(Name, true)) {
    return Existing;
  }

  auto *Type = Type::getInt64Ty(M.getContext());
  return new GlobalVariable(
      M,
      Type,
      false,
      GlobalValue::PrivateLinkage,
      ConstantInt::get(Type, 0),
      Name,
      nullptr,
      GlobalValue::NotThreadLocal,
      0,
      false);
}

LoadInst *CreateVolatileLoad(IRBuilder<> &Builder, GlobalVariable *Global,
                             const char *Name) {
  auto *Load = Builder.CreateLoad(
      Builder.getInt64Ty(), Global, false, Name);
  Load->setVolatile(true);
  Load->setAlignment(Align(8));
  return Load;
}

Value *CreateOpaqueZero(IRBuilder<> &Builder, GlobalVariable *OpaqueZero,
                        IntegerType *Type) {
  if (Type->getBitWidth() > 64) {
    return nullptr;
  }

  Value *Zero = CreateVolatileLoad(Builder, OpaqueZero, "rpc.obf.zero");
  if (Type->getBitWidth() == 64) {
    return Zero;
  }
  return Builder.CreateTrunc(Zero, Type, "rpc.obf.zero.narrow");
}

Value *CreateOpaqueTrue(IRBuilder<> &Builder, GlobalVariable *OpaqueZero) {
  Value *RuntimeValue =
      CreateVolatileLoad(Builder, OpaqueZero, "rpc.obf.predicate.seed");
  Value *Narrow =
      Builder.CreateTrunc(RuntimeValue, Builder.getInt32Ty(), "rpc.obf.predicate.32");
  Value *Biased = Builder.CreateXor(
      Narrow, Builder.getInt32(0x5A5A5A5A), "rpc.obf.predicate.bias");
  Value *Successor =
      Builder.CreateAdd(Biased, Builder.getInt32(1), "rpc.obf.predicate.next");
  Value *Product =
      Builder.CreateMul(Biased, Successor, "rpc.obf.predicate.product");
  Value *Parity =
      Builder.CreateAnd(Product, Builder.getInt32(1), "rpc.obf.predicate.parity");
  return Builder.CreateICmpEQ(
      Parity,
      Builder.getInt32(0),
      "rpc.obf.predicate.true");
}

bool SubstituteInstructions(Function &F) {
  GlobalVariable *OpaqueZero = GetOpaqueGlobal(*F.getParent(), OpaqueZeroName);
  SmallVector<std::pair<BinaryOperator *, IntegerType *>, 64> Candidates;

  for (Instruction &I : instructions(F)) {
    auto *Binary = dyn_cast<BinaryOperator>(&I);
    if (Binary == nullptr || Binary->getType()->isVectorTy()) {
      continue;
    }

    auto *IntType = dyn_cast<IntegerType>(Binary->getType());
    if (IntType == nullptr || IntType->getBitWidth() < 8 ||
        IntType->getBitWidth() > 64) {
      continue;
    }

    switch (Binary->getOpcode()) {
    case Instruction::Add:
    case Instruction::Sub:
      if (Binary->hasNoSignedWrap() || Binary->hasNoUnsignedWrap()) {
        continue;
      }
      Candidates.push_back({Binary, IntType});
      break;
    case Instruction::Xor:
    case Instruction::And:
    case Instruction::Or:
      Candidates.push_back({Binary, IntType});
      break;
    default:
      continue;
    }
  }

  bool Changed = false;
  unsigned Index = 0;
  for (const auto &Entry : Candidates) {
    BinaryOperator *Candidate = Entry.first;
    IntegerType *Type = Entry.second;
    // Keep alternating operations intact so the result retains both ordinary
    // and substituted instruction patterns.
    if ((Index++ & 1U) == 0) {
      continue;
    }

    Value *Lhs = Candidate->getOperand(0);
    Value *Rhs = Candidate->getOperand(1);
    IRBuilder<> Builder(Candidate);
    Value *Replacement = nullptr;

    switch (Candidate->getOpcode()) {
    case Instruction::Add: {
      Value *Zero = CreateOpaqueZero(Builder, OpaqueZero, Type);
      Value *NegatedRhs =
          Builder.CreateSub(Zero, Rhs, "rpc.obf.sub.add.rhs");
      Replacement =
          Builder.CreateSub(Lhs, NegatedRhs, "rpc.obf.sub.add");
      break;
    }
    case Instruction::Sub: {
      Value *Zero = CreateOpaqueZero(Builder, OpaqueZero, Type);
      Value *NegatedRhs =
          Builder.CreateSub(Zero, Rhs, "rpc.obf.sub.rhs");
      Replacement =
          Builder.CreateAdd(Lhs, NegatedRhs, "rpc.obf.sub");
      break;
    }
    case Instruction::Xor: {
      Value *Union = Builder.CreateOr(Lhs, Rhs, "rpc.obf.xor.or");
      Value *Intersection =
          Builder.CreateAnd(Lhs, Rhs, "rpc.obf.xor.and");
      Replacement =
          Builder.CreateSub(Union, Intersection, "rpc.obf.xor");
      break;
    }
    case Instruction::And: {
      Value *Sum = Builder.CreateAdd(Lhs, Rhs, "rpc.obf.and.add");
      Value *Union = Builder.CreateOr(Lhs, Rhs, "rpc.obf.and.or");
      Replacement =
          Builder.CreateSub(Sum, Union, "rpc.obf.and");
      break;
    }
    case Instruction::Or: {
      Value *Difference =
          Builder.CreateXor(Lhs, Rhs, "rpc.obf.or.xor");
      Value *Intersection =
          Builder.CreateAnd(Lhs, Rhs, "rpc.obf.or.and");
      Replacement =
          Builder.CreateAdd(Difference, Intersection, "rpc.obf.or");
      break;
    }
    default:
      break;
    }

    if (Replacement == nullptr) {
      continue;
    }

    Candidate->replaceAllUsesWith(Replacement);
    Candidate->eraseFromParent();
    Changed = true;
  }

  return Changed;
}

bool InjectBogusControlFlow(Function &F) {
  if (F.size() < 2) {
    return false;
  }

  Module &M = *F.getParent();
  GlobalVariable *OpaqueZero = GetOpaqueGlobal(M, OpaqueZeroName);
  GlobalVariable *OpaqueScratch = GetOpaqueGlobal(M, OpaqueScratchName);

  SmallVector<BasicBlock *, 64> Targets;
  unsigned BlockIndex = 0;
  for (BasicBlock &BB : F) {
    if (BlockIndex++ == 0 || (BlockIndex % 3) == 0) {
      Targets.push_back(&BB);
    }
  }

  bool Changed = false;
  unsigned Serial = 0;
  for (BasicBlock *Target : Targets) {
    BasicBlock::iterator SplitPoint = Target->getFirstInsertionPt();
    if (SplitPoint == Target->end() ||
        SplitPoint->isTerminator()) {
      continue;
    }

    BasicBlock *Body = SplitBlock(
        Target,
        SplitPoint,
        static_cast<DominatorTree *>(nullptr),
        nullptr,
        nullptr,
        "rpc.bcf.body");
    Instruction *OldTerminator = Target->getTerminator();

    IRBuilder<> PredicateBuilder(OldTerminator);
    Value *OpaqueTrue = CreateOpaqueTrue(PredicateBuilder, OpaqueZero);

    BasicBlock *FakeA = BasicBlock::Create(
        F.getContext(),
        Twine("rpc.bcf.fake.") + Twine(Serial++),
        &F,
        Body);
    BasicBlock *FakeB = BasicBlock::Create(
        F.getContext(),
        Twine("rpc.bcf.fake.") + Twine(Serial++),
        &F,
        Body);

    BranchInst::Create(Body, FakeA, OpaqueTrue, OldTerminator->getIterator());
    OldTerminator->eraseFromParent();

    IRBuilder<> FakeABuilder(FakeA);
    Value *FakeAValue =
        CreateVolatileLoad(FakeABuilder, OpaqueZero, "rpc.bcf.fake.a.value");
    Value *FakeAComputed = FakeABuilder.CreateXor(
        FakeAValue,
        ConstantInt::get(FakeABuilder.getInt64Ty(), 0xD1B54A32D192ED03ULL),
        "rpc.bcf.fake.a");
    StoreInst *FakeAStore = FakeABuilder.CreateStore(
        FakeAComputed, OpaqueScratch, false);
    FakeAStore->setVolatile(true);
    FakeABuilder.CreateBr(FakeB);

    IRBuilder<> FakeBBuilder(FakeB);
    Value *FakeBValue =
        CreateVolatileLoad(FakeBBuilder, OpaqueZero, "rpc.bcf.fake.b.value");
    Value *FakeBRotated = FakeBBuilder.CreateOr(
        FakeBBuilder.CreateShl(FakeBValue, 7, "rpc.bcf.fake.b.shl"),
        FakeBBuilder.CreateLShr(
            FakeBValue,
            57,
            "rpc.bcf.fake.b.lshr"),
        "rpc.bcf.fake.b.rotate");
    Value *FakeBMixed = FakeBBuilder.CreateXor(
        FakeBRotated,
        ConstantInt::get(FakeBBuilder.getInt64Ty(), 0x94D049BB133111EBULL),
        "rpc.bcf.fake.b.mix");
    StoreInst *FakeBStore = FakeBBuilder.CreateStore(
        FakeBMixed, OpaqueScratch, false);
    FakeBStore->setVolatile(true);
    FakeBBuilder.CreateBr(Body);

    Changed = true;
  }

  return Changed;
}

uint64_t Mix64(uint64_t Value) {
  Value ^= Value >> 30;
  Value *= 0xBF58476D1CE4E5B9ULL;
  Value ^= Value >> 27;
  Value *= 0x94D049BB133111EBULL;
  Value ^= Value >> 31;
  return Value;
}

uint64_t StableFunctionHash(const Function &F) {
  uint64_t Hash = 0xCBF29CE484222325ULL;
  for (const char Character : F.getName()) {
    Hash ^= static_cast<unsigned char>(Character);
    Hash *= 0x100000001B3ULL;
  }
  return Hash;
}

uint64_t StableModuleHash(const Module &M) {
  uint64_t Hash = 0xCBF29CE484222325ULL;
  for (const char Character : M.getModuleIdentifier()) {
    Hash ^= static_cast<unsigned char>(Character);
    Hash *= 0x100000001B3ULL;
  }
  return Hash;
}

SmallVector<uint64_t, 128> CreateStateIds(const Function &F,
                                          unsigned BlockCount) {
  SmallVector<uint64_t, 128> Ids;
  DenseSet<uint64_t> Seen;
  const uint64_t FunctionHash = StableFunctionHash(F);

  for (unsigned Index = 0; Index < BlockCount; ++Index) {
    uint64_t Id =
        Mix64(FunctionHash ^ (0x9E3779B97F4A7C15ULL * (Index + 1ULL)));
    if (Id == 0) {
      Id = 0xA5A5A5A5A5A5A5A5ULL;
    }
    while (Seen.contains(Id)) {
      Id = Mix64(Id + 1);
    }
    Seen.insert(Id);
    Ids.push_back(Id);
  }

  return Ids;
}

void SpillCrossBlockValues(Function &F) {
  BasicBlock &Entry = F.getEntryBlock();
  IRBuilder<> EntryBuilder(&*Entry.getFirstInsertionPt());

  SmallVector<Instruction *, 32> SpilledValues;
  DenseMap<Instruction *, AllocaInst *> Slots;

  for (Instruction &I : instructions(F)) {
    if (I.getType()->isVoidTy() || I.getType()->isTokenTy() ||
        isa<PHINode>(I) || I.isTerminator() ||
        (isa<AllocaInst>(I) && I.getParent() == &Entry)) {
      continue;
    }

    bool HasExternalValueUse = false;
    for (User *User : I.users()) {
      auto *UserInstruction = dyn_cast<Instruction>(User);
      if (UserInstruction == nullptr || isa<PHINode>(UserInstruction)) {
        continue;
      }
      if (UserInstruction->getParent() != I.getParent()) {
        HasExternalValueUse = true;
        break;
      }
    }

    if (!HasExternalValueUse) {
      continue;
    }

    AllocaInst *Slot = EntryBuilder.CreateAlloca(
        I.getType(), nullptr, "rpc.flat.spill");
    Slots[&I] = Slot;
    SpilledValues.push_back(&I);
  }

  for (Instruction *Value : SpilledValues) {
    IRBuilder<> StoreBuilder(Value->getParent()->getTerminator());
    StoreBuilder.CreateStore(Value, Slots.lookup(Value), false);

    SmallVector<Instruction *, 16> ExternalUsers;
    DenseSet<Instruction *> SeenUsers;
    for (User *User : Value->users()) {
      auto *UserInstruction = dyn_cast<Instruction>(User);
      if (UserInstruction != nullptr && !isa<PHINode>(UserInstruction) &&
          UserInstruction->getParent() != Value->getParent() &&
          SeenUsers.insert(UserInstruction).second) {
        ExternalUsers.push_back(UserInstruction);
      }
    }

    for (Instruction *User : ExternalUsers) {
      IRBuilder<> LoadBuilder(&*User->getParent()->getFirstInsertionPt());
      auto *Load = LoadBuilder.CreateLoad(
          Value->getType(), Slots.lookup(Value), "rpc.flat.spill.value");
      for (unsigned Index = 0; Index < User->getNumOperands(); ++Index) {
        if (User->getOperand(Index) == Value) {
          User->setOperand(Index, Load);
        }
      }
    }
  }
}

bool HoistStaticAllocas(Function &F) {
  BasicBlock &Entry = F.getEntryBlock();
  SmallVector<AllocaInst *, 16> NonEntryAllocas;

  for (BasicBlock &BB : F) {
    if (&BB == &Entry) {
      continue;
    }
    for (Instruction &I : BB) {
      auto *Alloca = dyn_cast<AllocaInst>(&I);
      if (Alloca == nullptr) {
        continue;
      }
      if (!Alloca->isStaticAlloca()) {
        return false;
      }
      NonEntryAllocas.push_back(Alloca);
    }
  }

  Instruction *InsertBefore = &*Entry.getFirstInsertionPt();
  for (AllocaInst *Alloca : NonEntryAllocas) {
    Alloca->moveBefore(InsertBefore->getIterator());
  }
  return true;
}

bool FlattenControlFlow(Function &F) {
  const size_t BlockSize = F.size();
  if (BlockSize > MaxFlattenedBlocks) {
    return false;
  }
  const unsigned BlockCount = static_cast<unsigned>(BlockSize);
  if (BlockCount < 3 || BlockCount > MaxFlattenedBlocks) {
    return false;
  }

  SmallVector<BasicBlock *, 128> Blocks;
  Blocks.reserve(BlockCount);
  for (BasicBlock &BB : F) {
    Blocks.push_back(&BB);
  }

  for (BasicBlock *BB : Blocks) {
    Instruction *Terminator = BB->getTerminator();
    if (!isa<BranchInst>(Terminator) && !isa<SwitchInst>(Terminator) &&
        !isa<ReturnInst>(Terminator) && !isa<UnreachableInst>(Terminator)) {
      return false;
    }
  }

  if (!HoistStaticAllocas(F)) {
    return false;
  }

  BasicBlock &Entry = F.getEntryBlock();
  SmallVector<BasicBlock *, 128> FlowBlocks;
  FlowBlocks.reserve(Blocks.size());
  for (BasicBlock *BB : Blocks) {
    if (BB != &Entry) {
      FlowBlocks.push_back(BB);
    }
  }

  SmallVector<uint64_t, 128> StateIds =
      CreateStateIds(F, static_cast<unsigned>(FlowBlocks.size()));
  DenseMap<BasicBlock *, uint64_t> StateForBlock;
  for (unsigned Index = 0; Index < FlowBlocks.size(); ++Index) {
    StateForBlock[FlowBlocks[Index]] = StateIds[Index];
  }

  IRBuilder<> EntryBuilder(&*Entry.getFirstInsertionPt());
  AllocaInst *State = EntryBuilder.CreateAlloca(
      EntryBuilder.getInt64Ty(), nullptr, "rpc.flat.state");

  // A flattened block has the dispatcher as its sole CFG predecessor. Preserve
  // edge-specific PHI values through private stack slots populated by each
  // transition block.
  DenseMap<PHINode *, AllocaInst *> PhiSlots;
  for (BasicBlock *BB : Blocks) {
    for (PHINode &Phi : BB->phis()) {
      PhiSlots[&Phi] = EntryBuilder.CreateAlloca(
          Phi.getType(), nullptr, "rpc.flat.phi");
    }
  }

  BasicBlock *Dispatcher =
      BasicBlock::Create(F.getContext(), "rpc.flat.dispatch", &F);
  BasicBlock *InvalidState =
      BasicBlock::Create(F.getContext(), "rpc.flat.invalid", &F);

  using EdgeKey = std::pair<BasicBlock *, BasicBlock *>;
  DenseMap<EdgeKey, BasicBlock *> EdgeBlocks;
  auto GetEdgeBlock = [&](BasicBlock *From, BasicBlock *To) {
    const EdgeKey Key(From, To);
    if (BasicBlock *Existing = EdgeBlocks.lookup(Key)) {
      return Existing;
    }

    BasicBlock *Edge =
        BasicBlock::Create(F.getContext(), "rpc.flat.edge", &F);
    IRBuilder<> EdgeBuilder(Edge);
    EdgeBuilder.CreateStore(
        ConstantInt::get(EdgeBuilder.getInt64Ty(), StateForBlock.lookup(To)),
        State,
        false);
    for (PHINode &Phi : To->phis()) {
      AllocaInst *Slot = PhiSlots.lookup(&Phi);
      if (Slot != nullptr) {
        EdgeBuilder.CreateStore(
            Phi.getIncomingValueForBlock(From),
            Slot,
            false);
      }
    }
    EdgeBuilder.CreateBr(Dispatcher);
    EdgeBlocks[Key] = Edge;
    return Edge;
  };

  for (BasicBlock *BB : Blocks) {
    Instruction *Terminator = BB->getTerminator();
    if (auto *Branch = dyn_cast<BranchInst>(Terminator)) {
      if (Branch->isUnconditional()) {
        BasicBlock *Edge = GetEdgeBlock(BB, Branch->getSuccessor(0));
        BranchInst::Create(Edge, Branch->getIterator());
      } else {
        BasicBlock *TrueEdge = GetEdgeBlock(BB, Branch->getSuccessor(0));
        BasicBlock *FalseEdge = GetEdgeBlock(BB, Branch->getSuccessor(1));
        BranchInst::Create(
            TrueEdge,
            FalseEdge,
            Branch->getCondition(),
            Branch->getIterator());
      }
      Terminator->eraseFromParent();
      continue;
    }

    if (auto *Switch = dyn_cast<SwitchInst>(Terminator)) {
      for (unsigned Index = 0; Index < Switch->getNumSuccessors(); ++Index) {
        BasicBlock *Edge =
            GetEdgeBlock(BB, Switch->getSuccessor(Index));
        Switch->setSuccessor(Index, Edge);
      }
    }
  }

  for (BasicBlock *BB : Blocks) {
    SmallVector<PHINode *, 8> Phis;
    for (PHINode &Phi : BB->phis()) {
      Phis.push_back(&Phi);
    }
    if (Phis.empty()) {
      continue;
    }

    IRBuilder<> PhiBuilder(&*BB->getFirstInsertionPt());
    for (PHINode *Phi : Phis) {
      auto *Load = PhiBuilder.CreateLoad(
          Phi->getType(), PhiSlots.lookup(Phi), "rpc.flat.phi.value");
      Phi->replaceAllUsesWith(Load);
      Phi->eraseFromParent();
    }
  }

  SpillCrossBlockValues(F);

  IRBuilder<> InvalidBuilder(InvalidState);
  InvalidBuilder.CreateUnreachable();

  IRBuilder<> DispatchBuilder(Dispatcher);
  auto *StateLoad = DispatchBuilder.CreateLoad(
      DispatchBuilder.getInt64Ty(), State, "rpc.flat.next");
  StateLoad->setVolatile(true);
  StateLoad->setAlignment(Align(8));
  auto *DispatchSwitch =
      DispatchBuilder.CreateSwitch(StateLoad, InvalidState);

  for (BasicBlock *BB : FlowBlocks) {
    DispatchSwitch->addCase(
        ConstantInt::get(DispatchBuilder.getInt64Ty(), StateForBlock.lookup(BB)),
        BB);
  }

  return true;
}

bool ObfuscateFunction(Function &F, bool canTransformControlFlow) {
  const bool Substituted = SubstituteInstructions(F);
  if (!canTransformControlFlow || F.size() < 2) {
    return Substituted;
  }

  // The order matters: arithmetic obfuscation feeds opaque predicates, the
  // predicates feed bogus edges, and flattening consumes the final CFG.
  const bool BogusFlowInjected = InjectBogusControlFlow(F);
  const bool Flattened = FlattenControlFlow(F);
  return Substituted || BogusFlowInjected || Flattened;
}

GlobalVariable *CreateModuleMarker(Module &M) {
  if (GlobalVariable *Existing = M.getGlobalVariable(ModuleMarkerName, true)) {
    appendToCompilerUsed(M, {Existing});
    return Existing;
  }

  const uint64_t ModuleHash = StableModuleHash(M);
  auto *Marker = new GlobalVariable(
      M,
      Type::getInt64Ty(M.getContext()),
      true,
      GlobalValue::PrivateLinkage,
      ConstantInt::get(
          Type::getInt64Ty(M.getContext()),
          ModuleHash ^ 0x5250434F42464C4CULL),
      ModuleMarkerName);
  appendToCompilerUsed(M, {Marker});
  return Marker;
}

struct RpcObfuscationModulePass
    : PassInfoMixin<RpcObfuscationModulePass> {
  PreservedAnalyses run(Module &M, ModuleAnalysisManager &) {
    CreateModuleMarker(M);
    bool Changed = true;
    for (Function &F : M) {
      if (IsFunctionCandidate(F)) {
        Changed |= ObfuscateFunction(F, !HasUnsupportedControlFlow(F));
      }
    }
    if (!Changed) {
      return PreservedAnalyses::all();
    }
    return PreservedAnalyses::none();
  }
};

}  // namespace

extern "C" ::llvm::PassPluginLibraryInfo LLVM_ATTRIBUTE_WEAK
llvmGetPassPluginInfo() {
  return {
      LLVM_PLUGIN_API_VERSION,
      "RpcLLVMObfuscator",
      "1.0",
      [](PassBuilder &PB) {
        PB.registerOptimizerLastEPCallback(
            [](ModulePassManager &MPM,
               OptimizationLevel,
               ThinOrFullLTOPhase) {
              MPM.addPass(RpcObfuscationModulePass());
            });
        PB.registerPipelineParsingCallback(
            [](StringRef Name,
               ModulePassManager &MPM,
               ArrayRef<PassBuilder::PipelineElement>) {
              if (Name == "rpc-obfuscate") {
                MPM.addPass(RpcObfuscationModulePass());
                return true;
              }
              return false;
            });
      }};
}
