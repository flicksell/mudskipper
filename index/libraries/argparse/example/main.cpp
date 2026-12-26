#include <argparse/argparse.hpp>

int main() {
    argparse::ArgumentParser parser("corpus");
    parser.add_argument("--n").default_value(1).scan<'i', int>();
    parser.parse_args({"corpus"});
    return parser.get<int>("--n") == 1 ? 0 : 1;
}
