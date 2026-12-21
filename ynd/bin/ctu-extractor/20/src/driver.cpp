// driver.cpp — System-Wide CTU Checker, fact extractor (schema v6, T0.1).
//
// A clean rewrite of the clang LibTooling extractor. Invoked as a compiler
// replacement for one TU:
//
//   ctu-extractor --ctu-source-root=<root> -c foo.cpp -o foo.blob <flags...>
//
// A frontend error fails the build (non-zero exit) by default, since a
// partial TU invalidates the whole-program result. --ctu-keep-going opts
// into exit 0 with a partial blob (still BlobHeader.incomplete=true).
//
// It runs the clang frontend, emits schema-v6 facts (see schema/factspb/facts.proto),
// and writes ONE deterministic, zstd-compressed `Blob` to the -o path. Facts
// are collected in memory, then canonically sorted + deduped + serialized with
// protobuf's deterministic option, so output is byte-identical run-to-run and
// independent of AST traversal order.
//
// Scope (T0.1, "minimal extractor proving the ACs"):
//   - decl/type facts (func/var/class/global_delete) carrying stable entity IDs
//   - a first cut of Access + ExprNode facts for volatile accesses (spine smoke)
// Deferred: per-function streaming + fork/pipe crash isolation (T0.5); the
// Steensgaard/footprint/call-graph facts (W3 / Stage 2), which are defined in
// the schema but not populated here.

#include <algorithm>
#include "initialization_flow.h"
#include <memory>
#include <string>
#include <vector>

#include "clang/Basic/Version.h"
#include "clang/Frontend/CompilerInstance.h"
#include "clang/Frontend/FrontendAction.h"
#include "clang/Tooling/Tooling.h"
#include "llvm/ADT/IntrusiveRefCntPtr.h"
#include "llvm/Support/FileSystem.h"
#include "llvm/Support/Path.h"
#include "llvm/Support/VirtualFileSystem.h"
#include "llvm/Support/raw_ostream.h"

#include <google/protobuf/io/coded_stream.h>
#include <google/protobuf/io/zero_copy_stream_impl_lite.h>
#include <zstd.h>

#include "factspb/facts.pb.h"
#include "fact_visitor.h"
#include "source_utils.h"
#include "baseline.h"

static constexpr uint32_t kSchemaVersion = 6;
static constexpr const char *kToolVersion = "swc-extractor/0.1";
// Retain the legacy command-line spelling as a no-op for old build commands.
static bool paranoidBaseline = true;
static bool baselineCollected = false;
static bool completePrivateMemberUses = false;

class FactConsumer : public ASTConsumer {
public:
  explicit FactConsumer(ASTContext &Ctx) : Visitor(Ctx) {}
  void HandleTranslationUnit(ASTContext &Ctx) override {
    collectInitializationCallers(Ctx);
    Visitor.TraverseDecl(Ctx.getTranslationUnitDecl());
    if (paranoidBaseline && Ctx.getLangOpts().CPlusPlus) {
      collectMemoryBaselineFacts(Ctx);
      collectSemanticBaselineFacts(Ctx);
      completePrivateMemberUses = collectPositiveWitnessFacts(Ctx);
      baselineCollected = true;
    }
  }

private:
  FactVisitor Visitor;
};

class FactAction : public ASTFrontendAction {
public:
  std::unique_ptr<ASTConsumer> CreateASTConsumer(CompilerInstance &CI,
                                                 StringRef) override {
    return std::make_unique<FactConsumer>(CI.getASTContext());
  }
};

// ---------------------------------------------------------------------------
// Serialization / output
// ---------------------------------------------------------------------------

static bool serializeDet(const google::protobuf::Message &msg, std::string *out) {
  google::protobuf::io::StringOutputStream stream(out);
  google::protobuf::io::CodedOutputStream coded(&stream);
  coded.SetSerializationDeterministic(true);
  return msg.SerializeToCodedStream(&coded) && !coded.HadError();
}

// Blob is a wire stream of a header followed by length-delimited facts.
// Serialize each message independently: a whole TU can exceed protobuf's 2 GiB
// per-message serializer limit even when every individual fact is small.
static bool compressBlob(const facts_pb::Blob &headerOnly,
                         const std::vector<std::string> &facts,
                         std::string *out) {
  std::unique_ptr<ZSTD_CCtx, decltype(&ZSTD_freeCCtx)> ctx(ZSTD_createCCtx(), ZSTD_freeCCtx);
  if (!ctx || ZSTD_isError(ZSTD_CCtx_setParameter(ctx.get(), ZSTD_c_compressionLevel, 9)))
    return false;

  std::string chunk;
  if (!serializeDet(headerOnly, &chunk)) return false;
  using google::protobuf::io::CodedOutputStream;
  constexpr uint32_t factTag = (facts_pb::Blob::kFactsFieldNumber << 3) | 2;
  uint64_t bodySize = chunk.size();
  for (const auto &fact : facts) {
    bodySize += CodedOutputStream::VarintSize32(factTag) +
                CodedOutputStream::VarintSize32(fact.size()) + fact.size();
  }
  if (ZSTD_isError(ZSTD_CCtx_setPledgedSrcSize(ctx.get(), bodySize))) return false;

  std::vector<char> buffer(ZSTD_CStreamOutSize());
  auto flush = [&](ZSTD_EndDirective mode) {
    ZSTD_inBuffer input{chunk.data(), chunk.size(), 0};
    size_t remaining;
    do {
      ZSTD_outBuffer output{buffer.data(), buffer.size(), 0};
      remaining = ZSTD_compressStream2(ctx.get(), &output, &input, mode);
      if (ZSTD_isError(remaining)) return false;
      out->append(buffer.data(), output.pos);
    } while (input.pos < input.size || (mode == ZSTD_e_end && remaining != 0));
    chunk.clear();
    return true;
  };
  for (const auto &fact : facts) {
    uint8_t prefix[10];  // Two uint32 varints: field tag and message length.
    auto *end = CodedOutputStream::WriteVarint32ToArray(factTag, prefix);
    end = CodedOutputStream::WriteVarint32ToArray(fact.size(), end);
    chunk.append(reinterpret_cast<const char *>(prefix), end - prefix);
    chunk.append(fact);
    if (chunk.size() >= 1024 * 1024 && !flush(ZSTD_e_continue)) return false;
  }
  return flush(ZSTD_e_end);
}

static bool isSourceFile(StringRef a) {
  static const char *kExts[] = {".c", ".cc", ".cpp", ".cxx", ".c++", ".C"};
  for (const char *e : kExts)
    if (a.ends_with(e)) return true;
  return false;
}

static void touchEmpty(StringRef path) {
  if (path.empty()) return;
  llvm::sys::fs::create_directories(llvm::sys::path::parent_path(path));
  std::error_code EC;
  llvm::raw_fd_ostream out(path, EC, llvm::sys::fs::OF_None);
}

int main(int argc, char **argv) {
  GOOGLE_PROTOBUF_VERIFY_VERSION;

  std::vector<std::string> args;
  std::string outputPath, sourceFile;
  bool keepGoing = false;
  for (int i = 1; i < argc; ++i) {
    StringRef a = argv[i];
    if (a.starts_with("--ctu-source-root=")) {
      g_sourceRoot = a.drop_front(strlen("--ctu-source-root=")).str();
      continue;  // our flag; do not forward to clang
    }
    if (a == "--ctu-paranoid-baseline") {
      paranoidBaseline = true;
      continue;
    }
    if (a == "--ctu-keep-going") {
      keepGoing = true;  // opt into exit 0 + best-effort partial blob
      continue;  // our flag; do not forward to clang
    }
    args.push_back(argv[i]);
    if (a == "-o" && i + 1 < argc) {
      outputPath = argv[i + 1];
    } else if (a.starts_with("-o") && a.size() > 2) {
      outputPath = a.drop_front(2).str();
    } else if (isSourceFile(a)) {
      sourceFile = std::string(a);
    }
  }

  if (sourceFile.empty()) {
    if (!outputPath.empty()) touchEmpty(outputPath);
    return 0;  // not a single-file compile (probe / link step)
  }

  std::vector<std::string> cmd;
  // Preserve the installed executable path so Clang can locate its packaged
  // lib/clang/<version>/include resource directory relative to argv[0].
  cmd.push_back(argv[0]);
  cmd.insert(cmd.end(), args.begin(), args.end());

  llvm::IntrusiveRefCntPtr<llvm::vfs::FileSystem> FS =
      llvm::vfs::getRealFileSystem();
  auto Files = llvm::makeIntrusiveRefCnt<FileManager>(FileSystemOptions(), FS);
  tooling::ToolInvocation Invocation(cmd, std::make_unique<FactAction>(),
                                     Files.get());
  bool ok = Invocation.run();

  // Build the Blob: header + canonically sorted + deduped facts.
  facts_pb::Blob blob;
  facts_pb::BlobHeader *h = blob.mutable_header();
  h->set_schema_version(kSchemaVersion);
  h->set_tool_version(kToolVersion);
  h->set_toolchain_version(clang::getClangFullVersion());
  h->set_zstd_version(ZSTD_versionString());
  h->set_source_root(g_sourceRoot);
  // Partial facts may still be sitting in g_facts on a frontend error;
  // stamp it so the analyzer can't mistake this for a clean extraction.
  h->set_incomplete(!ok);
  h->set_has_complete_odr_definition_coverage(true);
  h->set_has_complete_private_member_uses(completePrivateMemberUses);
  h->set_system_baseline_version(baselineCollected ? 1 : 0);

  std::vector<std::string> serialized;
  serialized.reserve(g_facts.size());
  const bool haveContent = !g_facts.empty() || !ok || paranoidBaseline;
  while (!g_facts.empty()) {
    serialized.emplace_back();
    if (!serializeDet(g_facts.back(), &serialized.back())) {
      llvm::errs() << "ctu-extractor: failed to serialize fact for " << sourceFile << "\n";
      return 1;
    }
    g_facts.pop_back();
  }
  std::sort(serialized.begin(), serialized.end());
  serialized.erase(std::unique(serialized.begin(), serialized.end()),
                   serialized.end());
  std::string compressed;
  if (haveContent && !compressBlob(blob, serialized, &compressed)) {
    llvm::errs() << "ctu-extractor: failed to encode blob for " << sourceFile << "\n";
    return 1;
  }

  if (!outputPath.empty()) {
    llvm::sys::fs::create_directories(llvm::sys::path::parent_path(outputPath));
    std::error_code EC;
    llvm::raw_fd_ostream out(outputPath, EC, llvm::sys::fs::OF_None);
    if (!EC && haveContent) out << compressed;
    else if (!EC) { /* no facts, frontend ok: leave 0-byte file (unambiguous "nothing") */ }
  } else if (haveContent) {
    llvm::outs() << compressed;
  }

  // Fail the build by default on a frontend error; --ctu-keep-going opts
  // into exit 0 with a partial (still incomplete=true) blob.
  if (!ok && !keepGoing) return 1;
  return 0;
}
