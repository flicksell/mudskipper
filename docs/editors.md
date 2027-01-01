# Set up your editor

Your editor needs to know where the headers of your libraries are. `mud build` writes that into `compile_commands.json`, in your project's folder. Build once after you clone a project, and again after `mud add`.

| Editor | What to do |
|---|---|
| Neovim, Helix, Zed, Emacs, or VS Code with the clangd extension | Nothing. They read the file by themselves |
| VS Code with Microsoft's C/C++ extension | Add the setting below |
| CLion | Open `compile_commands.json` as a project |
| Visual Studio | It can't read the file. You can still debug: open the program in `.mud/build/dev/bin/` with *File > Open > Project/Solution* |

For Microsoft's extension, put this into `.vscode/settings.json`:

```json
{ "C_Cpp.default.compileCommands": "${workspaceFolder}/compile_commands.json" }
```

## Workspaces

In a [workspace](workspaces.md), one `compile_commands.json` in the top folder has the files of every member. Editors with clangd find it from a member's folder as well. With Microsoft's extension or CLion, open the top folder.

## CMake projects

CLion and Visual Studio can open your `CMakeLists.txt`, but they run CMake without `mud`. They won't find a library that you added with `mud add`. Open `compile_commands.json` instead, and build with `mud build`.
