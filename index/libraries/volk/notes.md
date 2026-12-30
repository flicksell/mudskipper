## Use it

One file of your program holds volk's code:

```cpp
#define VOLK_IMPLEMENTATION
#include <volk.h>
```

Include `volk.h` before other headers that include Vulkan's, or define `VK_NO_PROTOTYPES` for the whole program.

## Platforms

`volkInitialize` looks for the Vulkan loader of the machine. It fails, and nothing else happens, where there is none.

- **Linux:** `libvulkan1` and a driver such as `mesa-vulkan-drivers` on Debian and Ubuntu.
- **Windows:** the loader comes with the graphics driver.
- **macOS:** [moltenvk](../moltenvk) as a shared library, with [vulkan-loader](../vulkan-loader) for validation layers. Without them, the [Vulkan SDK](https://vulkan.lunarg.com), or MoltenVK from Homebrew, whose folder is not searched by itself: link the program with `-Wl,-rpath,/opt/homebrew/lib`.

To have Vulkan check what a program does, add [vulkan-validationlayers](../vulkan-validationlayers).
