#include "llvm/Transforms/IPO/PassManagerBuilder.h"
#include "llvm/IR/LegacyPassManager.h"

#include "llvm/IR/Function.h"
#include "llvm/IR/InstIterator.h"
#include "llvm/IR/Instructions.h"
#include "llvm/IR/MDBuilder.h"
#include "llvm/Pass.h"

#include "llvm/ADT/STLExtras.h"        // make_early_inc_range
#include "llvm/IR/PatternMatch.h"      // match, m_Intrinsic
using namespace llvm::PatternMatch;

namespace llvm
{
	void initializeSmartNICPass(PassRegistry &);
}

using namespace llvm;

namespace SmartNICPass
{
	class SmartNIC : public llvm::FunctionPass{;
	public:
		static char ID;
		SmartNIC() : llvm::FunctionPass(ID)
		{
			initializeSmartNICPass(*PassRegistry::getPassRegistry());
		}

		bool runOnFunction(llvm :: Function &) override;
	};
};

bool SmartNICPass::SmartNIC::runOnFunction(llvm::Function &F)
{
	LLVMContext &Ctx = F.getContext();
	MDBuilder MDB(Ctx);
	MDNode *Domain = MDB.createAliasScopeDomain("SmartNIC");
	MDNode *Scope = MDB.createAliasScope("SmartNIC::Packet", Domain);
	MDNode *Tag = MDNode::get(Ctx, Scope);


	bool Changed = false;

	for (Instruction &I : instructions(F))
  if (auto *Load = dyn_cast<LoadInst>(&I)) {
    Value *P = Load->getPointerOperand()->stripInBoundsOffsets();
    if (match(P, m_Intrinsic<Intrinsic::ptr_annotation>())) {
      MDNode *Old = Load->getMetadata(LLVMContext::MD_alias_scope);
      Load->setMetadata(LLVMContext::MD_alias_scope, MDNode::concatenate(Old, Tag));
      Changed = true;
    }
  }
	
	for (Instruction &I : make_early_inc_range(instructions(F)))
  if (match(&I, m_Intrinsic<Intrinsic::ptr_annotation>())) {
    I.replaceAllUsesWith(I.getOperand(0));
    I.eraseFromParent();
    Changed = true;
  }

	return Changed;
}

char SmartNICPass::SmartNIC::ID = 0;

using SmartNICPass::SmartNIC;

INITIALIZE_PASS_BEGIN(SmartNIC, "sm", "sm", false, false)
INITIALIZE_PASS_END(SmartNIC, "sm", "sm", false, false)
static void registerSmartNIC(const PassManagerBuilder &PMB,
                         legacy::PassManagerBase &MPM) {
  MPM.add(new SmartNICPass::SmartNIC());
}

static RegisterStandardPasses
    RegisterMyPass(PassManagerBuilder::EP_EarlyAsPossible, registerSmartNIC);

static struct RegisterSmartNIC{
  RegisterSmartNIC() { initializeSmartNICPass(*PassRegistry::getPassRegistry()); }
} Y;
