#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <string>

int main(int argc, char** argv) {
  int exit_code = 0;
  bool did_action = false;

  for (int i = 1; i < argc; ++i) {
    std::string arg = argv[i];
    if (arg == "--exit" && i + 1 < argc) {
      exit_code = std::atoi(argv[++i]);
      did_action = true;
    } else if (arg == "--cwd") {
      std::cout << std::filesystem::current_path().string() << "\n";
      did_action = true;
    } else if (arg == "--stdin") {
      std::string line;
      while (std::getline(std::cin, line)) {
        std::cout << "stdin:" << line << "\n";
      }
      did_action = true;
    } else if (arg == "--stderr") {
      std::fprintf(stderr, "PROGRAM_STDERR_MARKER\n");
      did_action = true;
    } else if (arg == "--ndebug") {
#ifdef NDEBUG
      std::puts("ndebug=1");
#else
      std::puts("ndebug=0");
#endif
      did_action = true;
    } else if (arg == "--args") {
      for (int j = i + 1; j < argc; ++j) {
        std::printf("arg:%s\n", argv[j]);
      }
      did_action = true;
      break;
    }
  }

  if (!did_action) {
    std::puts("run-behavior-ok");
  }
  return exit_code;
}
