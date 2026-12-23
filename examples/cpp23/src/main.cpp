// A calculator for expressions such as "2 * (3 + 4)", in C++23: std::expected carries the errors.
#include <cctype>
#include <expected>
#include <iostream>
#include <string>
#include <string_view>

struct Error {
  std::string what;
  std::size_t at;
};
using Number = std::expected<double, Error>;

class Parser {
 public:
  explicit Parser(std::string_view text) : text_(text) {}

  Number parse() {
    return sum().and_then([this](double value) -> Number {
      if (skip_space(); at_ < text_.size()) return error("unexpected `" + std::string(1, text_[at_]) + "`");
      return value;
    });
  }

 private:
  // A chain of operands joined by any of `operators`, which bind equally.
  Number chain(std::string_view operators, Number (Parser::*operand)()) {
    Number left = (this->*operand)();
    while (left && operators.contains(peek())) {
      const char op = text_[at_++];
      const std::size_t here = at_;
      const Number right = (this->*operand)();
      if (!right) return right;
      if (op == '/' && *right == 0) return std::unexpected(Error{"division by zero", here});
      left = left.transform([&](double value) {
        switch (op) {
          case '+': return value + *right;
          case '-': return value - *right;
          case '*': return value * *right;
          default: return value / *right;
        }
      });
    }
    return left;
  }

  Number sum() { return chain("+-", &Parser::product); }
  Number product() { return chain("*/", &Parser::value); }

  Number value() {
    if (peek() == '-') {
      ++at_;
      return value().transform([](double number) { return -number; });
    }
    if (peek() == '(') {
      ++at_;
      Number inside = sum();
      if (inside && peek() != ')') return error("expected `)`");
      ++at_;
      return inside;
    }
    if (!std::isdigit(static_cast<unsigned char>(peek()))) return error("expected a number");
    std::size_t length = 0;
    const double number = std::stod(std::string(text_.substr(at_)), &length);
    at_ += length;
    return number;
  }

  char peek() {
    skip_space();
    return at_ < text_.size() ? text_[at_] : '\n';
  }
  void skip_space() {
    while (at_ < text_.size() && text_[at_] == ' ') ++at_;
  }
  Number error(std::string what) const { return std::unexpected(Error{std::move(what), at_}); }

  std::string_view text_;
  std::size_t at_ = 0;
};

int main(int argc, char** argv) {
  if (argc != 2) {
    std::cerr << "usage: cpp23 \"<expression>\"\n";
    return 64;
  }
  const std::string_view text = argv[1];
  const Number result = Parser(text).parse();
  if (!result) {
    std::cerr << text << '\n' << std::string(result.error().at, ' ') << "^ " << result.error().what << '\n';
    return 1;
  }
  std::cout << text << " = " << *result << '\n';
}
