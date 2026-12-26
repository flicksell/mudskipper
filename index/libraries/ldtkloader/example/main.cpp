#include <LDtkLoader/Project.hpp>

int main() {
    ldtk::Project project;
    return project.allWorlds().empty() ? 0 : 1;
}
