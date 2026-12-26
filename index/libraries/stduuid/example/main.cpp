#include <uuid.h>

int main() {
    auto id = uuids::uuid::from_string("47183823-2574-4bfd-b411-99ed177d3e43");
    return id && uuids::to_string(*id) == "47183823-2574-4bfd-b411-99ed177d3e43" ? 0 : 1;
}
