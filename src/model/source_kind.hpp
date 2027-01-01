// What a source file is by its ending, and on which systems it means something
// (docs/contracts/manifest.md, "Source files").
#pragma once
#include <string_view>

namespace mud {

enum class SourceKind {
  none, // no source file
  c,
  cxx,
  objc,
  objcxx,
  assembly, // .S: for the C compiler, which cl is no assembler for
  masm,     // .asm: for Microsoft's assembler
  resource, // .rc and .manifest: of a Windows program or DLL
};

SourceKind source_kind(std::string_view path);
// Whether a file of the kind is compiled in a build for `system`; elsewhere it is passed over.
bool compiled_on(SourceKind kind, std::string_view system);
// Whether a file of the kind can define main().
bool can_be_program(SourceKind kind);
// Whether the file is a header by its ending, in either case.
bool is_header(std::string_view path);

} // namespace mud
