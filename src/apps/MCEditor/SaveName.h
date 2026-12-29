#pragma once

// Port-only (Redux HD): what the Save box makes of the name typed in it, apart from its windows.

/// <summary>A name to save a map by.</summary>
struct SaveName
{
    /// <summary>The map's file, with its folder; empty for a name that can't be used.</summary>
    CString path;
    /// <summary>Why it can't be.</summary>
    CString refusal;
    /// <summary>To be asked first: a map has the name already. Empty when none has.</summary>
    CString question;
};

/// <summary>Whether the map maker's map can have the name <paramref name="typed"/>.</summary>
SaveName saveNameOf(const CString& typed);
