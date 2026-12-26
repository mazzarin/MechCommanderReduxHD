#include "stdafx.h"
#include "MissionTextFile.h"
#include "EditorFiles.h"
#include "EditorPath.h"

#include <fstream>
#include <iterator>
#include <system_error>

namespace
{
    const char* const MISSIONS_FOLDER = "\\Data\\Missions\\";
}

CString missionTextPath(const CString& name)
{
    return EditorDataPath() + MISSIONS_FOLDER + name + MISSION_TEXT_SUFFIX;
}

std::optional<std::string> readMissionText(const CString& name)
{
    std::ifstream file(filePath(missionTextPath(name)), std::ios::binary);

    if (!file.is_open())
    {
        return std::nullopt;
    }

    return std::string(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
}

bool writeMissionText(const CString& name, const std::string& text)
{
    return ReplaceFileBytes(missionTextPath(name), {reinterpret_cast<const uint8_t*>(text.data()), text.size()});
}

FileStamp FileStamp::of(const CString& path)
{
    const std::filesystem::path file = filePath(path);
    std::error_code error;
    const std::filesystem::file_time_type written = std::filesystem::last_write_time(file, error);

    if (error)
    {
        return {};
    }

    const uintmax_t size = std::filesystem::file_size(file, error);
    return {.written = written, .size = error ? 0 : size};
}
