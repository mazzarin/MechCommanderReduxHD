#pragma once

// The theme of the editor's dialog boxes (Redux HD): the standard controls of 1998's templates, painted in the theme's
// colours. A hook sees each dialog box and control as it is made, so a dialog's own code has nothing to do for it. The
// system's file dialogs keep their own look, which follows the theme's dark or light by itself.

/// <summary>Themes the dialog boxes and message boxes this thread makes from now on.</summary>
void startDialogTheme();
/// <summary>Stops theming new ones.</summary>
void stopDialogTheme();
/// <summary>Gives the dialog boxes that are open the theme's new colours.</summary>
void refreshDialogTheme();
