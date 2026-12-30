## Use it

Most programs need no loader to build: [volk](../volk) loads the one of the machine when the program starts. Add this one so that a program finds a loader on a machine that has none, above all on macOS. With `mud run` and `mud test`, volk then finds this one, and so does a program that links `Vulkan::Loader`.

The loader draws nothing. It looks for a driver:

- **Linux:** in the machine's folders, `/usr/share/vulkan/icd.d` among them, where the driver of the graphics card or `mesa-vulkan-drivers` is.
- **Windows:** in the registry, where the graphics driver is.
- **macOS:** the machine has none. Add [moltenvk](../moltenvk), whose notes say how the loader finds it.

For the checks that Vulkan itself leaves out, add [vulkan-validationlayers](../vulkan-validationlayers).

## Warnings

- **On Windows, do not give `vulkan-1.dll` to others with your program.** It comes with the graphics driver, and Windows prefers the copy beside the program to that one, however old it is.
