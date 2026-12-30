"""Builds the libraries and the program of tests/measure as one variant: build.py <variant> <out>."""
import os, shutil, subprocess, sys
from pathlib import Path
HERE = Path(__file__).resolve().parent
name, out = sys.argv[1], Path(sys.argv[2]).resolve()
WIN = os.name == "nt"
# variant: build type and flags of the libraries, build type of the program
VARIANTS = {
    "today": ("Debug", "/Ob0 /Od /RTC1", "Debug"), "optimised": ("Debug", "/O2 /Ob2", "Debug"),
    "optimised-ndebug": ("Debug", "/O2 /Ob2 /DNDEBUG", "Debug"), "release": ("Release", None, "Release"),
} if WIN else {
    "today": ("RelWithDebInfo", "-O2 -DNDEBUG", "Debug"), "optimised": ("RelWithDebInfo", "-O2", "Debug"),
    "unoptimised": ("Debug", "", "Debug"), "release": ("Release", None, "Release"),
}
kind, flags, program = VARIANTS[name]
work = Path("w").resolve(); prefix = work / "p"
def run(*args): print("+", *args, flush=True); subprocess.run([str(a) for a in args], check=True)
def build(source, folder, kind, *more):
    run("cmake", "-S", source, "-B", work / folder, "-G", "Ninja", f"-DCMAKE_BUILD_TYPE={kind}", f"-DCMAKE_INSTALL_PREFIX={prefix}",
        f"-DCMAKE_PREFIX_PATH={prefix}", "-DCMAKE_POLICY_DEFAULT_CMP0091=NEW", "-DBUILD_SHARED_LIBS=OFF", *more)
    run("cmake", "--build", work / folder)
own = [] if flags is None else [f"-DCMAKE_{l}_FLAGS_{kind.upper()}={flags}" for l in ("C", "CXX")]
os.environ["GIT_LFS_SKIP_SMUDGE"] = "1"
work.mkdir()
for url, tag, folder in (("jrouwe/JoltPhysics", "v5.7.0", "jolt"), ("KhronosGroup/KTX-Software", "v4.4.2", "ktx")):
    run("git", "clone", "-q", "--depth", "1", "-b", tag, f"https://github.com/{url}", work / folder)
off = [f"-D{o}=OFF" for o in ("DEBUG_RENDERER_IN_DEBUG_AND_RELEASE FLOATING_POINT_EXCEPTIONS_ENABLED PROFILER_IN_DEBUG_AND_RELEASE ENABLE_ALL_WARNINGS "
       "INTERPROCEDURAL_OPTIMIZATION JPH_USE_DX12 JPH_USE_MTL JPH_USE_VK OVERRIDE_CXX_FLAGS TARGET_VIEWER USE_STATIC_MSVC_RUNTIME_LIBRARY GENERATE_DEBUG_SYMBOLS "
       "TARGET_UNIT_TESTS TARGET_HELLO_WORLD TARGET_PERFORMANCE_TEST TARGET_SAMPLES").split()]
build(work / "jolt/Build", "jb", kind, *own, *off)
run("cmake", "--install", work / "jb")
build(work / "ktx", "kb", kind, *own, "-DKTX_FEATURE_TESTS=OFF", "-DKTX_FEATURE_TOOLS=OFF", "-DKTX_GIT_VERSION_FULL=v4.4.2")
run("cmake", "--install", work / "kb")
build(HERE / "work", "wb", kind, *own)
run("cmake", "--install", work / "wb")
build(HERE, "b", program)
out.mkdir(parents=True)
suffix = ".exe" if WIN else ""
shutil.copy(work / "b" / f"bench{suffix}", out / f"{name}{suffix}")
shutil.copy(prefix / "bin" / f"unchecked{suffix}", out / f"{name}-unchecked{suffix}")
