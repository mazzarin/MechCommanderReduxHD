// Port-only (Redux HD): the map editor's core built without its windows (src/cmake/editor.cmake's mc_editor), which
// opens, changes and saves a map or a mission as MCEditor does on Windows. Built without the precompiled header, with
// the core's own MC_EDITOR_PORTABLE. The core is no part of the Windows projects' tests.
#ifndef _WIN32

#include "EditorTestFiles.h"
#include "EditorTestGame.h"
#include "../../MCEditor/stdafx.h"

#include "../../MCEditor/DaoDatabase.h"
#include "../../MCEditor/DistributionFile.h"
#include "../../MCEditor/FitAbl.h"
#include "../../MCEditor/VbRuntime.h"
#include "MCCore.h"
#include "MCScratchFolder.h"
#include "MCTest.h"

#include <sqlite3.h>

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <string>
#include <thread>
#include <vector>

namespace
{
    /// <summary>
    /// The environment variable that names what the Windows editor's writer made: a folder with, for each set of
    /// missions, its database (NAME/FitAbl.mdb) and the results (out-NAME: rows.txt, and a folder of files a mission).
    /// </summary>
    constexpr const char* GoldenVariable = "MC_EDITOR_GOLDEN";
    /// <summary>The sets of missions there: the 1998 editor's own database, and one with a fan campaign's missions.</summary>
    constexpr const char* GoldenSets[] = {"stock", "fan"};
    /// <summary>The database's name in a set's folder.</summary>
    constexpr const char* DatabaseName = "FitAbl.mdb";
    /// <summary>The group of these tests' scratch folders.</summary>
    constexpr std::string_view ScratchGroup = "mc_editor_writer";
    /// <summary>The differences named before only their count goes on.</summary>
    constexpr int NamedDifferences = 10;

    /// <summary>A statement that ends with its scope.</summary>
    using Statement = std::unique_ptr<sqlite3_stmt, decltype(&sqlite3_finalize)>;

    Statement Prepare(DaoDatabase& database, const std::string& sql)
    {
        sqlite3_stmt* statement = nullptr;
        REQUIRE_EQ(sqlite3_prepare_v2(database.GetHandle(), sql.c_str(), -1, &statement, nullptr), SQLITE_OK);
        return Statement(statement, &sqlite3_finalize);
    }

    using namespace MCEditorTestFiles;

    /// <summary>A text with its backslashes, tabs and line ends spelled out, as rows.txt holds it.</summary>
    std::string Escaped(std::string_view text)
    {
        std::string out;

        for (const char character : text)
        {
            switch (character)
            {
                case '\\':
                    out += "\\\\";
                    break;
                case '\n':
                    out += "\\n";
                    break;
                case '\r':
                    out += "\\r";
                    break;
                case '\t':
                    out += "\\t";
                    break;
                default:
                    out += character;
            }
        }

        return out;
    }

    /// <summary>A row's value with its kind (n Null, i integer, r real, t text), as rows.txt holds it.</summary>
    std::string ValueText(sqlite3_stmt* row, int column)
    {
        switch (sqlite3_column_type(row, column))
        {
            case SQLITE_NULL:
                return "n";
            case SQLITE_INTEGER:
                return std::format("i{}", sqlite3_column_int64(row, column));
            case SQLITE_FLOAT:
                return MCFormatPrintf("r%.17g", sqlite3_column_double(row, column));
            default:
                return "t" + Escaped(reinterpret_cast<const char*>(sqlite3_column_text(row, column)));
        }
    }

    /// <summary>
    /// Every table's rows, a line each: T and the table's name, C and its columns, then R and the values of each row.
    /// </summary>
    std::vector<std::string> RowLines(DaoDatabase& database)
    {
        std::vector<std::string> tables;
        const Statement names = Prepare(database, "SELECT name FROM sqlite_master WHERE type='table' AND name NOT LIKE "
                                                  "'sqlite_%' ORDER BY name");

        while (sqlite3_step(names.get()) == SQLITE_ROW)
        {
            tables.emplace_back(reinterpret_cast<const char*>(sqlite3_column_text(names.get(), 0)));
        }

        std::vector<std::string> lines;

        for (const std::string& table : tables)
        {
            const Statement rows = Prepare(database, "SELECT * FROM [" + table + "] ORDER BY rowid");
            const int columns = sqlite3_column_count(rows.get());
            lines.push_back("T\t" + table);
            std::string heading = "C";

            for (int i = 0; i < columns; ++i)
            {
                heading += std::string("\t") + sqlite3_column_name(rows.get(), i);
            }

            lines.push_back(heading);

            while (sqlite3_step(rows.get()) == SQLITE_ROW)
            {
                std::string line = "R";

                for (int i = 0; i < columns; ++i)
                {
                    line += "\t" + ValueText(rows.get(), i);
                }

                lines.push_back(line);
            }
        }

        return lines;
    }

    /// <summary>The lines of <paramref name="path"/>.</summary>
    std::vector<std::string> Lines(const std::filesystem::path& path)
    {
        std::vector<std::string> lines;
        std::ifstream file(path, std::ios::binary);

        for (std::string line; std::getline(file, line);)
        {
            lines.push_back(line);
        }

        return lines;
    }

    /// <summary>What a set of missions came to.</summary>
    struct GoldenCounts
    {
        size_t rows = 0;
        size_t sameRows = 0;
        size_t missions = 0;
        size_t files = 0;
        size_t sameFiles = 0;
        size_t strayFiles = 0;
    };

    /// <summary>Compares the rows read with the Windows editor's.</summary>
    void CompareRows(const std::vector<std::string>& made, const std::vector<std::string>& expected,
                     GoldenCounts& counts)
    {
        CHECK_EQ(made.size(), expected.size());
        counts.rows = expected.size();

        for (size_t i = 0; i < expected.size(); ++i)
        {
            if (i < made.size() && made[i] == expected[i])
            {
                ++counts.sameRows;
            }
            else if (i - counts.sameRows < static_cast<size_t>(NamedDifferences))
            {
                std::printf("  line %zu: %s\n  should be %s\n", i + 1, i < made.size() ? made[i].c_str() : "(none)",
                            expected[i].c_str());
            }
        }
    }

    /// <summary>
    /// The text of <paramref name="path"/> with the mission's name in place of the whole path that the original's
    /// _LOP.ABI names in a comment ("for mission C:\...\NAME_LOP.ABI"; EB-179).
    /// </summary>
    std::string WithoutFolder(const std::filesystem::path& path)
    {
        constexpr std::string_view Before = "// Lookout Point Include file for mission ";
        std::string text = Bytes(path);
        const size_t comment = text.find(Before);
        const size_t folder = comment + Before.size();
        const std::string file = path.filename().string();
        const size_t name = comment != std::string::npos ? text.find(file, folder) : comment;

        if (name != std::string::npos)
        {
            text.replace(folder, name + file.size() - folder, file.substr(0, file.rfind('_')));
        }

        return text;
    }

    /// <summary>
    /// Compares the files of <paramref name="made"/> with <paramref name="expected"/>'s, byte for byte but for the
    /// folder's name in them.
    /// </summary>
    void CompareFiles(const std::filesystem::path& made, const std::filesystem::path& expected, GoldenCounts& counts)
    {
        for (const std::filesystem::directory_entry& entry : std::filesystem::directory_iterator(expected))
        {
            ++counts.files;
            const std::string right = WithoutFolder(entry.path());
            const std::string got = WithoutFolder(made / entry.path().filename());

            if (got == right)
            {
                ++counts.sameFiles;
                continue;
            }

            if (counts.files - counts.sameFiles <= static_cast<size_t>(NamedDifferences))
            {
                const auto [ours, theirs] = std::ranges::mismatch(got, right);
                std::printf("  %s/%s: %zu bytes, should be %zu; the first difference at %td\n",
                            expected.filename().c_str(), entry.path().filename().c_str(), got.size(), right.size(),
                            ours - got.begin());
            }
        }

        for (const std::filesystem::directory_entry& entry : std::filesystem::directory_iterator(made))
        {
            if (!std::filesystem::exists(expected / entry.path().filename()))
            {
                ++counts.strayFiles;
            }
        }
    }

    /// <summary>
    /// Imports a set's database and writes every mission of it, comparing both with what Windows' editor made.
    /// </summary>
    GoldenCounts CompareGolden(const std::filesystem::path& golden, const std::string& set)
    {
        GoldenCounts counts;
        // The import makes FitAbl.db beside the .mdb, so it works on a copy.
        const MCScratchFolder scratch(ScratchGroup, set);
        std::filesystem::copy_file(golden / set / DatabaseName, scratch.Path() / DatabaseName);
        const std::filesystem::path results = golden / ("out-" + set);
        std::vector<short> missions;

        {
            DaoDatabase database;
            database.Open((scratch.Path() / DatabaseName).c_str());
            CompareRows(RowLines(database), Lines(results / "rows.txt"), counts);
            const Statement ids = Prepare(database, "SELECT [MissionID] FROM [NewMissions] ORDER BY 1");

            while (sqlite3_step(ids.get()) == SQLITE_ROW)
            {
                missions.push_back(static_cast<short>(sqlite3_column_int(ids.get(), 0)));
            }
        }

        // The day the Windows editor's were written: the files say it.
        Vb::SetToday(COleDateTime(2026, 12, 25, 0, 0, 0).m_dt);

        for (const short id : missions)
        {
            const std::filesystem::path folder = scratch.Path() / std::to_string(id);
            std::filesystem::create_directory(folder);
            std::vector<CString> said;
            Vb::SetMessageLog(&said);
            FitAbl writer;
            CHECK(writer.WriteMissionFITFile(folder.c_str(), scratch.Path().c_str(), DatabaseName, id));
            CHECK(writer.WriteMissionScript(folder.c_str(), scratch.Path().c_str(), DatabaseName, id));
            Vb::SetMessageLog(nullptr);

            for (const CString& line : said)
            {
                std::printf("  mission %d said: %s\n", id, line.GetString());
            }

            CHECK(said.empty());
            ++counts.missions;
            CompareFiles(folder, results / std::to_string(id), counts);
        }

        Vb::SetToday(0);
        return counts;
    }
}

TEST_CASE("Editor core: the writer makes the Windows editor's files byte for byte (MC_EDITOR_GOLDEN)")
{
    const char* const golden = std::getenv(GoldenVariable);

    if (golden == nullptr)
    {
        MCTest::ReportSkip("MC_EDITOR_GOLDEN doesn't name the Windows editor's results");
        return;
    }

    for (const char* const set : GoldenSets)
    {
        try
        {
            const GoldenCounts counts = CompareGolden(golden, set);
            std::printf("  %s: %zu of %zu lines of rows, %zu missions, %zu of %zu files the same, %zu more\n", set,
                        counts.sameRows, counts.rows, counts.missions, counts.sameFiles, counts.files,
                        counts.strayFiles);
            CHECK_EQ(counts.sameRows, counts.rows);
            CHECK_EQ(counts.sameFiles, counts.files);
            CHECK_EQ(counts.strayFiles, static_cast<size_t>(0));
        }
        catch (CException* exception)
        {
            char message[MAX_PATH * 2] = "";
            exception->GetErrorMessage(message, sizeof(message));
            exception->Delete();
            MCTest::ReportFailure(__FILE__, __LINE__, std::format("{}: {}", set, message));
        }
    }
}

/// <summary>
/// The window and the map command have the missions' database open at once, and so have two commands: the second to write
/// failed at once, "database is locked".
/// </summary>
TEST_CASE("Editor database: one that writes waits until another has written")
{
    if (!MCEditorTestGame::HasEditor())
    {
        return;
    }

    const MCEditorTestGame game("database-turns");
    DaoDatabase first;
    first.Open(game.DatabasePath().c_str());
    first.Execute("CREATE TABLE Turns (Number INTEGER)");
    // What the other one found, and why it stopped.
    std::string found;
    std::string error;

    // It has read before it writes, as a save looks its mission's row up: SQLite gives that no turn at all once another
    // has begun to write.
    const auto writeToo = [&]
    {
        try
        {
            DaoDatabase second;
            second.Open(game.DatabasePath().c_str());
            DaoTransaction transaction(second);
            const Statement count = Prepare(second, "SELECT COUNT(*) FROM Turns");
            found = std::format("{} row, {}", sqlite3_step(count.get()) == SQLITE_ROW ? "a" : "no",
                                sqlite3_column_int(count.get(), 0));
            second.Execute("INSERT INTO Turns VALUES (2)");
            transaction.Commit();
        }
        catch (DaoException* exception)
        {
            error = exception->m_strDescription.GetString();
            exception->Delete();
        }
    };

    {
        DaoTransaction transaction(first);
        first.Execute("INSERT INTO Turns VALUES (1)");
        std::jthread other(writeToo);
        std::this_thread::sleep_for(std::chrono::milliseconds(500));
        transaction.Commit();
    }

    CHECK_EQ(error, "");
    CHECK_EQ(found, "a row, 1");

    // One that has begun to write has its turn, whether it has written yet or not; one that only reads needs none.
    DaoTransaction transaction(first);
    DaoDatabase reader;
    reader.Open(game.DatabasePath().c_str());
    const DaoTransaction reading(reader, DaoAccess::Read);
    const Statement rows = Prepare(reader, "SELECT COUNT(*) FROM Turns");
    CHECK_EQ(sqlite3_step(rows.get()), SQLITE_ROW);
    CHECK_EQ(sqlite3_column_int(rows.get(), 0), 2);
    CHECK(sqlite3_txn_state(first.GetHandle(), nullptr) == SQLITE_TXN_WRITE);
}

/// <summary>
/// A .dpk's archive is made under a name of its own and called by its map's in the file: for a map called Terrain it was
/// made, and then deleted, as the game's TERRAIN.FST.
/// </summary>
TEST_CASE("Distribution file: the archive in it is kept under another name while it's made")
{
    CHECK_EQ(std::string(distributionArchiveName("yard").GetString()), "yard.FST");
    // MCXTRACT.EXE puts it in the game's folder under the name it has in the file.
    CHECK_EQ(std::string(distributionArchiveName("Terrain").GetString()), "Terrain_MAP.FST");

    const MCScratchFolder folder("mc_editor", "distribution");
    const auto path = [&folder](std::string_view name) { return CString((folder.Path() / name).string().c_str()); };
    WriteBytes(folder.Path() / "Terrain.sol", "a save");
    WriteBytes(folder.Path() / "copies.FST", "the map's files");
    const CString archiveName = distributionArchiveName("Terrain");
    WriteBytes(folder.Path() / "list.rsp",
               std::format("{}\r\n{}\r\n\r\n", path("Terrain.sol").GetString(), archiveName.GetString()));
    const auto build = [&]
    {
        return buildFastFile(path("list.rsp"), path("sent.dpk"),
                             ListedElsewhere{.name = archiveName, .path = path("copies.FST")});
    };

    CHECK(build());

    // The directory's entry has the name listed, and its bytes are the other file's.
    const std::string sent = Bytes(folder.Path() / "sent.dpk");
    CHECK(sent.contains(std::string("Terrain_MAP.FST") + '\0'));
    CHECK(!sent.contains("copies.FST"));
    CHECK(sent.ends_with("a savethe map's files"));

    // One that isn't all written, or lacks a file, isn't taken for made, and the one before it stays.
    const auto isKept = [&]
    { return Bytes(folder.Path() / "sent.dpk") == sent && !std::filesystem::exists(folder.Path() / "sent.dpk.new"); };
    {
        const FullDisk full(sent.size() - 1);
        CHECK(!build());
    }

    CHECK(isKept());
    std::filesystem::remove(folder.Path() / "copies.FST");
    CHECK(!build());
    CHECK(isKept());
}

/// <summary>
/// A script of the mission's that couldn't be copied was left out of the .dpk as if there were none, and the mission in it
/// had units without their orders.
/// </summary>
TEST_CASE("Distribution file: a script that is there and can't be copied is listed, so no file is made without it")
{
    const MCScratchFolder folder("mc_editor", "distribution-scripts");
    const CString missions((folder.Path().string() + "/").c_str());

    for (const std::string_view script : {"yard_OWN.abi", "yardOrders.abl"})
    {
        const auto listed = [&]
        {
            CStringArray lines;
            const CString line = script.contains("OWN") ? copyOwnScriptToPack("yard", "copy", missions, lines)
                                                        : copyOrdersScript("yard", "copy", missions, 1, lines);
            CHECK_EQ(lines.GetSize(), line.IsEmpty() ? 0 : 1);
            return !line.IsEmpty();
        };

        MCTest::Scope named(script);
        CHECK(!listed());
        WriteBytes(folder.Path() / script, "a script");
        CHECK(listed());
        const WithoutRights sealed(folder.Path() / script, std::filesystem::perms::owner_read);
        CHECK(listed());
    }
}

/// <summary>
/// A script or an include the disk had no room for was taken for written, and the save for done: the mission had half of it.
/// </summary>
TEST_CASE("Editor core: the writer says which file it couldn't write")
{
    const MCScratchFolder folder("mc_editor", "writer-full");
    const CString path((folder.Path() / "yard.ABL").string().c_str());
    // Past what is buffered, so written before it's closed, and within it.
    constexpr int32_t Written[] = {0x10000, 0x10};

    for (const int32_t size : Written)
    {
        VbFile file;
        file.Open(path);
        CString said;

        {
            const FullDisk full(size / 2);
            file.Text(CString('x', size));

            try
            {
                file.Close();
            }
            catch (const VbError& error)
            {
                said = error.description;
            }
        }

        CHECK_EQ(std::string(said), std::format("Couldn't write {}.", static_cast<const char*>(path)));
        CHECK(!file.IsOpen());
        // With room again it's written.
        file.Open(path);
        file.Text(CString('x', size));
        file.Close();
        CHECK_EQ(Bytes(folder.Path() / "yard.ABL").size(), static_cast<size_t>(size));
    }
}

#endif
