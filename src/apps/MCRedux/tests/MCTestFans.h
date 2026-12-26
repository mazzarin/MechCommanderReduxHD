#pragma once

// The tests' fan campaigns got (LOAD GAME's, SOLO MISSIONS'): a scratch game folder linking the install's own entries,
// with packages of the test's own in its Campaigns\.

#include "MCScratchFolder.h"
#include "MCTest.h"
#include "logistics/MCMissionNames.h"
#include "logistics/MCSoloMissions.h"
#include "main/MCFanCampaign.h"
#include "platform/MCFileSystem.h"

#include <filesystem>
#include <format>
#include <fstream>
#include <iostream>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace MCTestFans
{
    /// <summary>A file a package holds besides its campaign.json: its path in the package's folder, and its bytes.</summary>
    struct MCFanFile
    {
        std::string Path;
        std::vector<uint8_t> Bytes;
    };

    /// <summary>A fan package's id and its campaign.json, and the other files it holds.</summary>
    struct MCFanManifest
    {
        std::string_view Id;
        std::string_view Text;
        std::span<const MCFanFile> Files = {};
    };

    /// <summary>
    /// For the scope's length, the game folder with fan campaigns got: a scratch folder (of <paramref name="group"/>)
    /// linking each of the install's own entries but its Campaigns\, with a Campaigns\ of its own holding
    /// <paramref name="manifests"/>, made the game root; the install's again after. <see cref="Linked"/> false where links
    /// can't be made (Windows makes them only for administrators or in developer mode), the root left as it was and the
    /// test skipped.
    /// </summary>
    class MCFansGot
    {
    public:
        MCFansGot(std::string_view group, std::span<const MCFanManifest> manifests)
            : _Install(MCFileSystem::GameRoot()), _Folder(group, "fans-got")
        {
            const std::string campaigns = MCMissionNames::Lowered(MCFanCampaign::Folder);

            for (const std::filesystem::directory_entry& entry : std::filesystem::directory_iterator(_Install))
            {
                if (MCMissionNames::Lowered(MCFileSystem::ToUtf8(entry.path().filename())) == campaigns)
                {
                    continue;
                }

                // A folder's link made as a folder's (Windows tells the two apart; a file's link to a folder opens nothing).
                std::error_code error;
                const std::filesystem::path link = _Folder.Path() / entry.path().filename();

                if (entry.is_directory(error))
                {
                    std::filesystem::create_directory_symlink(entry.path(), link, error);
                }
                else if (!error)
                {
                    std::filesystem::create_symlink(entry.path(), link, error);
                }

                if (error)
                {
                    MCTest::ReportSkip(std::format("fan campaigns got: can't link {}: {}",
                                                   MCFileSystem::ToUtf8(entry.path()), error.message()));
                    return;
                }
            }

            for (const MCFanManifest& manifest : manifests)
            {
                const std::filesystem::path package = _Folder.Path() / MCFileSystem::FromUtf8(MCFanCampaign::Folder) /
                                                      MCFileSystem::FromUtf8(manifest.Id);
                Write(package / MCFileSystem::FromUtf8(MCFanCampaign::Manifest),
                      std::span(reinterpret_cast<const uint8_t*>(manifest.Text.data()), manifest.Text.size()));

                for (const MCFanFile& file : manifest.Files)
                {
                    Write(package / MCFileSystem::FromUtf8(file.Path), file.Bytes);
                }
            }

            MCFileSystem::SetGameRoot(_Folder.Path());
            _Linked = true;
        }

        ~MCFansGot()
        {
            if (_Linked)
            {
                // SOLO MISSIONS' look, which reads the packages off the game's thread, done before they go.
                MCSoloMissions::Game().Settle();
                MCFileSystem::SetGameRoot(_Install);
            }
        }

        MCFansGot(const MCFansGot&) = delete;
        MCFansGot& operator=(const MCFansGot&) = delete;

        bool Linked() const { return _Linked; }

    private:
        static void Write(const std::filesystem::path& path, std::span<const uint8_t> bytes)
        {
            std::filesystem::create_directories(path.parent_path());
            std::ofstream out(path, std::ios::binary);
            out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
            REQUIRE(out.good());
        }

        std::filesystem::path _Install;
        MCScratchFolder _Folder;
        bool _Linked = false;
    };

    /// <summary>
    /// The user folder's writes of package <paramref name="id"/> (its saves, its record), taken away after. Only for a
    /// test with a user folder of its own (MCTestGame::StartLogistics): without one the user folder is the game's, and
    /// the same folder there is the package itself.
    /// </summary>
    class MCPackageWrites
    {
    public:
        explicit MCPackageWrites(std::string_view id)
            : _Folder(MCFileSystem::UserRoot() / MCFileSystem::FromUtf8(MCFanCampaign::Folder) /
                      MCFileSystem::FromUtf8(id))
        {
            const std::filesystem::path package =
                MCFileSystem::GameRoot() / MCFileSystem::FromUtf8(MCFanCampaign::Folder) / MCFileSystem::FromUtf8(id);
            REQUIRE(std::filesystem::weakly_canonical(_Folder) != std::filesystem::weakly_canonical(package));
        }

        ~MCPackageWrites()
        {
            std::error_code error;
            std::filesystem::remove_all(_Folder, error);

            if (error)
            {
                MCTest::ReportSkip(std::format("a package's writes in {} not taken away: {}",
                                               MCFileSystem::ToUtf8(_Folder), error.message()));
            }
        }

        MCPackageWrites(const MCPackageWrites&) = delete;
        MCPackageWrites& operator=(const MCPackageWrites&) = delete;

        const std::filesystem::path& Folder() const { return _Folder; }

    private:
        std::filesystem::path _Folder;
    };
}
