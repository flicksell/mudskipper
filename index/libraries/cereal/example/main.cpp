#include <sstream>
#include <cereal/archives/json.hpp>

int main() {
    std::ostringstream os;
    {
        cereal::JSONOutputArchive archive(os);
        int x = 42;
        archive(CEREAL_NVP(x));
    }
    return os.str().find("42") != std::string::npos ? 0 : 1;
}
