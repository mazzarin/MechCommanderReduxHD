#pragma once

#include "abl/MCAblCompiler.h"

#include <cstdint>
#include <expected>
#include <string>
#include <string_view>
#include <vector>

/// <summary>A compiled module (the original's ModuleRegistry entry): its code and what its instances need.</summary>
struct MCAblModuleEntry
{
    /// <summary>The main source file's name, lower-cased.</summary>
    std::string FileName;
    /// <summary>The module symbol: its code, parameters and symbol tree.</summary>
    MCAblSymbolId Module = MCAblSymbolId::None;
    /// <summary>Every source file compiled into it (the index is a statement marker's file number).</summary>
    std::vector<std::string> SourceFiles;
    /// <summary>The libraries whose symbols it uses.</summary>
    std::vector<MCAblLibraryId> LibrariesUsed;
    /// <summary>Per static variable, the bytes of its array block, or 0 for a scalar.</summary>
    std::vector<int32_t> StaticSizes;
    /// <summary>Port-only (Redux HD): the standard routines its code calls (MCAblCompiledModule::RoutinesCalled).</summary>
    std::vector<MCAblRoutineKey> RoutinesCalled;

    /// <summary>
    /// The static variables' size as the debugger reports it: 4 bytes a variable (the original's slots) plus the
    /// array blocks.
    /// </summary>
    int32_t TotalStaticSize() const;
};

/// <summary>
/// The modules and libraries one run of ABL compiles, each file once (the original's ModuleRegistry and
/// LibraryInstanceRegistry). A mission's load goes through it (<see cref="MCAblRuntime"/>), and so does the check of a
/// mission's scripts before it's played (mission/MCMissionScripts.h): what one of them takes, the other does.
/// </summary>
/// <remarks>Plain C++, with nothing of the game: the map editor builds it too (MCEditor.vcxproj).</remarks>
class MCAblModuleRegistry
{
public:
    /// <summary>What a file that won't open gives in place of a handle (the original's openSourceFile's code).</summary>
    static constexpr int32_t WontOpen = -3;
    /// <summary>What a library gives that won't open, or was compiled before.</summary>
    static constexpr int32_t NoLibrary = -1;

    /// <param name="symbols">The table the modules are compiled into; it outlives the registry.</param>
    /// <param name="options">How each is compiled (its Library, each one's own).</param>
    MCAblModuleRegistry(MCAblSymbolTable& symbols, MCAblCompileOptions options);

    MCAblModuleRegistry(const MCAblModuleRegistry&) = delete;
    MCAblModuleRegistry& operator=(const MCAblModuleRegistry&) = delete;

    /// <summary>
    /// Compiles module <paramref name="fileName"/>, or finds the one already compiled from that file, compared
    /// lower-cased.
    /// </summary>
    /// <returns>Its handle, or <see cref="WontOpen"/>; the syntax error that ended the compile.</returns>
    std::expected<int32_t, MCAblCompileError> PreProcess(std::string_view fileName);

    /// <summary>Compiles library <paramref name="fileName"/> as the next of the libraries.</summary>
    /// <returns>Its handle, or <see cref="NoLibrary"/>; the syntax error that ended the compile.</returns>
    std::expected<int32_t, MCAblCompileError> LoadLibrary(std::string_view fileName);

    /// <summary>The compiled modules; a module's handle indexes it.</summary>
    const std::vector<MCAblModuleEntry>& Modules() const { return _Modules; }

    /// <summary>How many libraries it has compiled: the last one's id.</summary>
    MCAblLibraryId LastLibrary() const { return static_cast<MCAblLibraryId>(_LibraryCount); }

private:
    std::expected<int32_t, MCAblCompileError> Compile(std::string_view fileName, MCAblLibraryId library);

    MCAblSymbolTable& _Symbols;
    MCAblCompileOptions _Options;
    std::vector<MCAblModuleEntry> _Modules;
    int32_t _LibraryCount = 0;
};
