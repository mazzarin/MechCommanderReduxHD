# The map editor's string table for a build without Windows' resources (mc_editor): every string of MCEditor.rc's
# STRINGTABLE blocks as `{ID, "text"},`, which portable/PortableString.cpp includes, each under an #ifdef of its id:
# MFC's own (its commands', which resource.h doesn't have) are left out.
#
#   cmake -DRC=<MCEditor.rc> -DOUTPUT=<EditorStrings.inc> -P editor_strings.cmake
file(READ "${RC}" rest)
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

file(WRITE "${OUTPUT}" "${strings}\n")
