#include <string>
#include <replxx.hxx>

int main() {
    replxx::Replxx input;
    input.history_add("hello");
    return input.history_size() == 1 ? 0 : 1;
}
