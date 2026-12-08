#include "stdafx.h"
#include "lib/MCFastFileSet.h"
#include "platform/MCFileSystem.h"

size_t MCFastFileSet::MostOpenByDefault()
{
    const std::optional<uint64_t> limit = MCFileSystem::OpenFileLimit();

    if (!limit.has_value())
    {
        return std::numeric_limits<size_t>::max();
    }

    const uint64_t others = MCFastFile::HdArtMostOpen + OtherFiles;
    return static_cast<size_t>(
        std::min<uint64_t>(*limit - std::min(*limit, others), std::numeric_limits<size_t>::max()));
}

std::expected<void, std::string> MCFastFileSet::Open(std::string_view fileName)
{
    return Add(MCFastFile::Create(fileName), fileName.substr(fileName.find_last_of("\\/") + 1));
}

std::expected<void, std::string> MCFastFileSet::OpenAt(const std::filesystem::path& path)
{
    const std::string name = MCFileSystem::ToUtf8(path.filename());
    return Add(MCFastFile::CreateAt(path, name), name);
}

std::expected<void, std::string> MCFastFileSet::Add(std::expected<std::unique_ptr<MCFastFile>, std::string> fastFile,
                                                    std::string_view name)
{
    if (!fastFile.has_value())
    {
        return std::unexpected(std::move(fastFile.error()));
    }

    // Port: in name order, so which archive's copy of a name is read doesn't hang on the folder listing.
    const auto at = std::ranges::upper_bound(_Names, name, MCFileSystem::NameLess);
    MCFastFile& added = **_Files.insert(_Files.begin() + (at - _Names.begin()), std::move(*fastFile));
    _Names.emplace(at, name);
    KeepOpen(added);
    return {};
}

void MCFastFileSet::KeepOpen(MCFastFile& fastFile)
{
    std::erase_if(_Open, [&fastFile](const MCFastFile& open) { return &open == &fastFile; });
    _Open.insert(_Open.begin(), fastFile);

    while (_Open.size() > _MostOpen)
    {
        _Open.back().get().Release();
        _Open.pop_back();
    }
}

std::optional<std::vector<uint8_t>> MCFastFileSet::Read(std::string_view gamePath)
{
    for (const std::unique_ptr<MCFastFile>& fastFile : _Files)
    {
        if (const std::optional<int32_t> index = fastFile->Find(gamePath); index.has_value())
        {
            std::vector<uint8_t> data(static_cast<size_t>(std::max(fastFile->EntryAt(*index).RealSize, 0)));
            fastFile->ReadEntry(*index, data);
            KeepOpen(*fastFile);
            return data;
        }
    }

    return std::nullopt;
}

std::optional<uint32_t> MCFastFileSet::SizeOf(std::string_view gamePath) const
{
    for (const std::unique_ptr<MCFastFile>& fastFile : _Files)
    {
        if (const std::optional<int32_t> index = fastFile->Find(gamePath); index.has_value())
        {
            return static_cast<uint32_t>(std::max(fastFile->EntryAt(*index).RealSize, 0));
        }
    }

    return std::nullopt;
}
