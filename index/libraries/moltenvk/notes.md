## Use it

There are two ways, and a program with [volk](../volk) needs the second.

**Linked into the program.** `mud add moltenvk` gives a static library. Vulkan's functions are then in the program, which calls them directly and is one file to give to others. There is no loader, so no validation layer either. It cannot be linked beside volk, which defines the same names.

**Loaded when the program starts**, as a driver:

```toml
[dependencies]
moltenvk = { version = "1.4.2", options = { BUILD_SHARED_LIBS = true } }
```

volk finds this `libMoltenVK.dylib` in `mud run` and `mud test` by itself. For validation layers, add [vulkan-loader](../vulkan-loader), which volk then takes first, and tell it where the driver is. In `build.cmake`:

```cmake
if(APPLE)
  find_file(VULKAN_DRIVER MoltenVK_icd.json PATH_SUFFIXES share/vulkan/icd.d REQUIRED)
  target_compile_definitions(bin_game PRIVATE VULKAN_DRIVER="${VULKAN_DRIVER}")
endif()
```

and in the program, before its first call of Vulkan:

```cpp
#ifdef VULKAN_DRIVER
  setenv("VK_ADD_DRIVER_FILES", VULKAN_DRIVER, 1);
#endif
```

The loader names a driver such as this one only to an instance that asks for `VK_KHR_portability_enumeration`. [vk-bootstrap](../vk-bootstrap) does.

## What you get

- The [spirv-tools](../spirv-tools) of this index, and the SPIRV-Cross that this MoltenVK is written for, inside it. A project can use another [spirv-cross](../spirv-cross) beside it.
- No use of Metal's private interfaces, so that the App Store takes a program with it.

## Platforms

On Linux and Windows `mud` leaves it out, so a project for all three needs no condition in `mud.toml`.

## Warnings

- **The path in the example is one of this machine.** For others, put `libMoltenVK.dylib` and its manifest into the application's bundle: the loader looks in `Contents/Resources/vulkan/icd.d`.
- **On a virtual Intel Mac**, such as GitHub's `macos-15-intel`, the program ends with SIGABRT and no message at the first `vkCreateInstance`. Apple's Metal driver for such machines lacks a part that MoltenVK asks for. Set `MVK_CONFIG_USE_METAL_ARGUMENT_BUFFERS=0` in the environment there, and only there: it lowers how many resources a shader can use.
