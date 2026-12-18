"""Library table for the interception spike. THROWAWAY.

Each entry is what a user would write in mud.toml (a git URL and a tag) plus,
where the recipe-less flow turned out to need them, the extra facts a recipe
would have to carry. Every extra fact is a finding and is listed in REPORT.md:

  options   CMake options that had to be passed
  finds     CMake package names that map to this library (name map)
  subdir    CMakeLists.txt is not at the repository root
  targets   explicit targets, where the default-target rule cannot choose
  aliases   target names a FetchContent consumer expects ("alias=imported target")
  root      other packages the root manifest names in this test
  variant   a second configuration of a library already in the table
"""

def gh(repo, tag):
    return {"git": f"https://github.com/{repo}", "tag": tag}


C = "c"
CXX = "cxx"

LIBS = {
    "fmt": {
        **gh("fmtlib/fmt", "12.2.1"),
        "consumer": (CXX, '#include <fmt/format.h>\nint main(){ return fmt::format("{}", 42) == "42" ? 0 : 1; }\n'),
    },
    "spdlog": {
        **gh("gabime/spdlog", "v1.17.0"),
        "consumer": (CXX, '#include <spdlog/spdlog.h>\nint main(){ spdlog::info("hello {}", 1); return 0; }\n'),
    },
    "spdlog-extfmt": {
        **gh("gabime/spdlog", "v1.17.0"),
        "variant": "spdlog",
        "options": {"SPDLOG_FMT_EXTERNAL": "ON"},
        "consumer": (CXX, '#include <spdlog/spdlog.h>\nint main(){ spdlog::info("hello {}", 1); return 0; }\n'),
    },
    "zlib": {
        **gh("madler/zlib", "v1.3.2"),
        "options": {"ZLIB_BUILD_SHARED": "OFF"},   # builds a .dylib as well, whatever BUILD_SHARED_LIBS says
        "finds": ["ZLIB"],
        "module_only": ["ZLIB"],   # its static-only config file is broken; use CMake's FindZLIB
        "consumer": (C, '#include <zlib.h>\nint main(void){ return zlibVersion()[0] == \'1\' ? 0 : 1; }\n'),
    },
    "libpng": {
        **gh("pnggroup/libpng", "v1.6.59"),
        "options": {"PNG_SHARED": "OFF", "PNG_FRAMEWORK": "OFF"},   # same; PNG::PNG is the framework otherwise
        "finds": ["PNG"],
        "consumer": (C, '#include <png.h>\nint main(void){ png_structp p = png_create_read_struct(PNG_LIBPNG_VER_STRING, 0, 0, 0); return p ? 0 : 1; }\n'),
    },
    "nlohmann_json": {
        **gh("nlohmann/json", "v3.12.0"),
        "consumer": (CXX, '#include <nlohmann/json.hpp>\nint main(){ auto j = nlohmann::json::parse("[1,2]"); return j.size() == 2 ? 0 : 1; }\n'),
    },
    "catch2": {
        **gh("catchorg/Catch2", "v3.16.1"),
        "consumer": (CXX, '#include <catch2/catch_session.hpp>\n#include <catch2/catch_test_macros.hpp>\nTEST_CASE("x"){ REQUIRE(1 + 1 == 2); }\nint main(int c, char** v){ return Catch::Session().run(c, v); }\n'),
    },
    "googletest": {
        **gh("google/googletest", "v1.18.0"),
        "finds": ["GTest"],
        "consumer": (CXX, '#include <gtest/gtest.h>\nTEST(a, b){ EXPECT_EQ(1, 1); }\nint main(int c, char** v){ testing::InitGoogleTest(&c, v); return RUN_ALL_TESTS(); }\n'),
    },
    "glfw": {
        **gh("glfw/glfw", "3.5.1"),
        "finds": ["glfw3"],
        "consumer": (C, '#include <GLFW/glfw3.h>\nint main(void){ return glfwGetVersionString() ? 0 : 1; }\n'),
    },
    "sdl3": {
        **gh("libsdl-org/SDL", "release-3.4.22"),
        "consumer": (C, '#include <SDL3/SDL.h>\nint main(void){ return SDL_GetVersion() > 0 ? 0 : 1; }\n'),
    },
    "sdl3_image": {
        **gh("libsdl-org/SDL_image", "release-3.4.10"),
        "consumer": (C, '#include <SDL3/SDL.h>\n#include <SDL3_image/SDL_image.h>\nint main(void){ return IMG_Version() > 0 ? 0 : 1; }\n'),
    },
    "sdl3_image-png-jpeg": {
        **gh("libsdl-org/SDL_image", "release-3.4.10"),
        "variant": "sdl3_image",
        "root": ["libpng", "libjpeg-turbo", "zlib"],
        "options": {"SDLIMAGE_DEPS_SHARED": "OFF"},   # by default it wants to dlopen a shared libpng
        "consumer": (C, '#include <SDL3/SDL.h>\n#include <SDL3_image/SDL_image.h>\nint main(void){ return IMG_Version() > 0 ? 0 : 1; }\n'),
    },
    "freetype": {
        **gh("freetype/freetype", "VER-2-15-0"),
        "consumer": (C, '#include <ft2build.h>\n#include FT_FREETYPE_H\nint main(void){ FT_Library l; if (FT_Init_FreeType(&l)) return 1; FT_Done_FreeType(l); return 0; }\n'),
    },
    "freetype-zlib-png": {
        **gh("freetype/freetype", "VER-2-15-0"),
        "variant": "freetype",
        "root": ["zlib", "libpng"],
        "consumer": (C, '#include <ft2build.h>\n#include FT_FREETYPE_H\nint main(void){ FT_Library l; if (FT_Init_FreeType(&l)) return 1; FT_Done_FreeType(l); return 0; }\n'),
    },
    "libjpeg-turbo": {
        **gh("libjpeg-turbo/libjpeg-turbo", "3.2.2"),
        "finds": ["JPEG"],
        "options": {"ENABLE_SHARED": "OFF"},
        "targets": ["libjpeg-turbo::jpeg-static"],
        "consumer": (C, '#include <stdio.h>\n#include <jpeglib.h>\nint main(void){ struct jpeg_compress_struct c; struct jpeg_error_mgr e; c.err = jpeg_std_error(&e); jpeg_create_compress(&c); jpeg_destroy_compress(&c); return 0; }\n'),
    },
    "curl": {
        **gh("curl/curl", "curl-8_24_0"),
        # recipe-less it stops at find_package(OpenSSL REQUIRED), then find_package(Libpsl REQUIRED)
        "options": {"CURL_ENABLE_SSL": "OFF", "CURL_USE_LIBPSL": "OFF"},
        "consumer": (C, '#include <curl/curl.h>\nint main(void){ return curl_version() ? 0 : 1; }\n'),
    },
    "yaml-cpp": {
        **gh("jbeder/yaml-cpp", "yaml-cpp-0.9.0"),
        "consumer": (CXX, '#include <yaml-cpp/yaml.h>\nint main(){ YAML::Node n = YAML::Load("[1,2,3]"); return n.size() == 3 ? 0 : 1; }\n'),
    },
    "pugixml": {
        **gh("zeux/pugixml", "v1.16"),
        "consumer": (CXX, '#include <pugixml.hpp>\nint main(){ pugi::xml_document d; return d.load_string("<a/>") ? 0 : 1; }\n'),
    },
    "glm": {
        **gh("g-truc/glm", "1.0.3"),
        "consumer": (CXX, '#include <glm/glm.hpp>\nint main(){ glm::vec3 v(1, 2, 3); return glm::dot(v, v) == 14.f ? 0 : 1; }\n'),
    },
    "cxxopts": {
        **gh("jarro2783/cxxopts", "v3.3.1"),
        "consumer": (CXX, '#include <cxxopts.hpp>\nint main(int c, char** v){ cxxopts::Options o("x"); o.add_options()("h,help", "h"); auto r = o.parse(c, v); return (int)r.count("help"); }\n'),
    },
    "tinyxml2": {
        **gh("leethomason/tinyxml2", "11.0.0"),
        "consumer": (CXX, '#include <tinyxml2.h>\nint main(){ tinyxml2::XMLDocument d; return d.Parse("<a/>") == tinyxml2::XML_SUCCESS ? 0 : 1; }\n'),
    },
    "abseil": {
        **gh("abseil/abseil-cpp", "20260817.0"),
        "finds": ["absl"],
        "targets": ["absl::strings"],
        "consumer": (CXX, '#include <absl/strings/str_cat.h>\nint main(){ return absl::StrCat("a", 1) == "a1" ? 0 : 1; }\n'),
    },
    "protobuf": {
        **gh("protocolbuffers/protobuf", "v37.0"),
        "targets": ["protobuf::libprotobuf"],
        "consumer": (CXX, '#include <google/protobuf/descriptor.h>\nint main(){ return google::protobuf::DescriptorPool::generated_pool() ? 0 : 1; }\n'),
    },
    "re2": {
        **gh("google/re2", "2026-12-08"),
        "consumer": (CXX, '#include <re2/re2.h>\nint main(){ return RE2::FullMatch("hello", "h.*o") ? 0 : 1; }\n'),
    },
    "cpr": {
        **gh("libcpr/cpr", "1.15.1"),
        # recipe-less: no SSL backend (OpenSSL is not a CMake project); then its curl wants libpsl built with meson
        # With its curl substituted through FetchContent it installs no cprConfig.cmake, so:
        "options": {"CPR_ENABLE_SSL": "OFF", "CPR_USE_SYSTEM_CURL": "ON"},
        "consumer": (CXX, '#include <cpr/cpr.h>\nint main(){ cpr::Url u{"http://localhost"}; return u.str().empty() ? 1 : 0; }\n'),
    },
    "ada": {
        **gh("ada-url/ada", "v4.1.1"),
        "consumer": (CXX, '#include <ada.h>\nint main(){ auto u = ada::parse<ada::url_aggregator>("https://example.com/a"); return u ? 0 : 1; }\n'),
    },
    "ada-tools": {
        **gh("ada-url/ada", "v4.1.1"),
        "variant": "ada",
        "options": {"ADA_TOOLS": "ON"},   # switches on the CPM.cmake path (cxxopts, fmt)
        "consumer": (CXX, '#include <ada.h>\nint main(){ auto u = ada::parse<ada::url_aggregator>("https://example.com/a"); return u ? 0 : 1; }\n'),
    },
    "libzmq": {
        **gh("zeromq/libzmq", "v4.3.5"),
        "finds": ["ZeroMQ"],
        # recipe-less it works, but the default-target rule picks `libzmq`, the shared library
        "options": {"BUILD_SHARED": "OFF"},
        "targets": ["libzmq-static"],
        "consumer": (C, '#include <zmq.h>\nint main(void){ void* c = zmq_ctx_new(); zmq_ctx_term(c); return 0; }\n'),
    },
    "libsndfile": {
        **gh("libsndfile/libsndfile", "1.2.2"),
        "finds": ["SndFile"],
        "consumer": (C, '#include <sndfile.h>\nint main(void){ return sf_version_string() ? 0 : 1; }\n'),
    },
    "raylib": {
        **gh("raysan5/raylib", "6.2"),
        "consumer": (C, '#include <raylib.h>\nint main(void){ return ColorToInt(RED) != 0 ? 0 : 1; }\n'),
    },
    "gflags": {
        **gh("gflags/gflags", "v2.2.2"),
        "consumer": (CXX, '#include <gflags/gflags.h>\nDEFINE_bool(x, false, "x");\nint main(int c, char** v){ gflags::ParseCommandLineFlags(&c, &v, true); return FLAGS_x; }\n'),
    },
    "libogg": {
        **gh("xiph/ogg", "v1.3.6"),
        "finds": ["Ogg"],
        "consumer": (C, '#include <ogg/ogg.h>\nint main(void){ ogg_sync_state s; ogg_sync_init(&s); ogg_sync_clear(&s); return 0; }\n'),
    },
    "glog": {
        **gh("google/glog", "v0.7.1"),
        "consumer": (CXX, '#include <glog/logging.h>\nint main(int, char** v){ google::InitGoogleLogging(v[0]); LOG(INFO) << "x"; return 0; }\n'),
    },
    "benchmark": {
        **gh("google/benchmark", "v1.10.0"),
        "options": {"BENCHMARK_ENABLE_TESTING": "OFF"},
        "consumer": (CXX, '#include <benchmark/benchmark.h>\nstatic void B(benchmark::State& s){ for (auto _ : s) {} }\nBENCHMARK(B)->Iterations(10);\nBENCHMARK_MAIN();\n'),
    },
    "zstd": {
        **gh("facebook/zstd", "v1.6.0"),
        "options": {"ZSTD_BUILD_SHARED": "OFF"},
        "targets": ["zstd::libzstd_static"],
        "consumer": (C, '#include <zstd.h>\nint main(void){ return ZSTD_versionNumber() > 0 ? 0 : 1; }\n'),
    },
    "expat": {
        **gh("libexpat/libexpat", "R_2_11_0"),
        "subdir": "expat",
        "consumer": (C, '#include <expat.h>\nint main(void){ XML_Parser p = XML_ParserCreate(0); XML_ParserFree(p); return 0; }\n'),
    },
    "box2d": {
        **gh("erincatto/box2d", "v3.2.0"),
        "options": {"BOX2D_SAMPLES": "OFF"},
        "consumer": (C, '#include <box2d/box2d.h>\nint main(void){ b2WorldDef d = b2DefaultWorldDef(); b2WorldId w = b2CreateWorld(&d); b2DestroyWorld(w); return 0; }\n'),
    },
    "box2d-samples": {
        **gh("erincatto/box2d", "v3.2.0"),
        "variant": "box2d",
        "vendor": "*",   # samples FetchContent glfw (in the store) and imgui, enkiTS, ... (no CMake packages)
        "consumer": (C, '#include <box2d/box2d.h>\nint main(void){ b2WorldDef d = b2DefaultWorldDef(); b2WorldId w = b2CreateWorld(&d); b2DestroyWorld(w); return 0; }\n'),
    },
    "cpp-lazy": {
        **gh("Kaaserne/cpp-lazy", "v9.0.1"),
        # install rules are off by default; and its installed config expects the fmt it
        # fetched to be installed beside it, which is no longer true once mud substitutes fmt
        "options": {"CPP_LAZY_INSTALL": "ON", "CPP_LAZY_USE_INSTALLED_FMT": "ON"},
        "find_vars": {"CPP_LAZY_USE_INSTALLED_FMT": "ON"},   # its installed config reads this from the consumer
        "consumer": (CXX, '#include <Lz/map.hpp>\n#include <vector>\nint main(){ std::vector<int> v{1, 2}; int s = 0; for (int x : lz::map(v, [](int i){ return i * 2; })) s += x; return s == 6 ? 0 : 1; }\n'),
    },
    "boost": {
        "url": "https://github.com/boostorg/boost/releases/download/boost-1.93.0/boost-1.93.0-cmake.tar.xz",
        "tag": "boost-1.93.0",
        "targets": ["Boost::filesystem"],
        "consumer": (CXX, '#include <boost/filesystem.hpp>\nint main(){ return boost::filesystem::path("/a/b").filename() == "b" ? 0 : 1; }\n'),
    },
}

# The draft's system allowlist, for macOS.
SYSTEM_ALLOWLIST = ["Threads", "OpenGL", "OpenMP"]

# Not in the draft. "Packages" that are build tools or CMake helper modules, not
# libraries. Answering them "not found" breaks configures outright (libzmq calls
# pkg_check_modules after an optional find_package(PkgConfig)).
TOOL_ALLOWLIST = ["PkgConfig", "Git", "Perl", "Python3", "Python", "PythonInterp"]
