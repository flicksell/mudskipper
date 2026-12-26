#include <draco/compression/encode.h>
#include <draco/mesh/mesh.h>

int main() {
    draco::Mesh mesh;
    draco::EncoderBuffer buffer;
    draco::Encoder encoder;
    encoder.SetSpeedOptions(5, 5);
    encoder.EncodeMeshToBuffer(mesh, &buffer);
    return mesh.num_faces() == 0 ? 0 : 1;
}
