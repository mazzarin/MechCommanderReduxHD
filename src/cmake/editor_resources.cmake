# The map editor's string table for a build without Windows' resources (mc_editor): every string of MCEditor.rc's
# STRINGTABLE blocks as `{ID, "text"},`, which portable/PortableString.cpp includes, each under an #ifdef of its id:
# MFC's own (its commands', which resource.h doesn't have) are left out.
#
# Its 8-bit bitmaps too, but the splash screen: their files' bytes, a constant each, and BITMAPS, the table of them by
# id, which portable/PortableBitmap.cpp includes.
#
# And its menus and shortcuts, line by line, which window/MenuModel.cpp includes: a menu's id, then its items, the menus
# in it and their ends; a shortcut's key, command and what is held with it.
#
#   cmake -DRC=<MCEditor.rc> -DSTRINGS=<EditorStrings.inc> -DBITMAPS=<EditorBitmaps.inc> -DMENUS=<EditorMenus.inc>
#         -P editor_resources.cmake
file(READ "${RC}" script)
set(rest "${script}")
set(strings "")
string(FIND "${rest}" "\nSTRINGTABLE" at)

while(NOT at EQUAL -1)
  math(EXPR at "${at} + 1")
  string(SUBSTRING "${rest}" ${at} -1 rest)
  string(FIND "${rest}" "\nEND" end)

  if(end EQUAL -1)
    message(FATAL_ERROR "${RC}: a STRINGTABLE without its END")
  endif()

  string(SUBSTRING "${rest}" 0 ${end} block)
  string(SUBSTRING "${rest}" ${end} -1 rest)
  string(REGEX REPLACE "^STRINGTABLE[^\n]*\nBEGIN" "" block "${block}")
  # A quote inside a text is doubled in a resource script, and escaped in C++.
  string(REGEX REPLACE "([^ ])\"\"" "\\1\\\\\"" block "${block}")
  string(REGEX REPLACE "\n +([A-Z][A-Z0-9_]*) +(\"[^\n]*\")" "\n#ifdef \\1\n    {\\1, \\2},\n#endif" block "${block}")
  string(APPEND strings "${block}")
  string(FIND "${rest}" "\nSTRINGTABLE" at)
endwhile()

if(strings STREQUAL "")
  message(FATAL_ERROR "${RC} has no STRINGTABLE")
endif()

file(WRITE "${STRINGS}" "${strings}\n")

get_filename_component(folder "${RC}" DIRECTORY)
string(REGEX MATCHALL "\n[A-Z][A-Z0-9_]* +BITMAP +\"[^\n]*, 8 bpp" lines "${script}")
set(files "")
set(table "")

foreach(line IN LISTS lines)
  string(REGEX MATCH "([A-Z][A-Z0-9_]*) +BITMAP +\"([^\"]*)\"" line "${line}")
  set(id "${CMAKE_MATCH_1}")
  string(REPLACE "\\\\" "/" name "${CMAKE_MATCH_2}")

  if(id STREQUAL "IDB_SPLASH")
    continue()
  endif()

  file(READ "${folder}/${name}" bytes HEX)
  string(REGEX REPLACE "(..)" "0x\\1," bytes "${bytes}")
  string(APPEND files "constexpr uint8_t ${id}_FILE[] = {${bytes}};\n")
  string(APPEND table "    {${id}, ${id}_FILE},\n")
endforeach()

if(table STREQUAL "")
  message(FATAL_ERROR "${RC} has no 8-bit BITMAP")
endif()

file(WRITE "${BITMAPS}" "${files}\nstruct BitmapResource\n{\n    unsigned id;\n    const uint8_t* file;\n};\n\n"
                        "constexpr BitmapResource BITMAPS[] = {\n${table}};\n")

set(lines "")
set(rest "${script}")
string(REGEX MATCH "\n([A-Z][A-Z0-9_]*) MENU\n" menu "${rest}")

while(menu)
  set(id "${CMAKE_MATCH_1}")
  string(FIND "${rest}" "${menu}" at)
  string(SUBSTRING "${rest}" ${at} -1 rest)
  string(FIND "${rest}" "\nEND" end)
  string(SUBSTRING "${rest}" 0 ${end} block)
  string(SUBSTRING "${rest}" ${end} -1 rest)
  string(REGEX REPLACE "^\n[^\n]*\nBEGIN" "\n    {MenuLineKind::Menu, ${id}, \"\"}," block "${block}")
  string(REGEX REPLACE "\n +BEGIN" "" block "${block}")
  string(REGEX REPLACE "\n +END" "\n    {MenuLineKind::End, 0, \"\"}," block "${block}")
  string(REGEX REPLACE "\n +POPUP +(\"[^\n\"]*\")[^\n]*" "\n    {MenuLineKind::Popup, 0, \\1}," block "${block}")
  string(REGEX REPLACE "\n +MENUITEM SEPARATOR" "\n    {MenuLineKind::Separator, 0, \"\"}," block "${block}")
  string(REGEX REPLACE "\n +MENUITEM +(\"[^\n\"]*\"), *([A-Z][A-Z0-9_]*)[^\n]*"
         "\n#ifdef \\2\n    {MenuLineKind::Item, \\2, \\1},\n#endif" block "${block}")
  string(APPEND lines "${block}\n    {MenuLineKind::End, 0, \"\"},")
  string(REGEX MATCH "\n([A-Z][A-Z0-9_]*) MENU\n" menu "${rest}")
endwhile()

string(REGEX MATCH "\nIDR_MAINFRAME ACCELERATORS\nBEGIN\n(.*)" keys "${script}")
string(FIND "${CMAKE_MATCH_1}" "\nEND" end)
math(EXPR end "${end} + 1")
string(SUBSTRING "\n${CMAKE_MATCH_1}" 0 ${end} keys)
string(REGEX REPLACE "\n +\"?([^\n\", ]+)\"?, +([A-Z][A-Z0-9_]*), *([^\n]*)"
       "\n#ifdef \\2\n    {\"\\1\", \\2, \"\\3\"},\n#endif" keys "${keys}")

if(lines STREQUAL "" OR keys STREQUAL "")
  message(FATAL_ERROR "${RC} has no menus or no shortcuts")
endif()

file(WRITE "${MENUS}" "constexpr MenuLine MENU_LINES[] = {${lines}\n};\n\nconstexpr ShortcutLine SHORTCUT_LINES[] = {${keys}\n};\n")
