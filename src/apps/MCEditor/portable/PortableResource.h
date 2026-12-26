#pragma once

// MFC's string ids the core uses, and those MCEditor.rc gives texts of its own (afxres.h's values), and the commands its
// menus have of MFC's.

#define ID_SEPARATOR    0
#define ID_FILE_NEW     0xe100
#define ID_FILE_OPEN    0xe101
#define ID_FILE_CLOSE   0xe102
#define ID_FILE_SAVE    0xe103
#define ID_FILE_SAVE_AS 0xe104
/// The recent files' commands, one after another.
#define ID_FILE_MRU_FIRST  0xe110
#define ID_FILE_MRU_FILE16 0xe11f
#define ID_EDIT_COPY       0xe122
#define ID_EDIT_CUT        0xe123
#define ID_EDIT_FIND       0xe124
#define ID_EDIT_PASTE      0xe125
#define ID_APP_ABOUT       0xe140
#define ID_APP_EXIT        0xe141
#define ID_HELP_INDEX      0xe142
#define ID_HELP_FINDER     0xe143
#define ID_HELP_USING      0xe144
#define ID_CONTEXT_HELP    0xe145
#define ID_HELP            0xe146

#define AFX_IDS_APP_TITLE           0xe000
#define AFX_IDS_APP_TITLE_EMBEDDING 0xe003
#define AFX_IDS_COMPANY_NAME        0xe004
#define AFX_IDS_OBJ_TITLE_INPLACE   0xe005
#define AFX_IDS_APP_ID              0xe006
#define AFX_IDS_UNTITLED            0xf003
#define AFX_IDP_FAILED_TO_SAVE_DOC  0xf102
