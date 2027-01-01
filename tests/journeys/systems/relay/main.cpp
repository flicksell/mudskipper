#include <signpost/system.hpp>

#include <cstdio>
#include <thread>

int main() {
  std::thread([] { std::printf("relayed: on %s\n", signpost::system_says().c_str()); }).join();
}
