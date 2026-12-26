#include <yaml-cpp/yaml.h>

int main() {
    YAML::Node node = YAML::Load("a: 42");
    return node["a"].as<int>() == 42 ? 0 : 1;
}
