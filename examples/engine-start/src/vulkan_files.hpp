#pragma once

// Tells the Vulkan loader where the libraries of this build are that it loads by itself: the validation
// layer in a debug build, and the driver on macOS. To be called before anything of Vulkan. For a program
// that others get, leave both out of build.cmake and put the driver into the application's bundle.
void name_vulkan_files();
