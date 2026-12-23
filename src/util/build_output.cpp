#include "util/build_output.hpp"

#include <algorithm>
#include <cstdio>
#include <utility>

#include "util/log.hpp"

namespace mud {
namespace {

constexpr std::string_view clear_to_end = "\x1b[K"; // ends each step Ninja writes on a terminal

bool digits(std::string_view text) {
  return !text.empty() && std::ranges::all_of(text, [](char c) { return c >= '0' && c <= '9'; });
}

std::string without_colour(std::string_view text) {
  std::string out;
  while (!text.empty()) {
    const std::size_t escape = std::min(text.find("\x1b["), text.size());
    out += text.substr(0, escape);
    text.remove_prefix(escape);
    if (!text.empty()) {
      const std::size_t end = text.find_first_of("mK");
      text.remove_prefix(end == std::string_view::npos ? text.size() : end + 1);
    }
  }
  return out;
}

// "[3/10] Building C object a.o"
bool is_step(std::string_view line) {
  if (!line.starts_with('[')) {
    return false;
  }
  const std::size_t slash = line.find('/');
  const std::size_t close = line.find("] ");
  return slash != std::string_view::npos && close != std::string_view::npos && slash < close &&
         digits(line.substr(1, slash - 1)) && digits(line.substr(slash + 1, close - slash - 1));
}

// Whether the start of a line may still become one of Ninja's own, which is shown whole or not at
// all.
bool may_be_ninjas(std::string_view text) {
  if (text.starts_with('\r')) {
    text.remove_prefix(1);
  }
  const auto begins = [&](std::string_view head) {
    return head.starts_with(text.substr(0, head.size()));
  };
  return text.starts_with('[') || text.starts_with('\x1b') || begins("FAILED: ") || begins("ninja: ");
}

void put(std::string_view text) {
  (void)!std::fwrite(text.data(), 1, text.size(), stderr);
  std::fflush(stderr);
}

} // namespace

std::string short_step(std::string_view text, std::string_view root) {
  std::string out(text);
  std::string slashed(text);
  std::ranges::replace(slashed, '\\', '/');
  const std::size_t files = slashed.find("CMakeFiles/");
  const std::size_t dir = files == std::string::npos ? files : slashed.find(".dir/", files);
  if (dir == std::string::npos || slashed.substr(files, dir - files).find(' ') != std::string::npos) {
    return out;
  }
  std::size_t end = dir + std::string_view(".dir/").size();
  // CMake names the object of a source outside its folder by the whole path: /home/me/app/a.cpp
  // gives home/me/app/a.cpp.o, C:/app/a.cpp gives C_/app/a.cpp.obj.
  std::string folder(root);
  std::ranges::replace(folder, '\\', '/');
  if (const std::size_t colon = folder.find(':'); colon != std::string::npos) {
    folder[colon] = '_';
  }
  folder.erase(0, folder.find_first_not_of('/'));
  if (!folder.empty() && slashed.compare(end, folder.size() + 1, folder + "/") == 0) {
    end += folder.size() + 1;
  }
  return out.erase(files, end - files);
}

void BuildOutput::start() {
  const std::lock_guard lock(starting_);
  if (!started_) {
    started_ = true;
    if (options_.started) {
      options_.started();
    }
  }
}

// What follows is the output of the step shown last, which stays above it.
void BuildOutput::begin_output() {
  start();
  progress({});
  if (!step_.empty()) {
    put(std::exchange(step_, {}) + "\n");
  }
}

void BuildOutput::show(std::string_view text) {
  begin_output();
  put(std::string(text) + "\n");
}

void BuildOutput::line(std::string_view text) {
  if (options_.everything) {
    start();
    put(std::string(text) + "\n");
    return;
  }
  const bool step = is_step(text);
  if (options_.steps_only) {
    if (step) {
      progress(short_step(text, options_.root));
    }
    return;
  }
  const std::string plain = without_colour(text); // Ninja writes FAILED in red
  const bool of_ninja = plain.starts_with("ninja: ");
  const bool failed = plain.starts_with("FAILED: ");
  if (command_next_) {
    command_next_ = false;
    command_ = text;
    return;
  }
  if (!command_.empty()) {
    if (step || of_ninja || failed) {
      show(command_); // the step failed without a word
    }
    command_.clear();
  }
  if (text == "ninja: no work to do." || text.starts_with("ninja: build stopped: ")) {
    return;
  }
  if (step) {
    start();
    if (options_.terminal) {
      step_ = short_step(text, options_.root);
      progress(step_);
    } else {
      put(short_step(text, options_.root) + "\n");
    }
    return;
  }
  if (failed) {
    std::string_view what = std::string_view(plain).substr(std::string_view("FAILED: ").size());
    if (what.starts_with("[code=")) { // since Ninja 1.13
      what.remove_prefix(std::min(what.find("] ") + 2, what.size()));
    }
    while (what.ends_with(' ')) {
      what.remove_suffix(1);
    }
    step_.clear();
    show("FAILED: " + short_step(what, options_.root));
    command_next_ = true;
    return;
  }
  show(text);
}

void BuildOutput::write(std::string_view text) {
  for (const char c : text) {
    if (c == '\n') {
      if (partial_.ends_with('\r')) {
        partial_.pop_back();
      }
      const std::string ended = std::exchange(partial_, {});
      if (open_line_) {
        put(ended + "\n");
        open_line_ = false;
      } else if (!ended.empty() || !after_step_) { // else the end of the step's own line
        after_step_ = false;
        line(ended);
      }
      after_step_ = false;
      continue;
    }
    if (c == '\r' && partial_.empty() && !open_line_) {
      continue; // on a terminal Ninja starts each step with one
    }
    partial_ += c;
    if (partial_.ends_with(clear_to_end)) {
      std::string_view step = std::string_view(partial_).substr(0, partial_.size() - clear_to_end.size());
      step.remove_prefix(step.starts_with('\r') ? 1 : 0);
      if (is_step(step)) {
        if (open_line_) {
          put("\n");
          open_line_ = false;
        }
        line(step);
        partial_.clear();
        after_step_ = true;
      }
    }
  }
  // A step that asks something does not end its line.
  if (options_.terminal && !options_.steps_only && !partial_.empty() && !command_next_ &&
      command_.empty() && !may_be_ninjas(partial_)) {
    if (!open_line_) {
      begin_output();
    }
    put(std::exchange(partial_, {}));
    open_line_ = true;
  }
}

void BuildOutput::finish() {
  if (!partial_.empty()) {
    const std::string last = std::exchange(partial_, {});
    if (open_line_) {
      put(last);
    } else {
      line(last);
    }
  }
  if (open_line_) {
    put("\n");
    open_line_ = false;
  }
  if (!command_.empty()) {
    show(command_);
    command_.clear();
  }
  progress({});
  step_.clear();
}

} // namespace mud
