# What `files` and `gui` take out of `build.cmake`, 2027-01-01

[A study of sixty projects](no-cmake.md) ranks what still asks for a `build.cmake`. [one-system.md](one-system.md) and [templates-tests-includes.md](templates-tests-includes.md) took out its first six steps. This note is about the next two: files beside the program (24 projects) and programs with windows (27), [manifest.md](../contracts/manifest.md).

None of the six large ports has either, so they stay as they were. What the two keys are for is in the others, of which the study ported one. So three small projects were made in the shape of real ones, first with the `build.cmake` that they needed, then with the keys. `tests/e2e/test_files_and_gui.py`, class `Ports`, builds the second form on every system of CI. Lines are counted without comments and empty ones. The first form was built and run on macOS with `mud` before this step.

| In the shape of | Before | Now | What went |
|---|---:|---:|---|
| raylib-game-template | 2 | **0** | Its resources beside it. This is all that the study's port had |
| cppcheck | 3 | **0** | Three folders with data beside it. The rest of its `build.cmake`, about 40 lines by the study's estimate, was not ported |
| julius | 19 | **0** | No console on Windows, a bundle with an icon and a version on macOS, its maps in both. One line stays if it keeps its own identifier, `com.github.bvschaik.julius`. The rest of its 45 was not ported |

Two things the lines before did not do: a file that was edited was copied again only when the program was linked again, and `mud run` could not start the bundle.

## The lines that went

**raylib-game-template**

```cmake
add_custom_command(TARGET bin_raylib_game POST_BUILD COMMAND "${CMAKE_COMMAND}" -E copy_directory
  "${MUD_PROJECT_DIR}/src/resources" "$<TARGET_FILE_DIR:bin_raylib_game>/resources")
```

```toml
[[bin]]
name = "raylib_game"
main = "src/raylib_game.c"
files = ["src/resources"]
```

**cppcheck**

```cmake
foreach(folder addons cfg platforms)
  add_custom_command(TARGET bin_cppcheck POST_BUILD COMMAND "${CMAKE_COMMAND}" -E copy_directory "${MUD_PROJECT_DIR}/${folder}" "$<TARGET_FILE_DIR:bin_cppcheck>/${folder}")
endforeach()
```

```toml
files = ["addons", "cfg", "platforms"]
```

**julius**

```cmake
set_target_properties(bin_julius PROPERTIES WIN32_EXECUTABLE ON)
if(MSVC)
  target_link_options(bin_julius PRIVATE /ENTRY:mainCRTStartup)
endif()
set(data "$<TARGET_FILE_DIR:bin_julius>")
if(APPLE)
  set_target_properties(bin_julius PROPERTIES
    MACOSX_BUNDLE ON
    MACOSX_BUNDLE_BUNDLE_NAME "julius"
    MACOSX_BUNDLE_GUI_IDENTIFIER "com.github.bvschaik.julius"
    MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}"
    MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}"
    MACOSX_BUNDLE_ICON_FILE "julius.icns")
  target_sources(bin_julius PRIVATE "${MUD_PROJECT_DIR}/res/julius.icns")
  set_source_files_properties("${MUD_PROJECT_DIR}/res/julius.icns" PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
  set(data "$<TARGET_BUNDLE_CONTENT_DIR:bin_julius>/Resources")
endif()
add_custom_command(TARGET bin_julius POST_BUILD COMMAND "${CMAKE_COMMAND}" -E copy_directory
  "${MUD_PROJECT_DIR}/res/maps" "${data}/maps")
```

```toml
[[bin]]
name = "julius"
main = "src/platform/julius.c"
gui = true
files = ["res/maps"]

[bin.macos]
files = ["res/julius.icns"]
```

## What is left, and why

- **Only one of the two halves of `gui`.** Of the 27, 15 have both, 6 only a program without a console and 6 only a bundle. `build.cmake` switches the other half off in one line.
- **Files that a build makes**, such as compiled shaders: they have a command of their own in `build.cmake` already, which can put them where they belong.
- **DLLs beside the program.** Those of `[dependencies]` are there by themselves.
- **Signing, and an installer.**
