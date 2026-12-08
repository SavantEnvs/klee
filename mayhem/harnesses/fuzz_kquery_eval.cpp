// libFuzzer harness for `kleaver --evaluate`: parse a .kquery input and send
// each query command through KLEE's solver chain (lib/Solver: Independent,
// Caching, CexCaching, FastCex, ... over the Z3 core solver), mirroring
// tools/kleaver/main.cpp EvaluateInputAST. The solver chain is rebuilt for
// every input, so its caches never carry state between inputs.
#include "klee/Expr/Constraints.h"
#include "klee/Expr/Expr.h"
#include "klee/Expr/ExprBuilder.h"
#include "klee/Expr/Parser/Parser.h"
#include "klee/Solver/Common.h"
#include "klee/Solver/Solver.h"
#include "klee/Solver/SolverCmdLine.h"

#include "llvm/Support/MemoryBuffer.h"

#include <cstdint>
#include <memory>
#include <vector>

using namespace klee;
using namespace klee::expr;

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
  llvm::StringRef text(reinterpret_cast<const char *>(data), size);
  std::unique_ptr<llvm::MemoryBuffer> MB =
      llvm::MemoryBuffer::getMemBufferCopy(text, "fuzz.kquery");
  ExprBuilder *Builder = createConstantFoldingExprBuilder(createDefaultExprBuilder());
  Parser *P = Parser::Create("fuzz.kquery", MB.get(), Builder, false);
  P->SetMaxErrors(20);
  std::vector<Decl *> Decls;
  while (Decl *D = P->ParseTopLevelDecl()) Decls.push_back(D);

  if (!P->GetNumErrors()) {
    std::unique_ptr<Solver> S = constructSolverChain(
        createCoreSolver(Z3_SOLVER), "", "", "", "");
    for (Decl *D : Decls) {
      QueryCommand *QC = llvm::dyn_cast<QueryCommand>(D);
      if (!QC) continue;
      ConstraintSet cs(QC->Constraints);
      Query q(cs, QC->Query);
      if (QC->Values.empty() && QC->Objects.empty()) {
        bool result;
        (void)S->mustBeTrue(q, result);
      } else if (!QC->Values.empty()) {
        // kleaver asserts these shapes (FIXME: unsupported); skip the rest.
        if (!QC->Objects.empty() || QC->Values.size() != 1 || !QC->Query->isFalse())
          continue;
        ref<ConstantExpr> result;
        (void)S->getValue(Query(cs, QC->Values[0]), result);
      } else {
        std::vector<std::vector<unsigned char>> result;
        (void)S->getInitialValues(q, QC->Objects, result);
      }
    }
  }

  for (Decl *D : Decls) delete D;
  delete P;
  delete Builder;
  return 0;
}
