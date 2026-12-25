# The map editor's string table for a build without Windows' resources (mc_editor): every string of MCEditor.rc's
# STRINGTABLE blocks as `{ID, "text"},`, which portable/PortableString.cpp includes, each under an #ifdef of its id:
# MFC's own (its commands', which resource.h doesn't have) are left out.
#
# Its 8-bit bitmaps too, but the splash screen: their files' bytes, a constant each, and BITMAPS, the table of them by
# id, which portable/PortableBitmap.cpp includes.
#
#   cmake -DRC=<MCEditor.rc> -DSTRINGS=<EditorStrings.inc> -DBITMAPS=<EditorBitmaps.inc> -P editor_resources.cmake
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
