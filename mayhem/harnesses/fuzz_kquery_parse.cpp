// libFuzzer harness for KLEE's .kquery language (lib/Expr: Lexer, Parser,
// ExprBuilder, ExprPPrinter, ExprSMTLIBPrinter), mirroring what
// `kleaver --print-ast` and `kleaver --print-smtlib` do with an input file
// (tools/kleaver/main.cpp PrintInputAST / printInputAsSMTLIBv2).
// The first byte selects the ExprBuilder chain, as kleaver's --builder option.
#include "klee/Expr/Constraints.h"
#include "klee/Expr/Expr.h"
#include "klee/Expr/ExprBuilder.h"
#include "klee/Expr/ExprPPrinter.h"
#include "klee/Expr/ExprSMTLIBPrinter.h"
#include "klee/Expr/Parser/Lexer.h"
#include "klee/Expr/Parser/Parser.h"
#include "klee/Solver/Solver.h"

#include "llvm/Support/MemoryBuffer.h"
#include "llvm/Support/raw_ostream.h"

#include <cstdint>
#include <memory>
#include <vector>

using namespace klee;
using namespace klee::expr;

static ExprBuilder *makeBuilder(unsigned kind) {
  ExprBuilder *B = createDefaultExprBuilder();
  if (kind >= 1) B = createConstantFoldingExprBuilder(B);
  if (kind >= 2) B = createSimplifyingExprBuilder(B);
  return B;
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
  if (size < 1) return -1;
  unsigned kind = data[0] % 3;
  bool clearArrays = (data[0] >> 2) & 1;
  llvm::StringRef text(reinterpret_cast<const char *>(data + 1), size - 1);
  std::unique_ptr<llvm::MemoryBuffer> MB =
      llvm::MemoryBuffer::getMemBufferCopy(text, "fuzz.kquery");

  // Token stream (kleaver --print-tokens).
  {
    Lexer L(MB.get());
    Token T;
    do {
      L.Lex(T);
    } while (T.kind != Token::EndOfFile);
  }

  ExprBuilder *Builder = makeBuilder(kind);
  Parser *P = Parser::Create("fuzz.kquery", MB.get(), Builder, clearArrays);
  P->SetMaxErrors(20);
  std::vector<Decl *> Decls;
  while (Decl *D = P->ParseTopLevelDecl()) Decls.push_back(D);

  if (!P->GetNumErrors()) {
    std::string sink;
    llvm::raw_string_ostream os(sink);
    for (Decl *D : Decls) {
      if (QueryCommand *QC = llvm::dyn_cast<QueryCommand>(D)) {
        ConstraintSet cs(QC->Constraints);
        Query q(cs, QC->Query);
        ExprPPrinter::printQuery(os, cs, QC->Query, QC->Values.data(),
                                 QC->Values.data() + QC->Values.size(),
                                 QC->Objects.data(),
                                 QC->Objects.data() + QC->Objects.size());
        ExprSMTLIBPrinter printer;
        printer.setOutput(os);
        printer.setQuery(q);
        if (!QC->Objects.empty()) printer.setArrayValuesToGet(QC->Objects);
        printer.generateOutput();
      }
    }
    os.flush();
  }

  for (Decl *D : Decls) delete D;
  delete P;
  delete Builder;
  return 0;
}
