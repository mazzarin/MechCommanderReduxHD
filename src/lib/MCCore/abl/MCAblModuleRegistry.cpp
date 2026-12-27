#include "abl/MCAblModuleRegistry.h"

#include <algorithm>
#include <cctype>
#include <utility>

namespace
{
    /// <summary><paramref name="text"/> lower-cased.</summary>
    auto LowerCase(std::string_view text) -> std::string
    {
        std::string lower(text);
        std::ranges::transform(lower, lower.begin(),
                               [](char ch) { return static_cast<char>(std::tolower(static_cast<uint8_t>(ch))); });
        return lower;
    }
}

auto MCAblModuleEntry::TotalStaticSize() const -> int32_t
{
    int32_t total = static_cast<int32_t>(StaticSizes.size()) * 4;

    for (const int32_t size : StaticSizes)
    {
        total += size;
    }

    return total;
}

MCAblModuleRegistry::MCAblModuleRegistry(MCAblSymbolTable& symbols, MCAblCompileOptions options)
    : _Symbols(symbols), _Options(std::move(options))
{
}

auto MCAblModuleRegistry::PreProcess(std::string_view fileName) -> std::expected<int32_t, MCAblCompileError>
{
    return Compile(fileName, MCAblLibraryId::None);
}

auto MCAblModuleRegistry::LoadLibrary(std::string_view fileName) -> std::expected<int32_t, MCAblCompileError>
{
    // The library's symbols record the place it takes among the libraries.
    const auto library = static_cast<MCAblLibraryId>(_LibraryCount + 1);
    const std::expected<int32_t, MCAblCompileError> handle = Compile(fileName, library);

    // Anything but the module just registered (a library compiled before, or a file that won't open) fails.
    if (handle.has_value() && *handle < static_cast<int32_t>(_Modules.size()) - 1)
    {
        return NoLibrary;
    }

    if (handle.has_value())
    {
        _LibraryCount++;
    }

    return handle;
}

auto MCAblModuleRegistry::Compile(std::string_view fileName, MCAblLibraryId library)
    -> std::expected<int32_t, MCAblCompileError>
{
    // The registry holds the names lower-cased (the original lower-cased the caller's string in place).
    std::string lowerName = LowerCase(fileName);

    if (const auto found = std::ranges::find(_Modules, lowerName, &MCAblModuleEntry::FileName); found != _Modules.end())
    {
        return static_cast<int32_t>(found - _Modules.begin());
    }

    _Options.Library = library;
    auto compiled = MCAblCompiler::Compile(_Symbols, lowerName, _Options);

    if (!compiled)
    {
        // The module's own file won't open: the original returned openSourceFile's code, not a handle.
        if (compiled.error().Code == MCAblSyntaxError::SourceFileOpen && compiled.error().LineNumber == 0)
        {
            return WontOpen;
        }

        return std::unexpected(std::move(compiled).error());
    }

    // The original's registry held the scenario's AblMaxRegisteredModules; the port's grows.
    MCAblModuleEntry& entry = _Modules.emplace_back();
    entry.FileName = std::move(lowerName);
    entry.Module = compiled->Module;
    entry.SourceFiles = std::move(compiled->SourceFiles);
    entry.LibrariesUsed = std::move(compiled->LibrariesUsed);
    entry.StaticSizes = std::move(compiled->StaticSizes);
    entry.RoutinesCalled = std::move(compiled->RoutinesCalled);
    return static_cast<int32_t>(_Modules.size()) - 1;
}
