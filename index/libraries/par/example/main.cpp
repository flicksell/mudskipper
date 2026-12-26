#define PAR_SHAPES_IMPLEMENTATION
#include <par_shapes.h>

int main() {
    par_shapes_mesh* cube = par_shapes_create_cube();
    bool ok = cube->npoints == 8;
    par_shapes_free_mesh(cube);
    return ok ? 0 : 1;
}
