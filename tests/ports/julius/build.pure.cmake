# The version, with the date and the commit as this clone has no tags
string(TIMESTAMP today "%Y%m%d")
execute_process(COMMAND git rev-parse --short HEAD WORKING_DIRECTORY "${MUD_PROJECT_DIR}"
  OUTPUT_VARIABLE commit OUTPUT_STRIP_TRAILING_WHITESPACE)
set(VERSION_REVISION "-${today}-${commit}")
set(PROJECT_VERSION_TWEAK 0)
configure_file("${MUD_PROJECT_DIR}/gen/version.c.in" "${CMAKE_BINARY_DIR}/version/version.c")
configure_file("${MUD_PROJECT_DIR}/gen/version.rc.in" "${CMAKE_BINARY_DIR}/version/version.rc")
target_sources(bin_julius PRIVATE "${CMAKE_BINARY_DIR}/version/version.c")
target_include_directories(bin_julius PRIVATE "${CMAKE_BINARY_DIR}/version")

if(MSVC)
  foreach(target IN LISTS MUD_TARGETS)
    target_include_directories(${target} PRIVATE "${MUD_PROJECT_DIR}/ext/dirent")
  endforeach()
endif()

# The icon and the description of the Mac application
if(APPLE)
  set(icons "${CMAKE_BINARY_DIR}/julius.iconset")
  set(res "${MUD_PROJECT_DIR}/res")
  add_custom_command(OUTPUT "${CMAKE_BINARY_DIR}/julius.icns" DEPENDS "${res}/julius_256.png" "${res}/julius_512.png"
    COMMAND mkdir -p "${icons}"
    COMMAND sips -z 16 16 "${res}/julius_256.png" --out "${icons}/icon_16x16.png"
    COMMAND sips -z 32 32 "${res}/julius_256.png" --out "${icons}/icon_16x16@2x.png"
    COMMAND sips -z 32 32 "${res}/julius_256.png" --out "${icons}/icon_32x32.png"
    COMMAND sips -z 64 64 "${res}/julius_256.png" --out "${icons}/icon_32x32@2x.png"
    COMMAND sips -z 128 128 "${res}/julius_256.png" --out "${icons}/icon_128x128.png"
    COMMAND sips -z 256 256 "${res}/julius_256.png" --out "${icons}/icon_128x128@2x.png"
    COMMAND sips -z 256 256 "${res}/julius_256.png" --out "${icons}/icon_256x256.png"
    COMMAND sips -z 512 512 "${res}/julius_512.png" --out "${icons}/icon_256x256@2x.png"
    COMMAND iconutil -c icns "${icons}")
  target_sources(bin_julius PRIVATE "${CMAKE_BINARY_DIR}/julius.icns")
  set_source_files_properties("${CMAKE_BINARY_DIR}/julius.icns" PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
  set_target_properties(bin_julius PROPERTIES MACOSX_BUNDLE_INFO_PLIST "${res}/macos/Info.plist"
    MACOSX_BUNDLE_BUNDLE_NAME Julius MACOSX_BUNDLE_GUI_IDENTIFIER com.github.bvschaik.julius
    MACOSX_BUNDLE_ICON_FILE julius.icns)
endif()

# Saved games, played on for a number of steps and compared with what came out before
file(COPY "${MUD_PROJECT_DIR}/test/data/" DESTINATION "${CMAKE_BINARY_DIR}/games")
foreach(game
    "sav_tower tower tower2 1785"
    "sav_request1 request_start request_orig 908"
    "sav_request2 request_start request_orig2 6556"
    "sav_caesar1 kknight kknight2 686"
    "sav_caesar2 kknight kknight3 1087"
    "sav_caesar3 kknight kknight4 1287"
    "sav_caesar4 kknight kknight5 1494"
    "sav_invasion1 inv0 inv1 1973"
    "sav_invasion2 inv0 inv2 3521"
    "sav_invasion3 inv0 inv3 5105"
    "sav_invasion4 inv0 inv4 6777"
    "sav_invasion5 inv0 inv5 8563"
    "sav_distantbattle1 db-fort1 db-fort1-done 6328"
    "sav_distantbattle2 db-fort2 db-fort2-done 6335"
    "sav_distantbattle3 db-fort2 db-fort2-done2 11197"
    "sav_routing_full routing-full routing-full-kill 7"
    "sav_curses1 curses curses-done 13350"
    "sav_curses2 mars-wrath mars-wrath-after 1016"
    "sav_earthquake0 earthquake earthquake-start 371"
    "sav_earthquake1 earthquake earthquake-during1 551"
    "sav_earthquake2 earthquake earthquake-during2 1071"
    "sav_earthquake3 earthquake earthquake-during3 1602"
    "sav_earthquake4 earthquake earthquake-during4 2155"
    "sav_earthquake5 earthquake earthquake-after 3748"
    "sav_edge1 edge-start edge-battle-before 835"
    "sav_edge2 edge-start edge-battle-start 1278"
    "sav_edge3 edge-start edge-battle-during 1513"
    "sav_edge4 edge-start edge-battle-after 1890"
    "sav_massilia1 brugle-massilia-start brugle-massilia-1 4"
    "sav_massilia2 brugle-massilia-start brugle-massilia-2 57"
    "sav_massilia3 brugle-massilia-start brugle-massilia-3 391"
    "sav_valentia1 valentia57 valentia57-after 1026"
    "sav_lugdunum1 brugle-lugdunum brugle-lugdunum-after 1176"
    "sav_native1 brugle-lugdunum-native brugle-lugdunum-native-after 1678"
    "sav_native2 cicero-lugdunum-trade cicero-lugdunum-trade-after 926"
    "sav_palace1 brugle-palacepeaks brugle-palacepeaks-2 2562")
  separate_arguments(words UNIX_COMMAND "${game}")
  list(POP_FRONT words name from to steps)
  add_test(NAME ${name} COMMAND bin_autopilot ${from}.sav ${to}-actual.sav ${to}.sav ${steps}
    WORKING_DIRECTORY "${CMAKE_BINARY_DIR}/games")
endforeach()
