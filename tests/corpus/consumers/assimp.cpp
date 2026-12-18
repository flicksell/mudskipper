#include <assimp/version.h>

int main() {
    return aiGetVersionMajor() >= 6 ? 0 : 1;
}
