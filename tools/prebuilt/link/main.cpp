// Uses the libraries of another machine's store across every kind of boundary that could break:
// strings and containers by value, exceptions, virtual functions, threads, and plain C.
#include <chrono>
#include <iostream>
#include <memory>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include <absl/container/flat_hash_map.h>
#include <absl/strings/str_cat.h>
#include <absl/strings/str_format.h>
#include <absl/strings/str_split.h>
#include <absl/synchronization/mutex.h>
#include <absl/time/time.h>
#include <fmt/chrono.h>
#include <fmt/format.h>
#include <glslang/Public/ResourceLimits.h>
#include <glslang/Public/ShaderLang.h>
#include <glslang/SPIRV/GlslangToSpv.h>
#include <imgui.h>
#include <nlohmann/json.hpp>
#include <openssl/evp.h>
#include <openssl/rand.h>
#include <png.h>
#include <spdlog/sinks/ostream_sink.h>
#include <spdlog/spdlog.h>
#include <zlib.h>

static int failures = 0;
static void check(const char* what, bool good) {
  std::cout << what << std::endl;
  if (!good) {
    ++failures;
    std::cout << "WRONG " << what << "\n";
  }
}

int main() {
  check("fmt", fmt::format("{:>8.3f}|{}", 3.14159, std::string("text")) == "   3.142|text");
  bool caught = false;
  try {
    (void)fmt::vformat("{:d}", fmt::make_format_args("no number"));
  } catch (const fmt::format_error&) {
    caught = true;
  }
  check("fmt exception", caught);

  std::ostringstream stream;
  auto logger = std::make_shared<spdlog::logger>("test", std::make_shared<spdlog::sinks::ostream_sink_mt>(stream));
  logger->set_pattern("%l %v");
  logger->warn("number {}", 42);
  logger->flush();
  check("spdlog", stream.str().rfind("warning number 42", 0) == 0);

  absl::flat_hash_map<std::string, std::vector<std::string>> map;
  for (int i = 0; i < 1000; ++i) {
    map[absl::StrCat("key", i)] = absl::StrSplit("a,b,c", ',');
  }
  check("absl map", map.size() == 1000 && map["key7"].size() == 3);
  check("absl format", absl::StrFormat("%05d %s", 42, std::string("x")) == "00042 x");
  check("absl time", absl::FormatDuration(absl::Seconds(90)) == "1m30s");
  absl::Mutex mutex;
  int counted = 0;
  std::vector<std::thread> threads;
  for (int t = 0; t < 4; ++t) {
    threads.emplace_back([&] {
      for (int i = 0; i < 1000; ++i) {
        absl::MutexLock lock(mutex);
        ++counted;
      }
    });
  }
  for (auto& thread : threads) {
    thread.join();
  }
  check("absl mutex", counted == 4000);

  check("json", nlohmann::json::parse(R"({"a":[1,2.5,"x"]})")["a"].size() == 3);

  std::string plain(100000, 'z');
  uLongf size = compressBound(static_cast<uLong>(plain.size()));
  std::vector<Bytef> packed(size);
  compress(packed.data(), &size, reinterpret_cast<const Bytef*>(plain.data()), static_cast<uLong>(plain.size()));
  std::vector<Bytef> back(plain.size());
  uLongf back_size = static_cast<uLongf>(back.size());
  check("zlib", uncompress(back.data(), &back_size, packed.data(), size) == Z_OK && back[5] == 'z');

  png_image image{};
  image.version = PNG_IMAGE_VERSION;
  image.width = image.height = 64;
  image.format = PNG_FORMAT_RGBA;
  std::vector<png_byte> pixels(64 * 64 * 4, 200);
  png_alloc_size_t bytes = 0;
  png_image_write_to_memory(&image, nullptr, &bytes, 0, pixels.data(), 0, nullptr);
  std::vector<png_byte> file(bytes);
  check("png", png_image_write_to_memory(&image, file.data(), &bytes, 0, pixels.data(), 0, nullptr) != 0 && bytes > 60);

  unsigned char sum[32];
  unsigned int length = 0;
  check("openssl", EVP_Digest("abc", 3, sum, &length, EVP_sha256(), nullptr) == 1 && length == 32 && sum[0] == 0xba);
  check("openssl random", RAND_bytes(sum, sizeof sum) == 1);

  ImGui::CreateContext();
  ImGui::GetIO().DisplaySize = ImVec2(640, 480);
  ImGui::GetIO().BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
  ImGui::NewFrame();
  ImGui::Begin("window");
  ImGui::Text("text %d", 3);
  ImGui::End();
  ImGui::Render();
  check("imgui", ImGui::GetDrawData()->Valid);
  ImGui::DestroyContext();

  glslang::InitializeProcess();
  {
    const char* source = "#version 450\nlayout(location=0) out vec4 c; void main() { c = vec4(1.0); }";
    glslang::TShader shader(EShLangFragment);
    shader.setStrings(&source, 1);
    shader.setEnvInput(glslang::EShSourceGlsl, EShLangFragment, glslang::EShClientVulkan, 100);
    shader.setEnvClient(glslang::EShClientVulkan, glslang::EShTargetVulkan_1_2);
    shader.setEnvTarget(glslang::EShTargetSpv, glslang::EShTargetSpv_1_5);
    const auto messages = static_cast<EShMessages>(EShMsgSpvRules | EShMsgVulkanRules);
    const bool parsed = shader.parse(GetDefaultResources(), 450, false, messages);
    glslang::TProgram program;
    program.addShader(&shader);
    std::vector<unsigned int> words;
    if (parsed && program.link(messages)) {
      glslang::GlslangToSpv(*program.getIntermediate(EShLangFragment), words);
    }
    check("glslang", !words.empty() && words[0] == 0x07230203);
  }
  glslang::FinalizeProcess();
  std::cout << (failures == 0 ? "ALL GOOD" : "FAILED") << "\n";
  return failures;
}
