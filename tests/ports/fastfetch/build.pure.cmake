set(gen "${CMAKE_BINARY_DIR}/written")
target_include_directories(fastfetch PUBLIC "${gen}")
function(as_c_string text result)
  string(REGEX REPLACE "\n$" "" text "${text}")
  string(REPLACE "\\" "\\\\" text "${text}")
  string(REPLACE "\n" "\\n" text "${text}")
  string(REPLACE "\"" "\\\"" text "${text}")
  set(${result} "\"${text}\"" PARENT_SCOPE)
endfunction()

# The version, the folders of the system and the text of --help
set(PROJECT_VERSION_TWEAK_NUM 0)
set(PROJECT_HOMEPAGE_URL "https://github.com/fastfetch-cli/fastfetch")
set(PROJECT_DESCRIPTION "Fast neofetch-like system information tool")
set(PROJECT_LICENSE "MIT license")
set(TARGET_DIR_USR /usr)
set(TARGET_DIR_HOME /home)
if(APPLE)
  set(TARGET_DIR_HOME /Users)
endif()
set(TARGET_DIR_ETC /etc)
set(CMAKE_INSTALL_SYSCONFDIR /etc)
configure_file("${MUD_PROJECT_DIR}/src/fastfetch_config.h.in" "${gen}/fastfetch_config.h" @ONLY)
find_package(Python3 REQUIRED COMPONENTS Interpreter)
execute_process(COMMAND "${Python3_EXECUTABLE}" -c "import json,sys;json.dump(json.load(sys.stdin),sys.stdout,separators=(',',':'))"
  INPUT_FILE "${MUD_PROJECT_DIR}/doc/help.json" OUTPUT_VARIABLE help)
as_c_string("${help}" DATATEXT_JSON_HELP)
set(DEFAULT_STRUCTURE "Title:Separator:OS:Host:Kernel:Uptime:Packages:Shell:Display:DE:WM:WMTheme:Theme:Icons:Font:Cursor:Terminal:TerminalFont:CPU:GPU:Memory:Swap:Disk:LocalIp:Battery:PowerAdapter:Locale:Break:Colors")
configure_file("${MUD_PROJECT_DIR}/src/fastfetch_datatext.h.in" "${gen}/fastfetch_datatext.h" @ONLY)

# The logos
file(GLOB logos CONFIGURE_DEPENDS "${MUD_PROJECT_DIR}/src/logo/ascii/[a-z_]/*.txt")
set(all "#pragma once\n#pragma GCC diagnostic ignored \"-Wtrigraphs\"\n\n")
foreach(logo IN LISTS logos)
  file(READ "${logo}" text)
  as_c_string("${text}" text)
  get_filename_component(name "${logo}" NAME_WE)
  string(TOUPPER "${name}" name)
  string(APPEND all "#define FASTFETCH_DATATEXT_LOGO_${name} ${text}\n")
endforeach()
file(GENERATE OUTPUT "${gen}/logo_builtin.h" CONTENT "${all}")

set_target_properties(${MUD_TARGETS} PROPERTIES C_EXTENSIONS ON INTERPROCEDURAL_OPTIMIZATION_RELEASE ON)
set_tests_properties(edid PROPERTIES TIMEOUT 30)
foreach(target IN LISTS MUD_TARGETS)
  target_compile_options(${target} PRIVATE $<$<CONFIG:Debug>:-fno-omit-frame-pointer> $<$<CONFIG:Release>:-fno-asynchronous-unwind-tables>)
endforeach()
target_link_options(fastfetch PUBLIC $<$<CONFIG:Debug>:-rdynamic>)

if(APPLE)
  # Two systems' ways to read the firmware, by processor
  file(GLOB others "${MUD_PROJECT_DIR}/src/detection/bios/*_apple.c" "${MUD_PROJECT_DIR}/src/detection/board/*_apple.c"
    "${MUD_PROJECT_DIR}/src/detection/chassis/*_apple.c" "${MUD_PROJECT_DIR}/src/detection/host/*_apple.c"
    "${MUD_PROJECT_DIR}/src/detection/physicalmemory/*_apple.m")
  if(CMAKE_SYSTEM_PROCESSOR STREQUAL "x86_64")
    set_source_files_properties(${others} PROPERTIES HEADER_FILE_ONLY ON)
    foreach(name bios board chassis host)
      target_sources(fastfetch PRIVATE "${MUD_PROJECT_DIR}/src/detection/${name}/${name}_windows.c")
    endforeach()
  else()
    set_source_files_properties("${MUD_PROJECT_DIR}/src/detection/physicalmemory/physicalmemory_shared.c" PROPERTIES HEADER_FILE_ONLY ON)
  endif()

  # The version of the system's library, frameworks that an older system lacks, and where Homebrew has libraries
  execute_process(COMMAND otool -L /usr/bin/otool OUTPUT_VARIABLE libraries)
  if(libraries MATCHES "libSystem\\.B\\.dylib \\(.*current version ([0-9]+\\.[0-9]+\\.[0-9]+)\\)")
    target_compile_definitions(fastfetch PUBLIC "FF_LIBSYSTEM_VERSION=\"${CMAKE_MATCH_1}\"")
  endif()
  target_link_libraries(fastfetch PUBLIC "-F /System/Library/PrivateFrameworks" "-weak_framework DisplayServices"
    "-weak_framework MediaRemote" "-weak_framework SkyLight")
  target_link_options(fastfetch PUBLIC LINKER:-rpath,/opt/homebrew/lib LINKER:-rpath,/usr/local/lib LINKER:-rpath,/opt/local/lib)

  # What the programs are called for the system
  foreach(name fastfetch flashfetch)
    set(BUNDLE_ID "com.apple.${name}")
    configure_file("${MUD_PROJECT_DIR}/src/common/apple/Info.plist.in" "${gen}/${name}.plist" @ONLY)
    target_link_options(bin_${name} PRIVATE "LINKER:-sectcreate,__TEXT,__info_plist,${gen}/${name}.plist")
    add_custom_command(TARGET bin_${name} POST_BUILD VERBATIM
      COMMAND codesign --force --sign - --identifier "${BUNDLE_ID}" "$<TARGET_FILE:bin_${name}>")
  endforeach()
endif()
