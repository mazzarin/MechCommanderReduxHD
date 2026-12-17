// The shared installer's two shapes: the program (x64), and the library (32-bit, as Inno's setups are) a small setup
// would load, should Windows Security not take to the program. Built without the precompiled header, as MCInstaller.cpp.
#include "../MCRedux/MCWinHttp.h"

#include "MCInstaller.h"

#ifdef MC_INSTALLER_LIBRARY

/// <summary>For Inno's Pascal: <c>function MCRunInstaller(Arguments: String): Cardinal; external ... cdecl;</c>.</summary>
/// <param name="arguments">The setup's arguments, its leading space included (its command line after its name).</param>
extern "C" __declspec(dllexport) uint32_t __cdecl MCRunInstaller(const wchar_t* arguments)
{
    return MCInstaller::Run(MCCurrentSetup::BuiltIn(MCCurrentSetup::MCSystem::Windows),
                            arguments == nullptr ? L"" : arguments);
}

#else

int WINAPI wWinMain(_In_ HINSTANCE /*instance*/, _In_opt_ HINSTANCE /*previous*/, _In_ PWSTR /*arguments*/,
                    _In_ int /*show*/)
{
    // A DLL beside it in the Downloads folder is never loaded (the ones it links to: /DEPENDENTLOADFLAG).
    SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32);
    return static_cast<int>(MCInstaller::Run(MCCurrentSetup::BuiltIn(MCCurrentSetup::MCSystem::Windows),
                                             std::wstring(MCCurrentSetup::Arguments(GetCommandLineW()))));
}

#endif
