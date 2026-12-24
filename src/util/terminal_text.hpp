// What may reach a terminal of text that mud did not write itself. Rules: docs/contracts/cli.md,
// "What reaches the terminal". Printing is in util/log.hpp.
#pragma once
#include <string>
#include <string_view>

namespace mud {

// `text` with every control character but the newline and the tab written out (`\x1b`, `\u202e`),
// so that nothing in it moves the cursor, changes the terminal or reorders what is read: also
// DEL, the control characters of Unicode's second block and its marks that override the direction
// of text. A carriage return before a newline is left out.
std::string plain_text(std::string_view text);

// The output of a tool without its control characters and escape sequences, but for those that
// set colours. It comes in pieces, which may end anywhere.
//
// Kept are sequences that select a graphic rendition (`ESC [ ... m`), without one that conceals.
// A carriage return alone ends the line instead of going back to its start.
class ToolText {
public:
  // What may be shown of `piece`, and of what earlier pieces left open.
  std::string next(std::string_view piece);
  // The rest, and the end of a colour left on.
  std::string end();

private:
  std::string filter(bool last);

  std::string open_;      // the end of the last piece: the start of a sequence or character
  bool coloured_ = false;
};

} // namespace mud
