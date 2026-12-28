#include "assets.hpp"

#include <cstdlib>
#include <memory>
#include <stdexcept>
#include <string>

#include <fastgltf/core.hpp>
#include <fastgltf/glm_element_traits.hpp>
#include <fastgltf/tools.hpp>
#include <ktx.h>
#include <meshoptimizer.h>
#include <stb_image.h>
#include <tracy/Tracy.hpp>

namespace {

Image decode(const fastgltf::sources::Array& file) {
  int channels = 0;
  Image image;
  const std::unique_ptr<stbi_uc, void (*)(void*)> pixels(
      stbi_load_from_memory(reinterpret_cast<const stbi_uc*>(file.bytes.data()), static_cast<int>(file.bytes.size()),
                            &image.width, &image.height, &channels, 4),
      stbi_image_free);
  if (!pixels) throw std::runtime_error(std::string("the image does not decode: ") + stbi_failure_reason());
  image.rgba.assign(pixels.get(), pixels.get() + image.width * image.height * 4);
  return image;
}

struct DestroyTexture {
  void operator()(ktxTexture2* texture) const { ktxTexture_Destroy(ktxTexture(texture)); }
};
using Texture = std::unique_ptr<ktxTexture2, DestroyTexture>;

void check(ktx_error_code_e result) {
  if (result != KTX_SUCCESS) throw std::runtime_error(std::string("KTX: ") + ktxErrorString(result));
}

}  // namespace

Model load_model(const std::filesystem::path& file) {
  ZoneScoped;
  auto data = fastgltf::GltfDataBuffer::FromPath(file);
  if (data.error() != fastgltf::Error::None) throw std::runtime_error("cannot read " + file.string());
  fastgltf::Parser parser;
  auto parsed = parser.loadGltf(data.get(), file.parent_path(),
                                fastgltf::Options::LoadExternalBuffers | fastgltf::Options::LoadExternalImages);
  if (parsed.error() != fastgltf::Error::None) {
    throw std::runtime_error(file.string() + ": " + std::string(fastgltf::getErrorMessage(parsed.error())));
  }
  const fastgltf::Asset& asset = parsed.get();
  const fastgltf::Primitive& primitive = asset.meshes.at(0).primitives.at(0);
  const auto accessor = [&](const char* attribute) -> const fastgltf::Accessor& {
    return asset.accessors[primitive.findAttribute(attribute)->accessorIndex];
  };

  Model model;
  Mesh& mesh = model.mesh;
  mesh.vertices.resize(accessor("POSITION").count);
  fastgltf::iterateAccessorWithIndex<glm::vec3>(
      asset, accessor("POSITION"), [&](glm::vec3 position, std::size_t at) { mesh.vertices[at].position = position; });
  fastgltf::iterateAccessorWithIndex<glm::vec2>(asset, accessor("TEXCOORD_0"),
                                                [&](glm::vec2 uv, std::size_t at) { mesh.vertices[at].uv = uv; });
  const fastgltf::Accessor& indices = asset.accessors[primitive.indicesAccessor.value()];
  mesh.indices.resize(indices.count);
  fastgltf::copyFromAccessor<std::uint32_t>(asset, indices, mesh.indices.data());
  meshopt_optimizeVertexCache(mesh.indices.data(), mesh.indices.data(), mesh.indices.size(), mesh.vertices.size());

  model.base_color = decode(std::get<fastgltf::sources::Array>(asset.images.at(0).data));
  return model;
}

std::vector<std::uint8_t> pack_texture(const Image& image) {
  ZoneScoped;
  ktxTextureCreateInfo info{};
  info.vkFormat = 43;  // VK_FORMAT_R8G8B8A8_SRGB
  info.baseWidth = static_cast<ktx_uint32_t>(image.width);
  info.baseHeight = static_cast<ktx_uint32_t>(image.height);
  info.baseDepth = 1;
  info.numDimensions = 2;
  info.numLevels = 1;
  info.numLayers = 1;
  info.numFaces = 1;
  ktxTexture2* made = nullptr;
  check(ktxTexture2_Create(&info, KTX_TEXTURE_CREATE_ALLOC_STORAGE, &made));
  const Texture texture(made);
  check(ktxTexture_SetImageFromMemory(ktxTexture(made), 0, 0, 0, image.rgba.data(), image.rgba.size()));
  check(ktxTexture2_CompressBasis(made, 128));

  ktx_uint8_t* bytes = nullptr;
  ktx_size_t size = 0;
  check(ktxTexture_WriteToMemory(ktxTexture(made), &bytes, &size));
  std::vector<std::uint8_t> file(bytes, bytes + size);
  std::free(bytes);
  return file;
}

std::vector<std::uint8_t> unpack_texture(const std::vector<std::uint8_t>& ktx2) {
  ZoneScoped;
  ktxTexture2* made = nullptr;
  check(ktxTexture2_CreateFromMemory(ktx2.data(), ktx2.size(), KTX_TEXTURE_CREATE_LOAD_IMAGE_DATA_BIT, &made));
  const Texture texture(made);
  if (ktxTexture2_NeedsTranscoding(made)) check(ktxTexture2_TranscodeBasis(made, KTX_TTF_BC7_RGBA, 0));
  const ktx_uint8_t* bytes = ktxTexture_GetData(ktxTexture(made));
  return {bytes, bytes + ktxTexture_GetDataSize(ktxTexture(made))};
}
