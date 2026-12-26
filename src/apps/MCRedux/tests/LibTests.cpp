#include "stdafx.h"
#include "MCTest.h"
#include "MCFastFileFixture.h"
#include "MCFileSizeLimit.h"
#include "MCFilePatchFixture.h"
#include "MCProcessLimit.h"
#include "MCScratchFolder.h"
#include "TestGame.h"
#include "fakes/MCMemoryFileSource.h"
#include "fixtures/MCPakBytes.h"
#include "lib/MCDice.h"
#include "lib/MCDiskFile.h"
#include "lib/MCFastFileSet.h"
#include "lib/MCFatal.h"
#include "lib/MCFilePatch.h"
#include "lib/MCFile.h"
#include "lib/MCFilesAhead.h"
#include "lib/MCFitIniFile.h"
#include "lib/MCFrameOfRef.h"
#include "lib/MCIDString.h"
#include "lib/MCLz.h"
#include "lib/MCPacketFile.h"
#include "lib/MCPriorityQueue.h"
#include "lib/MCRetryDelay.h"
#include "lib/MCThreadKeeper.h"
#include "lib/MCWorkers.h"
#include "main/MCGameContext.h"
#include "main/MCPrefs.h"
#include "main/MCSystemConfig.h"
#include "platform/MCFileSystem.h"
#include "platform/MCRegistry.h"
#include "platform/MCThreadPriority.h"

#include <sstream>

namespace
{
    /// <summary>A scratch folder of the test's own under the temp folder, deleted with it.</summary>
    class ScratchFolder : public MCScratchFolder
    {
    public:
        explicit ScratchFolder(std::string_view name) : MCScratchFolder("mc_lib_tests", name) {}

        /// <summary>The path of <paramref name="name"/> in the folder, as a string the file layer takes.</summary>
        std::string operator/(std::string_view name) const
        {
            return MCFileSystem::ToUtf8(Path() / MCFileSystem::FromUtf8(name));
        }
    };

    std::vector<uint8_t> Bytes(std::string_view text)
    {
        return std::vector<uint8_t>(text.begin(), text.end());
    }

    void WriteFile(const std::filesystem::path& path, std::span<const uint8_t> bytes)
    {
        std::ofstream out(path, std::ios::binary);
        out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    }

    std::vector<uint8_t> ReadFile(const std::filesystem::path& path)
    {
        std::ifstream in(path, std::ios::binary);
        return std::vector<uint8_t>(std::istreambuf_iterator<char>(in), {});
    }

    std::vector<uint8_t> RoundTrip(const std::vector<uint8_t>& data)
    {
        const std::vector<uint8_t> packed = LZCompress(data);
        std::vector<uint8_t> unpacked(data.size() + 16);
        unpacked.resize(static_cast<size_t>(LZDecomp(unpacked, packed)));
        return unpacked;
    }

    int32_t Get32(const std::vector<uint8_t>& bytes, size_t at)
    {
        return std::bit_cast<int32_t>(std::array{bytes[at], bytes[at + 1], bytes[at + 2], bytes[at + 3]});
    }

    /// <summary>Text that packs well.</summary>
    std::vector<uint8_t> Repetitive(size_t size)
    {
        std::vector<uint8_t> data(size);

        for (size_t i = 0; i < size; ++i)
        {
            data[i] = static_cast<uint8_t>("MechCommander "[i % 14]);
        }

        return data;
    }

    /// <summary>Bytes that don't pack.</summary>
    std::vector<uint8_t> Noise(size_t size, uint32_t seed)
    {
        std::vector<uint8_t> data(size);

        for (uint8_t& b : data)
        {
            seed = seed * 1103515245 + 12345;
            b = static_cast<uint8_t>(seed >> 16);
        }

        return data;
    }

    using namespace MCFastFileFixture;
    using namespace MCFilePatchFixture;
}

TEST_CASE("lz: packing then unpacking gives the input back")
{
    CHECK(RoundTrip(Repetitive(20000)) == Repetitive(20000));
    // Random bytes fill the dictionary and force clears at every code width.
    CHECK(RoundTrip(Noise(200000, 12345)) == Noise(200000, 12345));
    const std::vector<uint8_t> one{42};
    CHECK(RoundTrip(one) == one);
    const std::vector<uint8_t> runs(5000, 7);
    CHECK(RoundTrip(runs) == runs);
    CHECK(LZCompress(Repetitive(20000)).size() < 20000u / 4);
}

/// <summary>
/// An empty input is a clear code and an end code (9 bits each: three bytes), with no padding; the decoder stops
/// three bytes before the end, so it unpacks to nothing.
/// </summary>
TEST_CASE("lz: an empty input packs to a clear and an end code")
{
    const std::vector<uint8_t> packed = LZCompress({});
    REQUIRE_EQ(packed.size(), 3u);
    // 256 then 257, 9 bits each, LSB first.
    CHECK_EQ(packed[0], 0x00);
    CHECK_EQ(packed[1], 0x03);
    CHECK_EQ(packed[2], 0x02);
    std::array<uint8_t, 8> out{};
    CHECK_EQ(LZDecomp(out, packed), 0);
}

/// <summary>Damaged data never unpacks past the output (a port fix; the original trusted the stream).</summary>
TEST_CASE("lz: damaged data never writes past the output")
{
    for (uint32_t seed = 1; seed <= 50; ++seed)
    {
        MCTest::Scope scope(std::format("seed {}", seed));
        const std::vector<uint8_t> garbage = Noise(64 + seed * 7, seed);
        std::vector<uint8_t> guarded(48, 0xcd);
        const int32_t written = LZDecomp(std::span(guarded).first(40), garbage);
        CHECK(written >= 0 && written <= 40);
        CHECK(std::ranges::all_of(std::span(guarded).subspan(40), [](uint8_t b) { return b == 0xcd; }));
    }
}

/// <summary>
/// Data made to go on for ever stops once the output is full: a million codes, each a string as long as they get, take no
/// longer than the few that fill it.
/// </summary>
TEST_CASE("lz: data that goes on past the output is left there")
{
    constexpr size_t Codes = 1'000'000;
    const std::vector<uint8_t> packed = LZCompress(std::vector<uint8_t>(Codes, 7));
    std::vector<uint8_t> endless(packed.begin(), packed.end() - 3);

    // Its last code again and again.
    while (endless.size() < Codes)
    {
        endless.insert(endless.end(), packed.end() - 9, packed.end() - 3);
    }

    std::array<uint8_t, 40> out{};
    const auto started = std::chrono::steady_clock::now();

    for (int32_t time = 0; time < 1000; time++)
    {
        CHECK_EQ(LZDecomp(out, endless), 40);
    }

    CHECK(std::chrono::steady_clock::now() - started < std::chrono::seconds(5));
    CHECK(std::ranges::all_of(out, [](uint8_t b) { return b == 7; }));
}

/// <summary>
/// A FastFile's entries are found by name with case ignored (the first of two equal names), read raw or unpacked,
/// and an MCFile opens a path the disk lacks from the first FastFile that has it.
/// </summary>
TEST_CASE("fastfile: entries are found by name and read raw or unpacked")
{
    ScratchFolder folder("fastfile");
    const std::vector<uint8_t> text = Bytes("FITini\r\n[Block]\r\nl Value = 7\r\n\r\nFITend\r\n");
    const std::vector<uint8_t> packed = Repetitive(5000);
    WriteFile(folder.Path() / "test.fst", BuildFastFile({{"data\\a.txt", Bytes("first"), false},
                                                         {"DATA\\B.BIN", packed, true},
                                                         {"data\\A.TXT", Bytes("second"), false},
                                                         {"data\\c.fit", text, true}}));

    auto fastFile = MCFastFile::Create(folder / "test.fst");
    REQUIRE(fastFile.has_value());
    MCFastFile& archive = **fastFile;
    CHECK_EQ(archive.GetNumFiles(), 4);
    CHECK_EQ(archive.Find("Data\\b.bin"), std::optional<int32_t>(1));
    CHECK_EQ(archive.Find("data\\a.txt"), std::optional<int32_t>(0));
    CHECK(!archive.Find("data\\d.txt").has_value());
    CHECK_EQ(archive.GetEntries()[1].GetName(), std::string_view("DATA\\B.BIN"));
    CHECK(archive.GetEntries()[1].Size < archive.GetEntries()[1].RealSize);

    std::vector<uint8_t> data(packed.size());
    CHECK_EQ(archive.ReadEntry(1, data), static_cast<int32_t>(packed.size()));
    CHECK(data == packed);
    CHECK(!MCFastFile::Create(folder / "missing.fst").has_value());

    // Through the file layer: nothing on disk or in memory has these, so they come from the FastFiles.
    MCTestContextScope scope;
    MCFastFileSet& fastFiles = scope.Context().SetFastFiles(std::make_unique<MCFastFileSet>());
    REQUIRE(fastFiles.Open(folder / "test.fst").has_value());
    CHECK(!fastFiles.Open(folder / "missing.fst").has_value());
    CHECK_EQ(fastFiles.Files().size(), 1u);
    scope.Context().SetFiles(std::make_unique<MCMemoryFileSource>());

    MCFile file;
    REQUIRE_EQ(file.Open("data\\b.bin"), NO_ERR);
    CHECK_EQ(file.GetLength(), static_cast<uint32_t>(packed.size()));
    CHECK_EQ(file.ReadByte(), packed[0]);
    REQUIRE_EQ(file.Seek(-1, SEEK_END), NO_ERR);
    CHECK_EQ(file.ReadByte(), packed.back());
    CHECK(file.Eof());
    file.Close();
    CHECK(!file.IsOpen());

    REQUIRE_EQ(file.Open("data\\a.txt"), NO_ERR);
    std::string first(5, '\0');
    CHECK_EQ(file.Read(std::span(reinterpret_cast<uint8_t*>(first.data()), 5)), 5);
    CHECK_EQ(first, std::string("first"));
    file.Close();

    MCFitIniFile fit;
    REQUIRE_EQ(fit.Open("data\\c.fit"), NO_ERR);
    REQUIRE_EQ(fit.SeekBlock("Block"), 0);
    CHECK(fit.Read<int32_t>("Value") == MCFitResult<int32_t>(7));
    fit.Close();

    CHECK_EQ(file.Open("data\\nothere.bin"), FILE_NOT_FOUND);
    CHECK(file.GetFilename().empty());
}

namespace
{
    /// <summary>Bytes no two neighbouring stretches share, so a read from the wrong place shows.</summary>
    std::vector<uint8_t> MixedBytes(size_t size)
    {
        constexpr uint32_t Mix = 2654435761u;
        std::vector<uint8_t> bytes(size);
        std::ranges::generate(bytes, [at = uint32_t{0}]() mutable { return static_cast<uint8_t>((at++ * Mix) >> 24); });
        return bytes;
    }

    /// <summary><paramref name="bytes"/>' bytes at <paramref name="offset"/>, as many of <paramref name="size"/> as it has.</summary>
    std::vector<uint8_t> BytesAt(const std::vector<uint8_t>& bytes, size_t offset, size_t size)
    {
        const size_t from = std::min(offset, bytes.size());
        return std::vector<uint8_t>(bytes.begin() + static_cast<ptrdiff_t>(from),
                                    bytes.begin() + static_cast<ptrdiff_t>(std::min(bytes.size(), from + size)));
    }

    /// <summary>What <paramref name="file"/> reads at <paramref name="offset"/>, up to <paramref name="size"/> bytes.</summary>
    std::vector<uint8_t> DiskBytes(MCDiskFile& file, size_t offset, size_t size)
    {
        std::vector<uint8_t> got(size);
        got.resize(file.ReadAt(static_cast<uint32_t>(offset), got));
        return got;
    }
}

/// <summary>
/// Port-only: a buffered disk file (the original's loose files, read a byte, word or line at a time; the music and
/// movies) reads through a buffer of its own, the same bytes as a plain read: 16 KB first, doubled at each fill that
/// carries on where the last read ended, up to 256 KB; back to 16 KB after a jump; a read across the buffer's end takes
/// what it holds and carries on from there; a read of the next fill's size or more straight in, the buffer kept; short
/// past the end.
/// </summary>
TEST_CASE("disk file: a buffered file's buffer grows while it's read in order, and starts again small after a jump")
{
    ScratchFolder folder("disk-file-buffered");
    constexpr size_t First = MCDiskFile::FirstFillBytes;
    constexpr size_t Most = MCDiskFile::MostFillBytes;
    constexpr size_t FileBytes = Most * 8;
    const std::vector<uint8_t> bytes = MixedBytes(FileBytes);
    const std::filesystem::path path = folder.Path() / "bytes.bin";
    WriteFile(path, bytes);
    std::optional<MCDiskFile> opened = MCDiskFile::Open(path, MCDiskFileMode::Read, MCDiskFileReads::Buffered);
    REQUIRE(opened.has_value());
    MCDiskFile& file = *opened;
    CHECK_EQ(file.Length(), static_cast<uint32_t>(FileBytes));
    CHECK(!MCDiskFile::Open(folder.Path() / "missing.bin", MCDiskFileMode::Read, MCDiskFileReads::Buffered));

    // Byte by byte from the start, as the original reads: fills of 16, 32, 64, 128, 256 and 256 KB.
    constexpr size_t InOrder = First * (1 + 2 + 4 + 8 + 16) + Most;
    std::vector<uint8_t> sequential;

    for (size_t at = 0; at < InOrder; ++at)
    {
        std::array<uint8_t, 1> one{};

        if (file.Read(one) == one.size())
        {
            sequential.push_back(one.front());
        }
    }

    CHECK(sequential == BytesAt(bytes, 0, InOrder));
    CHECK_EQ(file.SystemReads(), size_t{6});

    // A jump: 16 KB again, then 32 KB carrying on from there.
    const size_t jump = Most * 6;
    CHECK(DiskBytes(file, jump, 2) == BytesAt(bytes, jump, 2));
    CHECK_EQ(file.SystemReads(), size_t{7});
    CHECK(DiskBytes(file, jump + 2, First - 2) == BytesAt(bytes, jump + 2, First - 2));
    CHECK_EQ(file.SystemReads(), size_t{7});
    CHECK(DiskBytes(file, jump + First, 1) == BytesAt(bytes, jump + First, 1));
    CHECK_EQ(file.SystemReads(), size_t{8});

    // A word across the buffer's end: its first byte from the buffer, the rest from the next fill (64 KB).
    const size_t bufferEnd = jump + First * 3;
    CHECK(DiskBytes(file, bufferEnd - 1, 2) == BytesAt(bytes, bufferEnd - 1, 2));
    CHECK_EQ(file.SystemReads(), size_t{9});
    CHECK(DiskBytes(file, bufferEnd + First * 4 - 2, 2) == BytesAt(bytes, bufferEnd + First * 4 - 2, 2));
    CHECK_EQ(file.SystemReads(), size_t{9});

    // A read of the next fill's size or more: straight in, the buffer kept; a fill carrying on from it doubles.
    CHECK(DiskBytes(file, 100, First * 8) == BytesAt(bytes, 100, First * 8));
    CHECK_EQ(file.SystemReads(), size_t{10});
    CHECK(DiskBytes(file, bufferEnd + 10, 2) == BytesAt(bytes, bufferEnd + 10, 2));
    CHECK_EQ(file.SystemReads(), size_t{10});
    CHECK(DiskBytes(file, 100 + First * 8, First * 8 - 1) == BytesAt(bytes, 100 + First * 8, First * 8 - 1));
    CHECK_EQ(file.SystemReads(), size_t{11});

    // Past the end, short: across it, at it, beyond it, and a large read across it.
    CHECK(DiskBytes(file, FileBytes - 5, 20) == BytesAt(bytes, FileBytes - 5, 5));
    CHECK(DiskBytes(file, FileBytes, 4).empty());
    CHECK(DiskBytes(file, FileBytes + 1000, 4).empty());
    CHECK(DiskBytes(file, FileBytes - 100, Most * 2) == BytesAt(bytes, FileBytes - 100, 100));

    // Read goes on from where the last read ended.
    CHECK(DiskBytes(file, 10, 2) == BytesAt(bytes, 10, 2));
    std::array<uint8_t, 4> next{};
    REQUIRE_EQ(file.Read(next), next.size());
    CHECK(std::vector<uint8_t>(next.begin(), next.end()) == BytesAt(bytes, 12, 4));
}

/// <summary>
/// Port-only: a buffered file of 256 KB or less is read whole at its first read, every read after it from memory; and
/// an archive's file (direct) reads each time exactly the bytes asked for, one call each, short past its end.
/// </summary>
TEST_CASE("disk file: a small file is read whole at its first read, and an archive's reads are the bytes asked")
{
    ScratchFolder folder("disk-file-small");
    constexpr size_t FileBytes = 100 * 1024;
    const std::vector<uint8_t> bytes = MixedBytes(FileBytes);
    const std::filesystem::path path = folder.Path() / "small.bin";
    WriteFile(path, bytes);

    std::optional<MCDiskFile> buffered = MCDiskFile::Open(path, MCDiskFileMode::Read, MCDiskFileReads::Buffered);
    REQUIRE(buffered.has_value());

    for (const auto& [offset, size] : {std::pair<size_t, size_t>{50000, 4},
                                       {0, 5},
                                       {FileBytes - 3, 3},
                                       {FileBytes - 1, 10},
                                       {FileBytes, 4},
                                       {20000, 30000},
                                       {7, 70000}})
    {
        MCTest::Scope scope(std::format("{} bytes at {}", size, offset));
        CHECK(DiskBytes(*buffered, offset, size) == BytesAt(bytes, offset, size));
    }

    CHECK_EQ(buffered->SystemReads(), size_t{1});

    std::optional<MCDiskFile> direct = MCDiskFile::Open(path, MCDiskFileMode::Read, MCDiskFileReads::Direct);
    REQUIRE(direct.has_value());
    CHECK(DiskBytes(*direct, 10, 2) == BytesAt(bytes, 10, 2));
    CHECK(DiskBytes(*direct, 12, 2) == BytesAt(bytes, 12, 2));
    CHECK_EQ(direct->SystemReads(), size_t{2});
    std::array<uint8_t, 4> next{};
    REQUIRE_EQ(direct->Read(next), next.size());
    CHECK(std::vector<uint8_t>(next.begin(), next.end()) == BytesAt(bytes, 14, 4));
    CHECK_EQ(direct->SystemReads(), size_t{3});
    CHECK(DiskBytes(*direct, FileBytes - 2, 10) == BytesAt(bytes, FileBytes - 2, 2));
    CHECK(DiskBytes(*direct, FileBytes * 2, 4).empty());

    // An empty file reads nothing.
    WriteFile(folder.Path() / "empty.bin", {});
    std::optional<MCDiskFile> empty =
        MCDiskFile::Open(folder.Path() / "empty.bin", MCDiskFileMode::Read, MCDiskFileReads::Buffered);
    REQUIRE(empty.has_value());
    CHECK(DiskBytes(*empty, 0, 4).empty());
}

/// <summary>
/// Port-only: a disk file's writes go at their offset and empty its buffer, so what it reads after is what it wrote;
/// writing past the end makes the file longer; a file created over one empties it; and another handle opens it while
/// it's open, as a stream's could.
/// </summary>
TEST_CASE("disk file: a write empties the buffer, and the bytes read back")
{
    ScratchFolder folder("disk-file-write");
    const std::filesystem::path path = folder.Path() / "written.bin";
    constexpr size_t Written = 1000;
    const std::vector<uint8_t> filler(Written, 'a');
    std::optional<MCDiskFile> file = MCDiskFile::Open(path, MCDiskFileMode::Create, MCDiskFileReads::Buffered);
    REQUIRE(file.has_value());
    CHECK_EQ(file->Write(filler), Written);
    CHECK_EQ(file->Length(), static_cast<uint32_t>(Written));

    // Read into the buffer, written over, read again: the new bytes.
    CHECK(DiskBytes(*file, 8, 7) == Bytes("aaaaaaa"));
    CHECK_EQ(file->WriteAt(10, Bytes("XYZ")), size_t{3});
    CHECK(DiskBytes(*file, 8, 7) == Bytes("aaXYZaa"));

    // Written on from the position the write left, and past the end: longer.
    CHECK_EQ(file->WriteAt(Written - 2, Bytes("yz")), size_t{2});
    CHECK_EQ(file->Write(Bytes("end")), size_t{3});
    CHECK_EQ(file->Length(), static_cast<uint32_t>(Written + 3));
    CHECK(DiskBytes(*file, Written - 4, 7) == Bytes("aayzend"));

    // Another handle opens it meanwhile and reads what was written.
    std::optional<MCDiskFile> reader = MCDiskFile::Open(path, MCDiskFileMode::Read, MCDiskFileReads::Direct);
    REQUIRE(reader.has_value());
    CHECK(DiskBytes(*reader, Written, 3) == Bytes("end"));
    reader.reset();
    file.reset();
    CHECK(ReadFile(path).size() == Written + 3);

    // Created again: empty.
    file = MCDiskFile::Open(path, MCDiskFileMode::Create, MCDiskFileReads::Buffered);
    REQUIRE(file.has_value());
    CHECK_EQ(file->Length(), uint32_t{0});
    CHECK(DiskBytes(*file, 0, 4).empty());
}

/// <summary>Seeks are checked against the length; values are little-endian; lines end at CR, CR LF or LF.</summary>
TEST_CASE("file: seek, typed reads and lines")
{
    MCTestContextScope scope;
    MCMemoryFileSource& files = scope.Context().SetFiles(std::make_unique<MCMemoryFileSource>());
    files.AddFile("data\\values.bin", std::vector<uint8_t>{0x78, 0x56, 0x34, 0x12, 0xff, 0xfe, 0x00, 0x00, 0x80, 0x3f});
    files.AddFile("data\\lines.txt", std::string_view("one\r\ntwo\rthree\nfour"));

    MCFile file;
    REQUIRE_EQ(file.Open("data\\values.bin"), NO_ERR);
    CHECK_EQ(file.FileSize(), 10u);
    CHECK_EQ(file.ReadLong(), 0x12345678);
    CHECK_EQ(file.ReadWord(), static_cast<int16_t>(-257));
    CHECK_EQ(file.ReadShort(), static_cast<int16_t>(0));
    CHECK_EQ(file.GetLogicalPosition(), 8u);
    CHECK_EQ(file.Seek(6), NO_ERR);
    CHECK_EQ(file.ReadFloat(), 1.0f);
    CHECK(file.Eof());
    CHECK_EQ(file.Seek(11), READ_PAST_EOF);
    CHECK_EQ(file.Seek(10), NO_ERR);
    CHECK_EQ(file.Seek(1, SEEK_END), READ_PAST_EOF);
    CHECK_EQ(file.Seek(-11, SEEK_END), READ_PAST_EOF);
    CHECK_EQ(file.Seek(-4, SEEK_END), NO_ERR);
    CHECK_EQ(file.Seek(2, SEEK_CUR), NO_ERR);
    CHECK_EQ(file.GetLogicalPosition(), 8u);
    CHECK_EQ(file.Seek(3, SEEK_CUR), READ_PAST_EOF);
    file.Skip(-8);
    CHECK_EQ(file.GetLogicalPosition(), 0u);
    std::array<uint8_t, 16> buffer{};
    CHECK_EQ(file.Read(buffer), 10);
    CHECK_EQ(buffer[9], 0x3f);
    file.Close();

    REQUIRE_EQ(file.Open("data\\lines.txt"), NO_ERR);
    CHECK_EQ(file.ReadLine(100), std::string("one"));
    CHECK_EQ(file.ReadLine(100), std::string("two"));
    CHECK_EQ(file.ReadLine(100), std::string("three"));
    uint8_t line[8] = {};
    CHECK_EQ(file.ReadLine(std::span(line), 7), 5);
    CHECK_EQ(std::string(reinterpret_cast<char*>(line)), std::string("four"));
    CHECK(file.Eof());
}

/// <summary>
/// Original behaviour (OB-135): a line longer than the reader looks at is cut there, and the byte after the cut is
/// lost: the next read starts one byte later.
/// </summary>
TEST_CASE("file: a line longer than the read is cut and loses the next byte")
{
    MCTestContextScope scope;
    MCMemoryFileSource& files = scope.Context().SetFiles(std::make_unique<MCMemoryFileSource>());
    files.AddFile("data\\long.txt", std::string_view("abcdefghij\r\nnext"));
    MCFile file;
    REQUIRE_EQ(file.Open("data\\long.txt"), NO_ERR);
    CHECK_EQ(file.ReadLine(4), std::string("abcd"));
    CHECK_EQ(file.ReadLine(100), std::string("fghij"));
    CHECK_EQ(file.ReadLine(100), std::string("next"));
}

/// <summary>
/// Original behaviour: the original's lines ran to their first CR, so a line feed starting one was whitespace before
/// its words. A reader of its CR LF files steps over them (SkipLineFeeds) within the line's window, as the sort tables
/// do: the Repulse's objsort.rsp starts with one, which read as an empty line set every component one off.
/// </summary>
TEST_CASE("file: line feeds starting a line are stepped over within its window")
{
    MCTestContextScope scope;
    MCMemoryFileSource& files = scope.Context().SetFiles(std::make_unique<MCMemoryFileSource>());
    files.AddFile("data\\sort.rsp", std::string_view("\n-1,0,none\r\n\n\n44,13,Sensor\r\n\r\n12,2,last"));
    MCFile file;
    REQUIRE_EQ(file.Open("data\\sort.rsp"), NO_ERR);
    CHECK_EQ(file.SkipLineFeeds(100), 1);
    CHECK_EQ(file.ReadLine(100), std::string("-1,0,none"));
    CHECK_EQ(file.SkipLineFeeds(1), 1);
    CHECK_EQ(file.SkipLineFeeds(100), 1);
    CHECK_EQ(file.ReadLine(100), std::string("44,13,Sensor"));

    // An empty line ended by a CR stays a line, as the original read it.
    CHECK_EQ(file.SkipLineFeeds(100), 0);
    CHECK_EQ(file.ReadLine(100), std::string());
    CHECK_EQ(file.SkipLineFeeds(100), 0);
    CHECK_EQ(file.ReadLine(100), std::string("12,2,last"));
    CHECK_EQ(file.SkipLineFeeds(100), 0);
}

/// <summary>
/// A child file is a window into its parent from the parent's read position. A parent read whole into memory (a
/// FastFile entry, a test's memory file) takes no window children (TOO_MANY_CHILDREN, as the original), and closing
/// a parent closes its children.
/// </summary>
TEST_CASE("file: a child window reads its part of the parent")
{
    ScratchFolder folder("child");
    WriteFile(folder.Path() / "parent.bin", Bytes("0123456789abcdef"));

    MCFile parent;
    REQUIRE_EQ(parent.Open(folder / "parent.bin"), NO_ERR);
    REQUIRE_EQ(parent.Seek(4), NO_ERR);
    MCFile child;
    REQUIRE_EQ(child.Open(parent, 6), NO_ERR);
    CHECK_EQ(child.GetLength(), 6u);
    CHECK(child.IsChild());
    CHECK(!parent.IsChild());
    CHECK_EQ(child.GetFilename(), parent.GetFilename());
    std::string text(8, '\0');
    CHECK_EQ(child.Read(std::span(reinterpret_cast<uint8_t*>(text.data()), 8)), 8);
    CHECK_EQ(text.substr(0, 6), std::string("456789"));
    CHECK_EQ(child.Seek(7), READ_PAST_EOF);
    CHECK_EQ(child.WriteByte(1), 0);

    // A window takes windows of its own, and closes them with it.
    REQUIRE_EQ(child.Seek(2), NO_ERR);
    MCFile grandchild;
    REQUIRE_EQ(grandchild.Open(child, 3), NO_ERR);
    CHECK_EQ(grandchild.GetLength(), 3u);

    parent.Close();
    CHECK(!child.IsOpen());
    CHECK(!grandchild.IsOpen());
    CHECK(!child.IsChild());
    CHECK(child.GetFilename().empty());
    CHECK_EQ(child.GetLength(), 0u);
    CHECK_EQ(child.Read(std::span(reinterpret_cast<uint8_t*>(text.data()), 8)), 0);
    CHECK_EQ(grandchild.GetLength(), 0u);
    MCFile orphan;
    CHECK_EQ(orphan.Open(child, 1), TOO_MANY_CHILDREN);

    // A child that outlives its parent is closed too.
    MCFile survivor;
    {
        MCFile shortLived;
        REQUIRE_EQ(shortLived.Open(folder / "parent.bin"), NO_ERR);
        REQUIRE_EQ(survivor.Open(shortLived, 4), NO_ERR);
        CHECK(survivor.IsOpen());
    }

    CHECK(!survivor.IsOpen());
    CHECK_EQ(survivor.ReadByte(), 0);

    MCTestContextScope scope;
    MCMemoryFileSource& files = scope.Context().SetFiles(std::make_unique<MCMemoryFileSource>());
    files.AddFile("data\\memory.bin", Bytes("0123456789"));
    MCFile memoryParent;
    REQUIRE_EQ(memoryParent.Open("data\\memory.bin"), NO_ERR);
    MCFile memoryChild;
    CHECK_EQ(memoryChild.Open(memoryParent, 4), TOO_MANY_CHILDREN);
}

/// <summary>
/// What the game writes goes to the user folder: an install file of the same name stays as it was, and reads find
/// the user's copy first. The same holds for a memory source's scratch folder.
/// </summary>
TEST_CASE("file: writes go to the user folder and never touch the install")
{
    ScratchFolder folder("overlay");
    std::filesystem::create_directories(folder.Path() / "install/data");
    const std::vector<uint8_t> original = Bytes("FITini\r\n[Prefs]\r\nl Volume = 3\r\n\r\nFITend\r\n");
    WriteFile(folder.Path() / "install/data/prefs.cfg", original);

    {
        MCTestContextScope scope;
        scope.Context().SetFiles(std::make_unique<MCDiskFileSource>());
        MCFileSystem::SetGameRoot(folder.Path() / "install");
        MCFileSystem::SetUserRoot(folder.Path() / "user");

        MCFitIniFile fit;
        REQUIRE_EQ(fit.Open("DATA\\PREFS.CFG"), 0);
        REQUIRE_EQ(fit.SeekBlock("Prefs"), 0);
        CHECK(fit.Read<int32_t>("Volume") == MCFitResult<int32_t>(3));
        fit.Close();

        MCFitIniFile out;
        REQUIRE_EQ(out.Create("data\\prefs.cfg"), 0);
        out.WriteBlock("Prefs");
        out.WriteIdLong("Volume", 9);
        out.Close();

        CHECK(std::filesystem::exists(folder.Path() / "user/data/prefs.cfg"));
        REQUIRE_EQ(fit.Open("data\\prefs.cfg"), 0);
        REQUIRE_EQ(fit.SeekBlock("Prefs"), 0);
        CHECK(fit.Read<int32_t>("Volume") == MCFitResult<int32_t>(9));
    }

    CHECK(ReadFile(folder.Path() / "install/data/prefs.cfg") == original);

    MCTestContextScope scope;
    MCMemoryFileSource& files = scope.Context().SetFiles(std::make_unique<MCMemoryFileSource>());
    files.AddFile("data\\prefs.cfg", original);
    {
        MCFitIniFile out;
        REQUIRE_EQ(out.Create("data\\prefs.cfg"), 0);
        out.WriteBlock("Prefs");
        out.WriteIdLong("Volume", 5);
    }

    MCFitIniFile fit;
    REQUIRE_EQ(fit.Open("data\\prefs.cfg"), 0);
    REQUIRE_EQ(fit.SeekBlock("Prefs"), 0);
    CHECK(fit.Read<int32_t>("Volume") == MCFitResult<int32_t>(5));
    fit.Close();
    REQUIRE(MCFileSystem::RemoveFile("data\\prefs.cfg"));
    const auto image = MCFileSystem::FindImage("data\\prefs.cfg");
    REQUIRE(image.has_value());
    CHECK(std::ranges::equal(*image, original));
}

/// <summary>
/// A launcher's match keeps the player's own settings: they're read from the player's folder once it holds them (until
/// then, from the launcher's user folder over the install, as before), and always saved there, never in the launcher's
/// folder or the install. Without a settings folder, they're the user folder's.
/// </summary>
TEST_CASE("file: the player's own settings are read and saved in their folder when a launcher gives its own")
{
    ScratchFolder folder("settings");
    std::filesystem::create_directories(folder.Path() / "install");
    const std::vector<uint8_t> original = Bytes("FITini\r\n[Prefs]\r\nl Volume = 3\r\n\r\nFITend\r\n");
    WriteFile(folder.Path() / "install/prefs.cfg", original);
    const std::filesystem::path player = folder.Path() / "player's own";
    const std::filesystem::path launcher = folder.Path() / "launcher";

    MCTestContextScope scope;
    scope.Context().SetFiles(std::make_unique<MCDiskFileSource>());
    MCFileSystem::SetGameRoot(folder.Path() / "install");
    MCFileSystem::SetUserRoot(launcher);
    // No settings folder, as a plain start has, in place of the test's own (MCTest::SettingsFolder).
    MCFileSystem::SetSettingsRoot({});
    CHECK_EQ(MCFileSystem::SettingsToRead("prefs.cfg"), "prefs.cfg");
    CHECK_EQ(MCFileSystem::SettingsToWrite("prefs.cfg"), "prefs.cfg");
    REQUIRE(MCFileSystem::SetSettingsRoot(player));

    // The settings folder is the process's: none once the test ends, however it ends.
    struct MCSettingsReset
    {
        ~MCSettingsReset() { MCFileSystem::SetSettingsRoot({}); }
    } reset;

    // The player's folder holds none yet: the install's, through the launcher's folder.
    CHECK_EQ(MCFileSystem::SettingsToRead("prefs.cfg"), "prefs.cfg");
    MCFitIniFile fit;
    REQUIRE_EQ(fit.Open(MCFileSystem::SettingsToRead("prefs.cfg")), 0);
    REQUIRE_EQ(fit.SeekBlock("Prefs"), 0);
    CHECK(fit.Read<int32_t>("Volume") == MCFitResult<int32_t>(3));
    fit.Close();

    {
        MCFitIniFile out;
        REQUIRE_EQ(out.Create(MCFileSystem::SettingsToWrite("prefs.cfg")), 0);
        out.WriteBlock("Prefs");
        out.WriteIdLong("Volume", 9);
    }

    CHECK(std::filesystem::exists(player / "prefs.cfg"));
    CHECK(!std::filesystem::exists(launcher / "prefs.cfg"));
    CHECK(ReadFile(folder.Path() / "install/prefs.cfg") == original);
    CHECK_EQ(MCFileSystem::SettingsToRead("prefs.cfg"), MCFileSystem::ToUtf8(player / "prefs.cfg"));
    REQUIRE_EQ(fit.Open(MCFileSystem::SettingsToRead("prefs.cfg")), 0);
    REQUIRE_EQ(fit.SeekBlock("Prefs"), 0);
    CHECK(fit.Read<int32_t>("Volume") == MCFitResult<int32_t>(9));
    fit.Close();

#ifdef _WIN32
    // A folder the game's paths don't reach (a network share's \\server\share, here the same folder by its \\?\
    // name): the user folder keeps them, as before.
    CHECK(!MCFileSystem::SetSettingsRoot(std::filesystem::path(L"\\\\?\\") += player));
    CHECK_EQ(MCFileSystem::SettingsToRead("prefs.cfg"), "prefs.cfg");
    CHECK_EQ(MCFileSystem::SettingsToWrite("prefs.cfg"), "prefs.cfg");
#endif
}

/// <summary>
/// The release doesn't list PREFS.CFG, so an update never replaces a taken-over folder's own: a copy with none anywhere
/// gets one where the game saves it, the folder's own that an earlier update set aside in Redux backup, else every
/// setting at its default; one the game can already read (the user folder's, the install's) is left as it is.
/// </summary>
TEST_CASE("file: a copy without prefs.cfg gets one where it's saved: the folder's own an update set aside, else the "
          "defaults")
{
    ScratchFolder folder("ensure-prefs");
    const std::filesystem::path install = folder.Path() / "install";
    const std::filesystem::path user = folder.Path() / "user";
    std::filesystem::create_directories(install);
    std::filesystem::create_directories(user);

    MCTestContextScope scope;
    scope.Context().SetFiles(std::make_unique<MCDiskFileSource>());
    MCFileSystem::SetGameRoot(install);
    MCFileSystem::SetUserRoot(user);
    // No settings folder, as a plain start has, in place of the test's own (MCTest::SettingsFolder).
    MCFileSystem::SetSettingsRoot({});

    // None anywhere (a new install): the defaults, in the user folder; the install untouched.
    REQUIRE(EnsurePrefs());
    REQUIRE(std::filesystem::is_regular_file(user / "prefs.cfg"));
    CHECK(!std::filesystem::exists(install / "prefs.cfg"));
    MCFitIniFile fit;
    REQUIRE_EQ(fit.Open(MCFileSystem::SettingsToRead("prefs.cfg")), 0);
    REQUIRE_EQ(fit.SeekBlock("MechCommander"), 0);
    CHECK(fit.Read<int32_t>("PrefsVersion") == MCFitResult<int32_t>(PrefsVersion));
    CHECK(!fit.Read<int32_t>("Difficulty").has_value());
    fit.Close();

    // The user folder's, once there, is the player's: left as it is, a set-aside one notwithstanding.
    const std::vector<uint8_t> players = Bytes("FITini\r\n[MechCommander]\r\nl Difficulty = 2\r\n\r\nFITend\r\n");
    WriteFile(user / "prefs.cfg", players);
    const std::vector<uint8_t> setAside =
        Bytes("FITini\r\n[MechCommander]\r\nl Difficulty = 1\r\nl MusicVolume = 40\r\n\r\nFITend\r\n");
    std::filesystem::create_directories(install / "Redux backup");
    WriteFile(install / "Redux backup/prefs.cfg", setAside);
    REQUIRE(EnsurePrefs());
    CHECK(ReadFile(user / "prefs.cfg") == players);

    // A taken-over folder's own in the install, none in the user folder: read from there as ever, nothing made.
    std::filesystem::remove(user / "prefs.cfg");
    const std::vector<uint8_t> folders = Bytes("FITini\r\n[MechCommander]\r\nl Difficulty = 3\r\n\r\nFITend\r\n");
    WriteFile(install / "prefs.cfg", folders);
    REQUIRE(EnsurePrefs());
    CHECK(!std::filesystem::exists(user / "prefs.cfg"));
    CHECK(ReadFile(install / "prefs.cfg") == folders);

    // None but the one an update set aside (release 8 replaced a taken-over folder's, and release 9 drops the default
    // it put there): carried over to the user folder as it was, and kept in Redux backup for the uninstall.
    std::filesystem::remove(install / "prefs.cfg");
    REQUIRE(EnsurePrefs());
    CHECK(ReadFile(user / "prefs.cfg") == setAside);
    CHECK(ReadFile(install / "Redux backup/prefs.cfg") == setAside);

    // A launcher's match with the player's own folder and none anywhere: made there, never in the launcher's.
    std::filesystem::remove(user / "prefs.cfg");
    std::filesystem::remove(install / "Redux backup/prefs.cfg");
    const std::filesystem::path player = folder.Path() / "player's own";
    REQUIRE(MCFileSystem::SetSettingsRoot(player));

    struct MCSettingsReset
    {
        ~MCSettingsReset() { MCFileSystem::SetSettingsRoot({}); }
    } reset;

    REQUIRE(EnsurePrefs());
    CHECK(std::filesystem::is_regular_file(player / "prefs.cfg"));
    CHECK(!std::filesystem::exists(user / "prefs.cfg"));
    CHECK_EQ(MCFileSystem::SettingsToRead("prefs.cfg"), MCFileSystem::ToUtf8(player / "prefs.cfg"));
}

#if !defined(_WIN32)
/// <summary>
/// OB-245 (fixed): ACCEPT's settings are written beside prefs.cfg and put in its place only once all of them are on the
/// disk, so a write cut short (here a full disk: no file past a few hundred bytes) leaves the old settings as they were;
/// and a prefs.cfg that can't be read (empty, or its header alone, as a write cut short left it before) is replaced by
/// the defaults instead of stopping every start. Port-only (Redux HD, the WIP 15 review's Other 3): beside it under a
/// name of its own, so another copy of the game saving its settings at the same time keeps its own (release 9's WIP
/// builds shared prefs.cfg.tmp, each writing into the other's). Mac only (MCFileSizeLimit).
/// </summary>
TEST_CASE_ISOLATED("file: prefs.cfg cut short by a full disk keeps the old settings, and one that can't be read starts "
                   "from the defaults (OB-245)")
{
    ScratchFolder folder("prefs-durably");
    const std::filesystem::path install = folder.Path() / "install";
    const std::filesystem::path user = folder.Path() / "user";
    std::filesystem::create_directories(install);
    std::filesystem::create_directories(user);
    MCTestContextScope scope;
    scope.Context().SetFiles(std::make_unique<MCDiskFileSource>());
    MCFileSystem::SetGameRoot(install);
    MCFileSystem::SetUserRoot(user);
    MCFileSystem::SetSettingsRoot({});

    // More settings than the full disk takes.
    constexpr int32_t Keys = 64;
    constexpr rlim_t FullAt = 256;
    const auto many = [](MCFitIniFile& prefs)
    {
        prefs.WriteBlock(PrefsBlock);

        for (int32_t key = 0; key < Keys; key++)
        {
            prefs.WriteIdLong(std::format("Key{}", key), key);
        }
    };

    const std::vector<uint8_t> players = Bytes("FITini\r\n[MechCommander]\r\nl Difficulty = 2\r\n\r\nFITend\r\n");
    WriteFile(user / "prefs.cfg", players);
    // Another copy's settings under the name the WIP builds shared, as they would be while it saves them.
    const std::vector<uint8_t> others = Bytes("another copy's");
    WriteFile(user / "prefs.cfg.tmp", others);
    // What this copy's writes left beside prefs.cfg (MCUpdateDisk's BesideName: a number of its own, then .tmp).
    const auto leftBeside = [&user]
    {
        constexpr std::string_view Start = "prefs.cfg.";
        return std::ranges::count_if(std::filesystem::directory_iterator(user),
                                     [&](const std::filesystem::directory_entry& entry)
                                     {
                                         const std::string name = MCFileSystem::ToUtf8(entry.path().filename());
                                         return name.starts_with(Start) && name.ends_with(".tmp") &&
                                                name != "prefs.cfg.tmp";
                                     });
    };

    bool written = true;

    {
        const MCFileSizeLimit full(FullAt);
        REQUIRE(full.Set());
        written = WritePrefsDurably(PrefsFile, many);
    }

    CHECK(!written);
    CHECK(ReadFile(user / "prefs.cfg") == players);
    CHECK_EQ(leftBeside(), 0);

    // With room, they're all there; the other copy's as it was.
    REQUIRE(WritePrefsDurably(PrefsFile, many));
    CHECK_EQ(leftBeside(), 0);
    CHECK(ReadFile(user / "prefs.cfg.tmp") == others);
    std::filesystem::remove(user / "prefs.cfg.tmp");

    {
        MCFitIniFile prefs;
        REQUIRE_EQ(prefs.Open(MCFileSystem::SettingsToRead(PrefsFile)), 0);
        REQUIRE_EQ(prefs.SeekBlock(PrefsBlock), 0);
        CHECK(prefs.Read<int32_t>(std::format("Key{}", Keys - 1)) == MCFitResult<int32_t>(Keys - 1));
    }

    // Empty, its header alone, or without the settings' block: read as every setting at its default, and the file
    // replaced by them.
    for (const std::string_view unreadable :
         {std::string_view(), std::string_view("FITini \r\n"), std::string_view("FITini\r\n[Other]\r\nl A = 1\r\n")})
    {
        MCTest::Scope entry(std::format("{} bytes", unreadable.size()));
        WriteFile(user / "prefs.cfg", Bytes(unreadable));
        MCFitIniFile prefs;
        REQUIRE_EQ(OpenPrefs(prefs), 0);
        CHECK(prefs.Read<int32_t>("PrefsVersion") == MCFitResult<int32_t>(PrefsVersion));
        CHECK(!prefs.Read<int32_t>("Difficulty").has_value());
        prefs.Close();
        MCFitIniFile again;
        REQUIRE_EQ(again.Open(MCFileSystem::SettingsToRead(PrefsFile)), 0);
        CHECK_EQ(again.SeekBlock(PrefsBlock), 0);
    }

    // A readable one is the player's: opened as it is.
    WriteFile(user / "prefs.cfg", players);
    MCFitIniFile prefs;
    REQUIRE_EQ(OpenPrefs(prefs), 0);
    CHECK(prefs.Read<int32_t>("Difficulty") == MCFitResult<int32_t>(2));
    prefs.Close();
    CHECK(ReadFile(user / "prefs.cfg") == players);
}

/// <summary>
/// Port-only (Redux HD, the WIP 15 review's Other 1): a prefs.cfg that can't be read on a disk that takes no file of the
/// defaults either (full, or its folder read-only) opens as every setting at its default, from memory, and the game
/// starts; the file is left as it was. Release 9 stopped every start with "Could not open prefs.cfg." Mac only
/// (MCFileSizeLimit, the folder's permissions).
/// </summary>
TEST_CASE_ISOLATED("file: an unreadable prefs.cfg on a full or read-only disk opens as the defaults, from memory")
{
    ScratchFolder folder("prefs-in-memory");
    const std::filesystem::path install = folder.Path() / "install";
    const std::filesystem::path user = folder.Path() / "user";
    std::filesystem::create_directories(install);
    std::filesystem::create_directories(user);
    MCTestContextScope scope;
    scope.Context().SetFiles(std::make_unique<MCDiskFileSource>());
    MCFileSystem::SetGameRoot(install);
    MCFileSystem::SetUserRoot(user);
    MCFileSystem::SetSettingsRoot({});
    const std::vector<uint8_t> unreadable = Bytes("FITini \r\n");
    WriteFile(user / "prefs.cfg", unreadable);

    // Opened as the defaults: the format's version, no setting of the player's.
    const auto opensAsDefaults = []
    {
        MCFitIniFile prefs;
        REQUIRE_EQ(OpenPrefs(prefs), 0);
        CHECK(prefs.Read<int32_t>("PrefsVersion") == MCFitResult<int32_t>(PrefsVersion));
        CHECK(!prefs.Read<int32_t>("Difficulty").has_value());
    };

    {
        MCTest::Scope entry("a full disk");
        constexpr rlim_t FullAt = 4;
        const MCFileSizeLimit full(FullAt);
        REQUIRE(full.Set());
        opensAsDefaults();
    }

    CHECK(ReadFile(user / "prefs.cfg") == unreadable);

    {
        MCTest::Scope entry("a read-only folder");
        constexpr std::filesystem::perms ReadOnly =
            std::filesystem::perms::owner_read | std::filesystem::perms::owner_exec;
        std::filesystem::permissions(user, ReadOnly);

        struct MCWritable
        {
            std::filesystem::path Folder;
            ~MCWritable() { std::filesystem::permissions(Folder, std::filesystem::perms::owner_all); }
        } writable{user};

        opensAsDefaults();
    }

    CHECK(ReadFile(user / "prefs.cfg") == unreadable);
}
#endif

/// <summary>
/// The runner gives each test a settings folder of its own (MCTest::SettingsFolder), in its process's temporary folder:
/// what the game saves goes there, never into the game's folder (which other runs read at the same time) or the
/// working folder. This one leaves a PREFS there; the test after it starts without it.
/// </summary>
TEST_CASE("tests: a test's settings are saved in a folder of its own, in its process's temporary folder")
{
    const std::filesystem::path folder = MCTest::SettingsFolder();
    REQUIRE(std::filesystem::is_directory(folder));
    CHECK(std::filesystem::equivalent(folder.parent_path(), std::filesystem::temp_directory_path()));
    CHECK_EQ(MCFileSystem::SettingsToWrite("prefs.cfg"), MCFileSystem::ToUtf8(folder / "prefs.cfg"));

    {
        MCFitIniFile prefs;
        REQUIRE_EQ(prefs.Create(MCFileSystem::SettingsToWrite("prefs.cfg")), 0);
        prefs.WriteBlock("MechCommander");
        prefs.WriteIdLong("Difficulty", 2);
    }

    CHECK(std::filesystem::is_regular_file(folder / "prefs.cfg"));
    CHECK_EQ(MCFileSystem::SettingsToRead("prefs.cfg"), MCFileSystem::ToUtf8(folder / "prefs.cfg"));
}

/// <summary>The test after the one above: its settings folder is empty, the PREFS that one saved gone.</summary>
TEST_CASE("tests: each test's settings folder starts empty, what the test before saved gone")
{
    const std::filesystem::path folder = MCTest::SettingsFolder();
    REQUIRE(std::filesystem::is_directory(folder));
    CHECK(std::filesystem::is_empty(folder));
    CHECK(MCFileSystem::SettingsToRead("prefs.cfg") != MCFileSystem::ToUtf8(folder / "prefs.cfg"));
}

/// <summary>
/// Two runs sharing a temporary folder (two runs of --only started by hand, say) each keep their tests' settings in a
/// folder of their own: the other run's test, emptying its folder as it starts, leaves this test's alone.
/// </summary>
TEST_CASE("tests: a run sharing this one's temporary folder leaves this run's settings alone")
{
    const std::filesystem::path folder = MCTest::SettingsFolder();
    REQUIRE(std::filesystem::is_directory(folder));
    WriteFile(folder / "prefs.cfg", Bytes("FITini\r\n[MechCommander]\r\nl Difficulty = 2\r\n\r\nFITend\r\n"));

    const auto [passed, output] =
        MCTest::StartPeer("tests: each test's settings folder starts empty, what the test before saved gone", {},
                          std::filesystem::temp_directory_path())
            .get();

    if (!CHECK(passed))
    {
        FAIL_CHECK(output);
    }

    CHECK(std::filesystem::is_regular_file(folder / "prefs.cfg"));
}

namespace
{
    /// <summary>What the runner's own tests give a run of themselves: the fault it is to have, by this option.</summary>
    constexpr std::string_view FaultOption = "runner-fault";
    /// <summary>A test that doesn't end.</summary>
    constexpr std::string_view NeverEnds = "never-ends";
    /// <summary>A test that can't run on this machine.</summary>
    constexpr std::string_view CantRun = "cant-run";
    /// <summary>An assert after the last test.</summary>
    constexpr std::string_view FailsAtEnd = "fails-at-end";
    /// <summary>An assert once a test has passed, before the next.</summary>
    constexpr std::string_view FailsBetween = "fails-between";
    /// <summary>A test whose process ends as if it had passed, before it does; and one that first prints what another
    /// process of the same test said, which did pass (a game's guest).</summary>
    constexpr std::string_view EndsEarly = "ends-early";
    constexpr std::string_view EndsAfterPeer = "ends-after-peer";
    /// <summary>A test that holds the output's lock, and doesn't end.</summary>
    constexpr std::string_view HoldsOutput = "holds-output";
    /// <summary>A test that ends leaving a process of its own running, which holds its output (not on Windows).</summary>
    constexpr std::string_view LeavesOne = "leaves-one";
    /// <summary>A test that says the time it has, and one that starts it, asking for longer than its own.</summary>
    constexpr std::string_view SaysTime = "says-time";
    constexpr std::string_view AsksForLonger = "asks-for-longer";
    /// <summary>A test that runs until the file this option names is there.</summary>
    constexpr std::string_view WaitsForFile = "waits-for-file";
    constexpr std::string_view FileOption = "runner-file";
    /// <summary>What a test says the time it has after (<see cref="SaysTime"/>).</summary>
    constexpr std::string_view TimeWords = "it has, in seconds: ";
    /// <summary>What outlasts a test's time by far, and ends, so a run that doesn't end it fails rather than hangs.</summary>
    constexpr std::chrono::seconds FarPast{30};
    /// <summary>The time the runner's own tests give those that never end, and the others.</summary>
    constexpr std::chrono::seconds ShortLife{2};
    constexpr std::chrono::seconds LongLife{60};
}

/// <summary>
/// A test of the game whose files are missing is skipped: counted and listed apart from those that passed, its run still
/// green; with --missing-game fail it fails. A run of a name no test has fails, where it ended "0 of 0" as passed.
/// </summary>
TEST_CASE_ISOLATED("tests: a test without the game's files is skipped, not passed, and a name no test has fails")
{
    // In the run that counts the skipped by why, the one for want of the game.
    if (MCTest::Option(FaultOption) == CantRun)
    {
        MCTest::ReportMissingGame("the test's own reason");
        return;
    }

    constexpr std::string_view GameTest = "game: mission 1's screen matches the recorded frames";
    const ScratchFolder noGame("no-game");
    const std::pair<std::string, std::string> game("game", MCFileSystem::ToUtf8(noGame.Path()));
    const std::string skippedLine = std::format("  SKIPPED: {}", GameTest);

    // A run told to fail them hands that to its peers.
    if (!MCTest::Option("missing-game").has_value())
    {
        const auto [passed, output] = MCTest::StartPeer(GameTest, {game}).get();
        const bool counted = output.contains("0 of 1 tests passed, 0 checks passed, 0 failed (") &&
                             output.contains(" ms), 1 skipped") && output.contains(skippedLine) &&
                             output.contains(std::format("[ SKIP: no game ] {} (", GameTest));

        if (!CHECK(passed) || !CHECK(counted))
        {
            FAIL_CHECK(output);
        }
    }

    const auto [required, requiredOutput] = MCTest::StartPeer(GameTest, {game, {"missing-game", "fail"}}).get();

    if (!CHECK(!required) || !CHECK(requiredOutput.contains(std::format("  FAILED: {}", GameTest))) ||
        !CHECK(!requiredOutput.contains(skippedLine)))
    {
        FAIL_CHECK(requiredOutput);
    }

    const auto [unnamed, unnamedOutput] = MCTest::StartPeer("no test has this name", {}).get();
    CHECK(!unnamed);
    CHECK(unnamedOutput.contains("no test is named \"no test has this name\""));
}

namespace
{
    /// <summary>What the names of the tests that never end start with, one of each kind.</summary>
    constexpr std::string_view NeverEndsTests = "tests: a test that never ends";
    /// <summary>The one of them that shares its process with others.</summary>
    constexpr std::string_view SharedNeverEnds =
        "tests: a test that never ends among those of the runner's own process";

    /// <summary>
    /// In a run of the runner's with the fault, outlasts its test's time by far (and ends, so a run that doesn't end it
    /// fails these tests rather than hanging them).
    /// </summary>
    /// <returns>Whether this is such a run.</returns>
    bool NeverEndsHere()
    {
        if (MCTest::Option(FaultOption) != NeverEnds)
        {
            return false;
        }

        std::this_thread::sleep_for(FarPast);
        return true;
    }

    /// <summary>What a run of the runner's printed, each line marked: read as this run's own, its tests' lines would count
    /// as this run's.</summary>
    void ShowRun(const std::string& output)
    {
        std::istringstream lines(output);

        for (std::string line; std::getline(lines, line);)
        {
            std::cout << "  the run: " << line << "\n";
        }
    }

    /// <summary>
    /// Runs the tests whose names hold <paramref name="filter"/>, each never ending, and checks that the run fails and
    /// names each: as the one that had its time, and among those that failed.
    /// </summary>
    void CheckEndedAndNamed(std::string_view filter, std::initializer_list<std::string_view> names)
    {
        const auto [passed, output] =
            MCTest::StartRun(filter, {{std::string(FaultOption), std::string(NeverEnds)}}, ShortLife).get();
        bool named = CHECK(!passed);

        for (const std::string_view name : names)
        {
            named =
                CHECK(output.contains(std::format("  ended after its {} seconds: {}\n", ShortLife.count(), name))) &&
                CHECK(output.contains(std::format("  FAILED: {}\n", name))) && named;
        }

        if (!named)
        {
            ShowRun(output);
        }
    }
}

/// <summary>
/// A test that never ends has its process ended at its time and is named, whether it runs in its own process or in the
/// one others share: a run held by one stood for 76 minutes, with nothing saying which it was.
/// </summary>
TEST_CASE_ISOLATED("tests: a test that never ends is ended at its time, named, and its run failed")
{
    // (In the run where the other kind leaves a process running, this is the isolated test that has the run start workers.)
    if (NeverEndsHere() || MCTest::Option(FaultOption) == LeavesOne)
    {
        return;
    }

    CheckEndedAndNamed(NeverEndsTests, {"tests: a test that never ends is ended at its time, named, and its run failed",
                                        SharedNeverEnds});
}

/// <summary>The one above's other kind: beside it in the process the others share, and alone in the runner's own.</summary>
TEST_CASE(SharedNeverEnds)
{
    if (NeverEndsHere())
    {
        return;
    }

    if (MCTest::Option(FaultOption) == LeavesOne)
    {
        // Past what the run waits, and no longer.
        CHECK_EQ(std::system("sleep 20 &"), 0);
        return;
    }

    CheckEndedAndNamed(MCTest::CurrentTestName(), {MCTest::CurrentTestName()});
}

/// <summary>
/// A test that holds the output's lock as it hangs is ended at its time all the same: what ends it waited for the lock to
/// say so, as long as the test held it. What started the process says so instead, by the status it exits with, which one
/// that didn't start, or crashed, doesn't have.
/// </summary>
TEST_CASE("tests: a test holding its output's lock is ended at its time too")
{
    constexpr std::string_view Holds = "it holds its output's lock";

    if (MCTest::Option(FaultOption) == HoldsOutput)
    {
#ifdef _WIN32
        _lock_file(stdout);
#else
        flockfile(stdout);
#endif
        std::cout << Holds << std::endl;
        std::this_thread::sleep_for(FarPast);
#ifdef _WIN32
        _unlock_file(stdout);
#else
        funlockfile(stdout);
#endif
        return;
    }

    const auto [passed, output] =
        MCTest::StartPeer(MCTest::CurrentTestName(), {{std::string(FaultOption), std::string(HoldsOutput)}},
                          std::nullopt, ShortLife)
            .get();
    // (Its own last words waited for the lock.)
    const bool held = CHECK(output.contains(Holds)) && CHECK(!output.contains("  ended after its "));

    if (!CHECK(!passed) || !CHECK(output.contains("  (its process was ended by its own clock)\n")) || !held)
    {
        ShowRun(output);
    }
}

#ifndef _WIN32
/// <summary>
/// A run waits for a test's process no longer than the test's time and a little: one that left a process of its own
/// holding its output held the run as long as that one took. It names the test, the last its process said it was at: one
/// of those that share a process, whose run heard nothing of them until they had said a good deal or ended. (Started by
/// the shell, so not on Windows.)
/// </summary>
TEST_CASE_ISOLATED("tests: a run waits no longer than a test's time for what the test left running")
{
    const auto [passed, output] =
        MCTest::StartRun(NeverEndsTests, {{std::string(FaultOption), std::string(LeavesOne)}}, ShortLife).get();
    const bool named = CHECK(output.contains(std::format("  FAILED: {}\n", SharedNeverEnds)));

    if (!CHECK(!passed) || !named)
    {
        ShowRun(output);
    }
}
#endif

namespace
{
    /// <summary>In a run of the runner's asking (<see cref="SaysTime"/>), says the time the running test has; whether it is one.</summary>
    bool SaysTimeHere()
    {
        if (MCTest::Option(FaultOption) != SaysTime)
        {
            return false;
        }

        const std::optional<std::chrono::seconds> time = MCTest::TestTime();
        std::cout << TimeWords << (time.has_value() ? std::format("{}", time->count()) : std::string("no end")) << "\n";
        return true;
    }

    /// <summary>The time said in <paramref name="output"/> (<see cref="SaysTimeHere"/>); none for no end, or nothing said.</summary>
    std::optional<int32_t> TimeSaid(std::string_view output)
    {
        const size_t said = output.find(TimeWords);
        int32_t time = 0;

        if (said == std::string_view::npos)
        {
            return std::nullopt;
        }

        const std::string_view rest = output.substr(said + TimeWords.size());
        return std::from_chars(rest.data(), rest.data() + rest.size(), time).ec == std::errc() ? std::optional(time)
                                                                                               : std::nullopt;
    }
}

/// <summary>A run that isn't told how long its tests have gives each fifteen minutes, so one that never ends is ended.</summary>
TEST_CASE("tests: a test has fifteen minutes in a run that doesn't say")
{
    if (SaysTimeHere())
    {
        return;
    }

    constexpr int32_t FifteenMinutes = 900;
    const auto [passed, output] =
        MCTest::StartRun(MCTest::CurrentTestName(), {{std::string(FaultOption), std::string(SaysTime)}}, std::nullopt)
            .get();

    if (!CHECK(passed) || !CHECK_EQ(TimeSaid(output).value_or(0), FifteenMinutes))
    {
        ShowRun(output);
    }
}

/// <summary>
/// A process a test starts has no more time than the test has left, whatever it asks for: a test ended at its time left
/// its other players' games running, in its folder.
/// </summary>
TEST_CASE("tests: a test's peer has no more time than the test has left")
{
    if (SaysTimeHere())
    {
        return;
    }

    if (MCTest::Option(FaultOption) == AsksForLonger)
    {
        const auto [passed, output] =
            MCTest::StartPeer(MCTest::CurrentTestName(), {{std::string(FaultOption), std::string(SaysTime)}},
                              std::nullopt, std::chrono::hours(1))
                .get();
        CHECK(passed);
        std::cout << output;
        return;
    }

    const auto [passed, output] =
        MCTest::StartPeer(MCTest::CurrentTestName(), {{std::string(FaultOption), std::string(AsksForLonger)}},
                          std::nullopt, LongLife)
            .get();
    const std::optional<int32_t> time = TimeSaid(output);
    const bool within = CHECK(time.has_value()) && CHECK(*time >= 1) && CHECK(*time <= LongLife.count());

    if (!CHECK(passed) || !within)
    {
        ShowRun(output);
    }
}

/// <summary>
/// A process's end is heard as it ends, though one started at the same time runs on: that one held the other's output
/// too, so a run took its test to be running still.
/// </summary>
TEST_CASE("tests: a process that has ended isn't waited for as long as one started with it")
{
    if (SaysTimeHere())
    {
        return;
    }

    if (MCTest::Option(FaultOption) == WaitsForFile)
    {
        const std::filesystem::path file = MCFileSystem::FromUtf8(MCTest::Option(FileOption).value_or(""));

        while (!std::filesystem::exists(file))
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }

        return;
    }

    // Several, so that one's start meets the long one's on any machine.
    constexpr int32_t Quick = 8;
    const ScratchFolder folder("started-together");
    std::vector<std::future<MCTest::PeerResult>> quick;

    for (int32_t i = 0; i < Quick; ++i)
    {
        quick.push_back(
            MCTest::StartPeer(MCTest::CurrentTestName(), {{std::string(FaultOption), std::string(SaysTime)}}));
    }

    const std::string file = folder / "ended";
    std::future<MCTest::PeerResult> longOne =
        MCTest::StartPeer(MCTest::CurrentTestName(),
                          {{std::string(FaultOption), std::string(WaitsForFile)}, {std::string(FileOption), file}},
                          std::nullopt, LongLife);

    for (std::future<MCTest::PeerResult>& peer : quick)
    {
        CHECK(peer.get().first);
    }

    CHECK(longOne.wait_for(std::chrono::seconds(0)) == std::future_status::timeout);
    WriteFile(folder.Path() / "ended", Bytes("ended"));
    CHECK(longOne.get().first);
}

/// <summary>
/// A test whose process ends as if all were well before the test does (a call of exit in what it tests) fails: the run
/// took the process's word for it, then the last line of the guest whose output it had printed for its own.
/// </summary>
TEST_CASE_ISOLATED("tests: a test whose process ends before it does fails")
{
    if (SaysTimeHere())
    {
        return;
    }

    const std::optional<std::string_view> asked = MCTest::Option(FaultOption);

    if (asked == EndsAfterPeer)
    {
        std::cout << MCTest::StartPeer(MCTest::CurrentTestName(), {{std::string(FaultOption), std::string(SaysTime)}})
                         .get()
                         .second
                  << std::flush;
    }

    if (asked == EndsEarly || asked == EndsAfterPeer)
    {
        std::_Exit(EXIT_SUCCESS);
    }

    for (const std::string_view fault : {EndsEarly, EndsAfterPeer})
    {
        const MCTest::Scope scope(fault);
        const auto [passed, output] =
            MCTest::StartRun(MCTest::CurrentTestName(), {{std::string(FaultOption), std::string(fault)}}, LongLife)
                .get();
        const bool named = CHECK(output.contains(std::format("  FAILED: {}\n", MCTest::CurrentTestName()))) &&
                           CHECK_EQ(output.contains("1 of 1 tests passed, "), fault == EndsAfterPeer);

        if (!CHECK(!passed) || !named)
        {
            ShowRun(output);
        }
    }
}

/// <summary>
/// A test this machine can't run (no graphics chip, say) is skipped, not passed, and stays so where a release's run
/// fails the tests without the game's files (--missing-game fail).
/// </summary>
TEST_CASE("tests: a test this machine can't run is skipped, not passed, nor failed for the game's files")
{
    if (MCTest::Option(FaultOption) == CantRun)
    {
        MCTest::ReportSkip("the test's own reason");
        return;
    }

    const auto [passed, output] =
        MCTest::StartPeer(MCTest::CurrentTestName(),
                          {{std::string(FaultOption), std::string(CantRun)}, {"missing-game", "fail"}})
            .get();
    const bool counted = CHECK(output.contains("0 of 1 tests passed, 0 checks passed, 0 failed (")) &&
                         CHECK(output.contains(" ms), 1 skipped")) &&
                         CHECK(output.contains(std::format("  SKIPPED: {}", MCTest::CurrentTestName())));

    if (!CHECK(passed) || !counted)
    {
        ShowRun(output);
    }
}

namespace
{
    /// <summary>What the runner's own tests that are skipped have in their names, one of each kind.</summary>
    constexpr std::string_view SkippedTests = "is skipped, not passed, ";
    /// <summary>The runner's option for a file it says its skipped tests in, without its dashes.</summary>
    constexpr std::string_view SkipsToOption = "skips-to";
}

/// <summary>
/// A run says how many of its tests were skipped for want of the game's files and how many this machine can't run, last
/// and in the file it's given (a GitHub run's summary), which names them: on a machine without the game a graphics
/// chip's tests going too was a number a little higher among hundreds.
/// </summary>
TEST_CASE("tests: a run says how many of its tests were skipped, for want of the game or by the machine")
{
    // A run told to fail the tests without the game's files hands that to its peers: the machine's alone is skipped.
    const bool gameNeeded = MCTest::Option("missing-game").has_value();
    const std::string counts = std::format("{} without the game's files, 1 this machine can't run", gameNeeded ? 0 : 1);
    const int32_t skipped = gameNeeded ? 1 : 2;
    const ScratchFolder folder("skips-to");
    const std::string file = folder / "summary.md";
    WriteFile(folder.Path() / "summary.md", Bytes("before\n"));
    const auto [passed, output] =
        MCTest::StartRun(SkippedTests,
                         {{std::string(FaultOption), std::string(CantRun)}, {std::string(SkipsToOption), file}},
                         LongLife)
            .get();
    const bool counted = CHECK(output.contains(std::format(" ms), {} skipped ({})\n", skipped, counts)));
    std::ifstream in(folder.Path() / "summary.md");
    const std::string said((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    const std::string machines = "<details><summary>This machine can't run</summary>\n\n```\n"
                                 "tests: a test this machine can't run is skipped, not passed, nor failed for the "
                                 "game's files\n```\n</details>\n\n";
    const std::string games = "<details><summary>Without the game's files</summary>\n\n```\n"
                              "tests: a test without the game's files is skipped, not passed, and a name no test has "
                              "fails\n```\n</details>\n\n";
    CHECK_EQ(said, std::format("before\n### {} of 2 tests skipped\n\n{}\n\n{}{}", skipped, counts, machines,
                               gameNeeded ? std::string() : games));

    if (!CHECK_EQ(passed, !gameNeeded) || !counted)
    {
        ShowRun(output);
    }
}

namespace
{
    /// <summary>
    /// The output, failing an assert the first time a test's line says it passed: past that test, before the next.
    /// </summary>
    class MCFailsOncePassed : public std::streambuf
    {
    public:
        explicit MCFailsOncePassed(std::streambuf& to) : _To(to) {}

    protected:
        std::streamsize xsputn(const char* text, std::streamsize size) override
        {
            if (std::string_view(text, static_cast<size_t>(size)).starts_with("[   OK ]") &&
                !std::exchange(_Failed, true))
            {
                Assert(false, 0, "a fault between two tests");
            }

            return _To.sputn(text, size);
        }

        int_type overflow(int_type letter) override
        {
            return traits_type::eq_int_type(letter, traits_type::eof()) ? traits_type::not_eof(letter)
                                                                        : _To.sputc(traits_type::to_char_type(letter));
        }

        int sync() override { return _To.pubsync(); }

    private:
        std::streambuf& _To;
        bool _Failed = false;
    };
}

/// <summary>
/// An assert between two tests, or between the last and the run's end (a thread a test left running), fails the run,
/// which counted the check as failed and still passed.
/// </summary>
TEST_CASE("tests: an assert between two tests fails the run")
{
    if (MCTest::Option(FaultOption) == FailsBetween)
    {
        // The output's from here to the run's end.
        static MCFailsOncePassed output(*std::cout.rdbuf());
        MCTest::AtEnd([own = std::cout.rdbuf(&output)] { std::cout.rdbuf(own); });
        return;
    }

    const auto [passed, output] =
        MCTest::StartPeer(MCTest::CurrentTestName(), {{std::string(FaultOption), std::string(FailsBetween)}}).get();
    const bool counted = CHECK(output.contains("1 of 1 tests passed, 0 checks passed, 1 failed ("));

    if (!CHECK(!passed) || !counted)
    {
        ShowRun(output);
    }
}

/// <summary>
/// An assert after a run's last test (in the steps that end it: the menus stopped, the HD readers, the settings' last
/// save) fails the run, which counted only its tests.
/// </summary>
TEST_CASE("tests: an assert after the last test fails the run")
{
    if (MCTest::Option(FaultOption) == FailsAtEnd)
    {
        MCTest::AtEnd([] { Assert(false, 0, "the end's own fault"); });
        return;
    }

    const auto [passed, output] =
        MCTest::StartPeer(MCTest::CurrentTestName(), {{std::string(FaultOption), std::string(FailsAtEnd)}}).get();
    const bool named = CHECK(output.contains("  FAILED: the run's end\n"));

    if (!CHECK(!passed) || !named)
    {
        ShowRun(output);
    }
}

/// <summary>The same in the process the tests sharing one run in beside the workers: the run they're of fails too, naming it.</summary>
TEST_CASE_ISOLATED("tests: an assert after the last test fails the run beside whose workers it was")
{
    // (With the one above, whose fault it is, this one is the isolated test that has a run start workers.)
    if (MCTest::Option(FaultOption) == FailsAtEnd)
    {
        return;
    }

    const auto [passed, output] = MCTest::StartRun("tests: an assert after the last test fails the run",
                                                   {{std::string(FaultOption), std::string(FailsAtEnd)}}, LongLife)
                                      .get();
    const bool named = CHECK(output.contains("  FAILED: the other 1 tests' process, which failed after them\n"));

    if (!CHECK(!passed) || !named)
    {
        ShowRun(output);
    }
}

/// <summary>
/// Saves are the player's files: deleting one removes it wherever it is, the install's save folder included (the
/// retail game ships saves there), and the user folder's copy with it. Other files of the install stay.
/// </summary>
TEST_CASE("file: deleting a save removes the install's copy too")
{
    ScratchFolder folder("delete-save");
    std::filesystem::create_directories(folder.Path() / "install/data/savegame");
    std::filesystem::create_directories(folder.Path() / "user/data/savegame");
    WriteFile(folder.Path() / "install/data/savegame/shipped.sav", Bytes("install"));
    WriteFile(folder.Path() / "install/data/savegame/both.sav", Bytes("install"));
    WriteFile(folder.Path() / "user/data/savegame/both.sav", Bytes("user"));
    WriteFile(folder.Path() / "install/data/savegame/other.sav", Bytes("install"));

    MCTestContextScope scope;
    scope.Context().SetFiles(std::make_unique<MCDiskFileSource>());
    MCFileSystem::SetGameRoot(folder.Path() / "install");
    MCFileSystem::SetUserRoot(folder.Path() / "user");

    // The listing tells which folders have each save.
    const std::vector<MCFoundFile> listed = MCFileSystem::FindFileSources("data\\savegame\\*.sav");
    REQUIRE_EQ(listed.size(), size_t{3});

    const auto sources = [&](std::string_view name)
    {
        const auto file =
            std::ranges::find_if(listed, [&](const MCFoundFile& f) { return MCPort::StrICmp(f.Name, name) == 0; });
        return file == listed.end() ? std::pair(false, false) : std::pair(file->InUserFolder, file->InGameFolder);
    };

    CHECK(sources("shipped.sav") == std::pair(false, true));
    CHECK(sources("both.sav") == std::pair(true, true));
    CHECK(sources("other.sav") == std::pair(false, true));

    // The plain delete leaves the install alone.
    CHECK(!MCFileSystem::RemoveFile("data\\savegame\\shipped.sav"));
    CHECK(MCFileSystem::Exists("data\\savegame\\shipped.sav"));

    CHECK(MCFileSystem::RemoveSave("DATA\\SAVEGAME\\SHIPPED.SAV"));
    CHECK(!std::filesystem::exists(folder.Path() / "install/data/savegame/shipped.sav"));
    CHECK(MCFileSystem::RemoveSave("data\\savegame\\both.sav"));
    CHECK(!std::filesystem::exists(folder.Path() / "install/data/savegame/both.sav"));
    CHECK(!std::filesystem::exists(folder.Path() / "user/data/savegame/both.sav"));
    CHECK(MCFileSystem::RemoveSave("data\\savegame\\missing.sav"));

    const std::vector<std::string> left = MCFileSystem::FindFiles("data\\savegame\\*.sav");
    REQUIRE_EQ(left.size(), size_t{1});
    CHECK_EQ(left[0], std::string("other.sav"));
}

#ifndef _WIN32
/// <summary>
/// The registry's file there but not to be read (held by another program, its permissions) isn't taken for none: what
/// this run sets is its own, and the file stays as it is. Read again as it's next asked for, it's all there under what
/// the run set, which is saved with it. Red before: written over with the run's values alone; then never read again.
/// </summary>
TEST_CASE("file: a registry that's there but can't be read is never written over")
{
    constexpr std::string_view Key = "Software\\Fasa Interactive\\MechCommander Expansion";
    constexpr std::string_view NameValue = "Player Name";
    constexpr std::string_view StoredName = "software\\fasa interactive\\mechcommander expansion|player name";
    // The run's own value stands over the file's of the same name.
    const std::string Kept = std::format("b|campaign=2\n{}=Firestorm\n", StoredName);
    ScratchFolder folder("registry-unread");
    const std::filesystem::path file = folder.Path() / "user/registry.cfg";
    std::filesystem::create_directories(file.parent_path());
    std::ofstream(file) << Kept;
    MCTestContextScope scope;
    scope.Context().SetFiles(std::make_unique<MCDiskFileSource>());
    MCFileSystem::SetGameRoot(folder.Path() / "install");
    MCFileSystem::SetUserRoot(folder.Path() / "user");
    std::filesystem::permissions(file, std::filesystem::perms::none);
    CHECK(!MCRegistry::Read(Key, NameValue).has_value());
    MCRegistry::Write(Key, NameValue, "Hammer");
    CHECK(MCRegistry::Read(Key, NameValue) == std::optional<std::string>("Hammer"));
    MCRegistry::WaitForSaves();
    std::filesystem::permissions(file, std::filesystem::perms::owner_all);
    const auto text = [&file]
    {
        std::ifstream in(file);
        return std::string(std::istreambuf_iterator<char>(in), {});
    };

    CHECK_EQ(text(), Kept);

    // Let go of: its values are read, the run's own over them, and all are kept from then on.
    CHECK(MCRegistry::Read("b", "Campaign") == std::optional<std::string>("2"));
    CHECK(MCRegistry::Read(Key, NameValue) == std::optional<std::string>("Hammer"));
    MCRegistry::WaitForSaves();
    CHECK_EQ(text(), std::format("b|campaign=2\n{}=Hammer\n", StoredName));
}
#endif

/// <summary>
/// The registry's values (registry.cfg) read back as soon as they're written, the file saved behind on a thread of its
/// own, so the writer (a menu's button) waits for no disk; a value as stored already isn't saved again, and each user
/// folder reads its own file. Each save is a new file put in the old one's place, so one cut short (a power cut) leaves
/// the old values whole (red before: the file emptied, then written).
/// </summary>
TEST_CASE("file: the registry's values read back at once and are saved behind the writer")
{
    constexpr std::string_view Key = "Software\\Fasa Interactive\\MechCommander Expansion";
    constexpr std::string_view NameValue = "Player Name";
    constexpr std::string_view Name = "Firestorm";
    constexpr std::string_view Renamed = "Hammer";
    constexpr std::string_view Version = "MCX v1.8 1234.";
    ScratchFolder folder("registry");
    const std::filesystem::path file = folder.Path() / "user/registry.cfg";
    // Read as text, as the store writes it (Windows' line ends read back as \n).
    const auto text = [&file]
    {
        std::ifstream in(file);
        return std::string(std::istreambuf_iterator<char>(in), {});
    };

    // The file's lines, by key and value name lower-cased, in order.
    const auto stored = [](std::string_view name, std::string_view version)
    {
        return std::format("software\\fasa interactive\\mechcommander expansion|player name={}\n"
                           "software\\fasa interactive\\mechcommander expansion|version={}\n",
                           name, version);
    };

    MCTestContextScope scope;
    scope.Context().SetFiles(std::make_unique<MCDiskFileSource>());
    MCFileSystem::SetGameRoot(folder.Path() / "install");
    MCFileSystem::SetUserRoot(folder.Path() / "user");
    CHECK(!MCRegistry::Read(Key, NameValue).has_value());

    // Held as a slow disk holds it: the values read back, the file not there yet.
    {
        const MCRegistry::MCSavesHeld held;
        MCRegistry::Write(Key, NameValue, Name);
        MCRegistry::Write(Key, "Version", Version);
        CHECK(MCRegistry::Read(Key, "PLAYER NAME") == std::optional<std::string>(Name));
        CHECK(MCRegistry::Read(Key, "Version") == std::optional<std::string>(Version));
        CHECK(!std::filesystem::exists(file));
    }

    MCRegistry::WaitForSaves();
    CHECK_EQ(text(), stored(Name, Version));

    // The file as it was, by another name: a save leaves it alone, as the new one is another file.
    const std::filesystem::path before = folder.Path() / "before.cfg";
    std::filesystem::create_hard_link(file, before);
    MCRegistry::Write(Key, NameValue, Renamed);
    MCRegistry::WaitForSaves();
    CHECK_EQ(text(), stored(Renamed, Version));
    {
        std::ifstream in(before);
        CHECK_EQ(std::string(std::istreambuf_iterator<char>(in), {}), stored(Name, Version));
    }

    CHECK_EQ(std::ranges::distance(std::filesystem::directory_iterator(file.parent_path())), 1);
    MCRegistry::Write(Key, NameValue, Name);
    MCRegistry::WaitForSaves();

    // Another user folder reads its own file, and the first's values come back with it.
    MCFileSystem::SetUserRoot(folder.Path() / "other");
    CHECK(!MCRegistry::Read(Key, NameValue).has_value());
    MCFileSystem::SetUserRoot(folder.Path() / "user");
    CHECK(MCRegistry::Read(Key, NameValue) == std::optional<std::string>(Name));

    // A value as stored isn't saved again (the file gone stays gone); a new one is.
    std::filesystem::remove(file);
    MCRegistry::Write(Key, NameValue, Name);
    MCRegistry::WaitForSaves();
    CHECK(!std::filesystem::exists(file));
    MCRegistry::Write(Key, NameValue, Renamed);
    MCRegistry::WaitForSaves();
    CHECK_EQ(text(), stored(Renamed, Version));
}

/// <summary>
/// A relative game path stays inside its root (issue #25): ".." at the root goes nowhere, as at a drive's root, and a
/// part naming a drive is skipped, so a name from a save, a mission or the network can't reach other files. ".." below
/// the root still climbs.
/// </summary>
TEST_CASE("file: a relative path never leaves the user or game folder")
{
    ScratchFolder folder("contain");
    std::filesystem::create_directories(folder.Path() / "install/data");
    WriteFile(folder.Path() / "install/data/shared.cfg", Bytes("install"));
    WriteFile(folder.Path() / "secret.txt", Bytes("outside"));

    MCTestContextScope scope;
    scope.Context().SetFiles(std::make_unique<MCDiskFileSource>());
    MCFileSystem::SetGameRoot(folder.Path() / "install");
    MCFileSystem::SetUserRoot(folder.Path() / "user");

    CHECK(MCFileSystem::ResolveWrite("..\\..\\evil.txt") == MCFileSystem::ResolveWrite("evil.txt"));
    CHECK(MCFileSystem::ResolveWrite("data\\..\\..\\evil.txt") == MCFileSystem::ResolveWrite("evil.txt"));
    CHECK(MCFileSystem::ResolveWrite("data\\..\\evil.txt") == MCFileSystem::ResolveWrite("evil.txt"));
    CHECK(MCFileSystem::ResolveWrite("data/C:/Windows/evil.txt") ==
          MCFileSystem::ResolveWrite("data\\Windows\\evil.txt"));
    CHECK(!MCFileSystem::Exists("..\\secret.txt"));
    CHECK(MCFileSystem::Exists("data\\..\\data\\shared.cfg"));

    // A name from another machine is checked before anything opens it: relative, no "..", drive or stream.
    CHECK(MCFileSystem::IsContainedPath("data\\savegame\\duel.mpk"));
    CHECK(MCFileSystem::IsContainedPath("duel.mpk"));
    CHECK(MCFileSystem::IsContainedPath("data/..duel../x.mpk"));
    CHECK(!MCFileSystem::IsContainedPath(""));
    CHECK(!MCFileSystem::IsContainedPath("..\\duel.mpk"));
    CHECK(!MCFileSystem::IsContainedPath("data\\..\\..\\duel.mpk"));
    CHECK(!MCFileSystem::IsContainedPath("data/../duel.mpk"));
    CHECK(!MCFileSystem::IsContainedPath("C:\\Windows\\win.ini"));
    CHECK(!MCFileSystem::IsContainedPath("data\\C:duel.mpk"));
    CHECK(!MCFileSystem::IsContainedPath("\\\\server\\share\\duel.mpk"));
    CHECK(!MCFileSystem::IsContainedPath("/etc/passwd"));
    CHECK(!MCFileSystem::IsContainedPath("duel.mpk:stream"));

    // A write that tries to climb out of the user folder lands inside it; the install and the folder above stay.
    REQUIRE(MCFileSystem::CopyFile("data\\shared.cfg", "..\\..\\secret.txt"));
    CHECK(ReadFile(folder.Path() / "secret.txt") == Bytes("outside"));
    CHECK(ReadFile(folder.Path() / "user/secret.txt") == Bytes("install"));
}

/// <summary>
/// Folders list in name order (MCFileSystem::NameLess: ASCII letters upper-cased, then the bytes; NTFS's order, '_'
/// after the letters), and FastFiles are searched in that order however they were opened: of archives holding one
/// name, the first by name gives it, on every system. A loose file still comes first.
/// </summary>
TEST_CASE("fastfile: archives are searched in name order, whatever order they're listed or opened in")
{
    CHECK(MCFileSystem::NameLess("A.FST", "a2.fst"));
    CHECK(MCFileSystem::NameLess("b.fst", "_z.fst"));
    CHECK(MCFileSystem::NameLess("A.FST", "a.fst"));
    CHECK(!MCFileSystem::NameLess("a.fst", "A.FST"));
    CHECK(!MCFileSystem::NameLess("A.FST", "A.FST"));
    CHECK(MCFileSystem::NameLess("z.fst", "\xC3\xA9.fst"));

    ScratchFolder folder("fastfile-order");
    const std::vector<std::string> sorted = {"A.FST", "a2.fst", "b.fst", "_z.fst"};
    constexpr std::string_view SharedName = "data\\same.txt";

    for (const std::string& name : sorted | std::views::reverse)
    {
        WriteFile(folder.Path() / name, BuildFastFile({{std::string(SharedName), Bytes(name), false}}));
    }

    MCTestContextScope scope;
    scope.Context().SetFiles(std::make_unique<MCDiskFileSource>());
    MCFileSystem::SetGameRoot(folder.Path());
    CHECK(MCFileSystem::FindFiles("*.fst") == sorted);

    for (const bool backwards : {false, true})
    {
        MCTest::Scope opened(backwards ? "opened backwards" : "opened in name order");
        MCFastFileSet& fastFiles = scope.Context().SetFastFiles(std::make_unique<MCFastFileSet>());
        std::vector<std::string> order = sorted;

        if (backwards)
        {
            std::ranges::reverse(order);
        }

        for (const std::string& name : order)
        {
            REQUIRE(fastFiles.Open(folder / name).has_value());
        }

        CHECK(fastFiles.Read(SharedName) == std::optional(Bytes("A.FST")));
    }

    std::filesystem::create_directories(folder.Path() / "data");
    WriteFile(folder.Path() / "data" / "same.txt", Bytes("loose"));
    MCFile file;
    REQUIRE_EQ(file.Open(SharedName), NO_ERR);
    std::vector<uint8_t> read(file.GetLength());
    file.Read(read);
    CHECK(read == Bytes("loose"));
}

namespace
{
    /// <summary>The game path of archive <paramref name="archive"/>'s own file (<see cref="WriteArchives"/>).</summary>
    std::string ArchiveFileName(size_t archive)
    {
        return std::format("data\\file{:03}.txt", archive);
    }

    /// <summary>
    /// <paramref name="count"/> archives in <paramref name="folder"/>, a000.fst on, each holding one file of its own
    /// (<see cref="ArchiveFileName"/>) whose bytes are its archive's name; their names.
    /// </summary>
    std::vector<std::string> WriteArchives(const std::filesystem::path& folder, size_t count)
    {
        std::vector<std::string> names;

        for (size_t archive = 0; archive < count; ++archive)
        {
            const std::string name = std::format("a{:03}.fst", archive);
            WriteFile(folder / name, BuildFastFile({{ArchiveFileName(archive), Bytes(name), false}}));
            names.push_back(name);
        }

        return names;
    }

    /// <summary>How many of <paramref name="set"/>'s archives have their files open.</summary>
    size_t ArchivesOpen(const MCFastFileSet& set)
    {
        return static_cast<size_t>(
            std::ranges::count_if(set.Files(), [](const auto& archive) { return archive->IsOpen(); }));
    }

    /// <summary>
    /// Opens <paramref name="names"/> in <paramref name="folder"/> into <paramref name="set"/> and reads every archive's
    /// own file twice over, each its archive's name, no more than <paramref name="mostOpen"/> archives' files open
    /// between.
    /// </summary>
    void OpenAndReadAll(MCFastFileSet& set, const std::filesystem::path& folder, const std::vector<std::string>& names,
                        size_t mostOpen)
    {
        for (const std::string& name : names)
        {
            REQUIRE(set.OpenAt(folder / name).has_value());
            CHECK(ArchivesOpen(set) <= mostOpen);
        }

        for (int32_t pass = 0; pass < 2; ++pass)
        {
            for (size_t archive = 0; archive < names.size(); ++archive)
            {
                CHECK(set.Read(ArchiveFileName(archive)) == std::optional(Bytes(names[archive])));
                CHECK(ArchivesOpen(set) <= mostOpen);
            }
        }
    }
}

/// <summary>
/// Port-only: a set keeps every archive's directory, and the files of the archives last opened or read open, at most
/// its most (a fan campaign has an archive a mission, Prometheus 256), reading every archive, those it closed opening
/// again; a fan campaign's reader keeps none open. By default, with the files this process may hold (a terminal's, or
/// Windows' none), it keeps every one open.
/// </summary>
TEST_CASE("fastfile: a set keeps at most its most archives' files open, and reads from every archive")
{
    ScratchFolder folder("fastfile-open");
    constexpr size_t Archives = 40;
    constexpr size_t FewOpen = 4;
    const std::vector<std::string> names = WriteArchives(folder.Path(), Archives);

    for (const size_t most : {FewOpen, size_t{0}})
    {
        MCTest::Scope scope(std::format("at most {} open", most));
        MCFastFileSet set(most);
        OpenAndReadAll(set, folder.Path(), names, most);
        CHECK(!set.Read("data\\missing.txt").has_value());
    }

    MCTest::Scope scope("by default");
    REQUIRE(MCFastFileSet::MostOpenByDefault() >= Archives);
    MCFastFileSet set;
    OpenAndReadAll(set, folder.Path(), names, Archives);
    CHECK_EQ(ArchivesOpen(set), Archives);
}

/// <summary>
/// Port-only: an archive made again on a file another archive read, unchanged since, shares that one's directory and
/// opens its file only at its first read; the file written again, its directory is read again.
/// </summary>
TEST_CASE("fastfile: an archive made again on its unchanged file shares the first's directory, a changed one's is read")
{
    ScratchFolder folder("fastfile-shared");
    const std::filesystem::path path = folder.Path() / "shared.fst";
    const std::vector<uint8_t> old = Bytes("old");
    WriteFile(path, BuildFastFile({{"data\\old.txt", old, false}}));

    auto first = MCFastFile::CreateAt(path, "shared.fst");
    auto second = MCFastFile::CreateAt(path, "shared.fst");
    REQUIRE(first.has_value());
    REQUIRE(second.has_value());
    CHECK_EQ((*first)->GetEntries().data(), (*second)->GetEntries().data());
    CHECK(!(*second)->IsOpen());
    std::vector<uint8_t> data(old.size());
    CHECK_EQ((*second)->ReadEntry(0, data), static_cast<int32_t>(old.size()));
    CHECK(data == old);

    // Written again (another size), and a second later, as an update would leave it (the files closed first: Windows
    // writes no file open).
    (*first)->Release();
    (*second)->Release();
    const std::filesystem::file_time_type written = std::filesystem::last_write_time(path);
    WriteFile(path,
              BuildFastFile({{"data\\new.txt", Bytes("newer"), false}, {"data\\more.txt", Bytes("more"), false}}));
    std::filesystem::last_write_time(path, written + std::chrono::seconds(1));

    auto third = MCFastFile::CreateAt(path, "shared.fst");
    REQUIRE(third.has_value());
    CHECK((*third)->GetEntries().data() != (*first)->GetEntries().data());
    CHECK_EQ((*third)->GetNumFiles(), 2);
    CHECK((*third)->Find("data\\new.txt").has_value());
    CHECK(!(*third)->Find("data\\old.txt").has_value());
}

/// <summary>
/// Port-only: the files a process may hold open are shared half to the game's other files, the HD art a quarter at most
/// (never past its 128), the archive sets the rest: at a Finder app's 256, 64 and 64; raised to the Mac's 10,240, 128 and
/// 4,992; with no limit (Windows), 128 and every one.
/// </summary>
TEST_CASE("fastfile: the files a process may hold open are shared with the HD art and the game's other files")
{
    constexpr uint64_t FinderFiles = 256;
    constexpr uint64_t RaisedFiles = 10240;
    constexpr size_t FinderShare = 64;
    constexpr size_t RaisedArchives = 4992;
    const MCFastFile::OpenFileShares finder = MCFastFile::OpenFileSharesOf(FinderFiles);
    CHECK_EQ(finder.HdArt, FinderShare);
    CHECK_EQ(finder.Archives, FinderShare);
    const MCFastFile::OpenFileShares raised = MCFastFile::OpenFileSharesOf(RaisedFiles);
    CHECK_EQ(raised.HdArt, MCFastFile::HdArtMostOpen);
    CHECK_EQ(raised.Archives, RaisedArchives);
    const MCFastFile::OpenFileShares none = MCFastFile::OpenFileSharesOf(std::nullopt);
    CHECK_EQ(none.HdArt, MCFastFile::HdArtMostOpen);
    CHECK_EQ(none.Archives, std::numeric_limits<size_t>::max());
}

#if !defined(_WIN32)
/// <summary>
/// Port-only: a Mac app the Finder starts may hold 256 files open (launchd's maxfiles), and 0.9's seven fan campaign
/// packages hold 749 archives, which every package's reader opened at once. At 256, sets as the game's (closing past
/// their share, MCFastFile::OpenFileSharesOf) and as readers' open and read every archive, two at once too (the saves' look and
/// SOLO MISSIONS' readers of one package); the limit raised as the game raises it at start, the game's keeps every one
/// open. Mac only (MCProcessLimit).
/// </summary>
TEST_CASE_ISOLATED("fastfile: sets of 300 archives read every one at a Finder app's 256 open files, and keep them open "
                   "once the limit is raised")
{
    ScratchFolder folder("fastfile-limit");
    constexpr size_t Archives = 300;
    constexpr rlim_t FinderFiles = 256;
    const std::vector<std::string> names = WriteArchives(folder.Path(), Archives);

    const MCProcessLimit limit(RLIMIT_NOFILE, FinderFiles);
    REQUIRE(limit.Set());
    const size_t mostByDefault = MCFastFileSet::MostOpenByDefault();
    CHECK_EQ(mostByDefault, MCFastFile::OpenFileSharesOf(FinderFiles).Archives);

    for (const size_t most : {mostByDefault, size_t{0}})
    {
        MCTest::Scope scope(std::format("at most {} open", most));
        MCFastFileSet set(most);
        MCFastFileSet another(most);
        OpenAndReadAll(set, folder.Path(), names, most);
        OpenAndReadAll(another, folder.Path(), names, most);
    }

    const std::optional<uint64_t> raised = MCFileSystem::RaiseOpenFileLimit();
    REQUIRE(raised.has_value());
    CHECK(*raised > FinderFiles);
    CHECK(MCFileSystem::OpenFileLimit() == raised);
    MCFastFileSet set;
    OpenAndReadAll(set, folder.Path(), names, Archives);
    CHECK_EQ(ArchivesOpen(set), Archives);
}
#endif

/// <summary>
/// Game paths are UTF-8, so names outside the ANSI code page (Windows') resolve, list and open, in an install whose
/// own folder has such a name too. A missing CD movie path once listed a drive's root holding one and threw.
/// </summary>
TEST_CASE("file: names outside the ANSI code page resolve, list and open")
{
    ScratchFolder folder("unicode-names");
    const std::filesystem::path install = folder.Path() / u8"游戏 install";
    std::filesystem::create_directories(install / "data");
    WriteFile(install / "data/plain.smk", Bytes("plain"));
    WriteFile(install / u8"中文.txt", Bytes("root"));
    WriteFile(install / u8"data/中文.smk", Bytes("data"));

    MCTestContextScope scope;
    scope.Context().SetFiles(std::make_unique<MCDiskFileSource>());
    MCFileSystem::SetGameRoot(install);

    // A part that isn't there as spelled lists its folder for a match in another case.
    CHECK(!MCFileSystem::Exists("movies\\logos1.smk"));
    CHECK(MCFileSystem::Exists("DATA\\PLAIN.SMK"));
    CHECK(MCFileSystem::Exists("DATA\\中文.SMK"));

    const std::vector<std::string> listed = MCFileSystem::FindFiles("data\\*.smk");
    CHECK(std::ranges::contains(listed, std::string("plain.smk")));
    CHECK(std::ranges::contains(listed, std::string("中文.smk")));

    MCFile file;
    REQUIRE_EQ(file.Open("data\\中文.smk"), NO_ERR);
    std::vector<uint8_t> read(file.GetLength());
    file.Read(read);
    CHECK(read == Bytes("data"));
}

/// <summary>
/// Port-only: a path that isn't UTF-8 (a mission a 1998-style map names in Windows-1252, a name from another machine) is
/// read as Windows-1252 where it isn't, so it is only a file that's there or not: Windows' library throws on such bytes.
/// </summary>
TEST_CASE("file: a name that isn't UTF-8 is read as Windows-1252, and one that is as it stands")
{
    const auto read = [](std::string_view text) { return MCFileSystem::ToUtf8(MCFileSystem::FromUtf8(text)); };

    // UTF-8 as it stands, to its last code point.
    for (const std::string_view whole : {"plain.mpk", "\xC3\x96land.mpk", "\xE4\xB8\xAD.mpk", "\xF0\xA0\xAE\xB7.mpk",
                                         "\xF0\x9F\x8E\xAE.mpk", "\xF4\x8F\xBF\xBF.mpk"})
    {
        CHECK_EQ(read(whole), std::string(whole));
    }

    CHECK_EQ(read("\xD6land.mpk"), std::string("\xC3\x96land.mpk"));
    CHECK_EQ(read("caf\xE9"), std::string("caf\xC3\xA9"));
    // A player's folder in UTF-8, the map's name in it not.
    CHECK_EQ(read("J\xC3\xBCrgen/\xD6land \x96 2.mpk"), std::string("J\xC3\xBCrgen/\xC3\x96land \xE2\x80\x93 2.mpk"));
    // Shaped as UTF-8's but no character's: half a surrogate pair, a slash spelled long, past the last code point.
    CHECK_EQ(read("\xED\xA0\x80"), std::string("\xC3\xAD\xC2\xA0\xE2\x82\xAC"));
    CHECK_EQ(read("\xC0\xAF"), std::string("\xC3\x80\xC2\xAF"));
    CHECK_EQ(read("\xF4\x90\x80\x80"), std::string("\xC3\xB4\xC2\x90\xE2\x82\xAC\xE2\x82\xAC"));

    ScratchFolder folder("windows-1252-names");
    std::filesystem::create_directories(folder.Path() / "data");
    WriteFile(folder.Path() / u8"data/\u00D6land.mpk", Bytes("map"));
    WriteFile(folder.Path() / u8"data/\u00D6RTE.fit", Bytes("mission"));
    MCTestContextScope scope;
    scope.Context().SetFiles(std::make_unique<MCDiskFileSource>());
    MCFileSystem::SetGameRoot(folder.Path());
    CHECK(MCFileSystem::Exists("data\\\xD6land.mpk"));
    // In another case (on a volume that minds it).
    CHECK(MCFileSystem::Exists("data\\\xD6rte.fit"));
    MCFile file;
    CHECK_EQ(file.Open("data\\missions\\\xE9.fit"), FILE_NOT_FOUND);
}

/// <summary>
/// The packet file format: a magic (or checksum) word, the offset of the first packet (so the packet count is
/// offset / 4 - 2), a table of offsets whose top 3 bits are the storage, then the packets; an LZ packet starts with
/// its unpacked size. A packet never written reads as an empty NUL packet.
/// </summary>
TEST_CASE("packet file: written packets read back raw and packed")
{
    ScratchFolder folder("packet");
    const std::vector<uint8_t> repetitive = Repetitive(3000);
    const std::vector<uint8_t> noise = Noise(500, 77);
    const std::vector<uint8_t> small = Bytes("abc");
    {
        MCPacketFile out;
        REQUIRE_EQ(out.Create(folder / "test.pak"), NO_ERR);
        out.Reserve(4);
        CHECK_EQ(out.WritePacket(0, noise, MCPacketStorage::Nul), 500);
        CHECK(out.GetStorageType() == MCPacketStorage::Raw);
        out.WritePacket(1, repetitive, MCPacketStorage::Nul);
        CHECK(out.GetStorageType() == MCPacketStorage::Lzd);
        out.WritePacket(2, small, MCPacketStorage::Lzd);
        CHECK(out.GetStorageType() == MCPacketStorage::Lzd);
        CHECK_EQ(out.WritePacket(4, small, MCPacketStorage::Raw), 0);
    }

    const std::vector<uint8_t> raw = ReadFile(folder.Path() / "test.pak");
    REQUIRE(raw.size() > 24);
    CHECK_EQ(Get32(raw, 0), MCPacketFile::PacketFileMagic);
    CHECK_EQ(Get32(raw, 4), 4 * 4 + 8);
    // Packet 0 is stored raw right after the table; packet 1 is LZD (storage 2 in the top bits).
    CHECK_EQ(static_cast<uint32_t>(Get32(raw, 8)), 24u);
    CHECK_EQ(static_cast<uint32_t>(Get32(raw, 12)) >> 29, 2u);
    CHECK_EQ(static_cast<uint32_t>(Get32(raw, 12)) & 0x1fffffff, 524u);
    CHECK_EQ(Get32(raw, 524), 3000);

    MCPacketFile pak;
    REQUIRE_EQ(pak.Open(folder / "test.pak"), NO_ERR);
    REQUIRE_EQ(pak.GetNumPackets(), 4);

    REQUIRE_EQ(pak.SeekPacket(0), NO_ERR);
    CHECK(pak.GetStorageType() == MCPacketStorage::Raw);
    CHECK_EQ(pak.GetPacketSize(), 500);
    std::vector<uint8_t> buffer(500);
    CHECK_EQ(pak.ReadPacket(0, buffer), 500);
    CHECK(buffer == noise);

    REQUIRE_EQ(pak.SeekPacket(1), NO_ERR);
    CHECK(pak.GetStorageType() == MCPacketStorage::Lzd);
    CHECK_EQ(pak.GetPacketSize(), 3000);
    CHECK(pak.GetPackedPacketSize() < 3000);
    buffer.assign(3000, 0);
    CHECK_EQ(pak.ReadPacket(1, buffer), 3000);
    CHECK(buffer == repetitive);

    buffer.assign(3, 0);
    CHECK_EQ(pak.ReadPacket(2, buffer), 3);
    CHECK(buffer == small);

    REQUIRE_EQ(pak.SeekPacket(3), NO_ERR);
    CHECK(pak.GetStorageType() == MCPacketStorage::Nul);
    CHECK_EQ(pak.GetPacketSize(), 0);
    CHECK_EQ(pak.ReadPacket(3, buffer), 0);
    CHECK(pak.SeekPacket(-1) != NO_ERR);
}

/// <summary>A checksummed packet file holds the sum of every byte after the first word, and fails to open when one changes.</summary>
TEST_CASE("packet file: a checksum guards the contents")
{
    ScratchFolder folder("checksum");
    {
        MCPacketFile out;
        REQUIRE_EQ(out.Create(folder / "sum.pak"), NO_ERR);
        out.Reserve(2, true);
        out.WritePacket(0, Bytes("hello"), MCPacketStorage::Raw);
        out.WritePacket(1, Bytes("world!"), MCPacketStorage::Raw);
    }

    std::vector<uint8_t> raw = ReadFile(folder.Path() / "sum.pak");
    REQUIRE_EQ(raw.size(), 8u + 2 * 4 + 11);
    CHECK_EQ(Get32(raw, 0), std::accumulate(raw.begin() + 4, raw.end(), 0));

    {
        MCPacketFile pak;
        REQUIRE_EQ(pak.Open(folder / "sum.pak"), NO_ERR);
        CHECK_EQ(pak.GetNumPackets(), 2);
        std::vector<uint8_t> buffer(6);
        REQUIRE_EQ(pak.SeekPacket(1), NO_ERR);
        CHECK_EQ(pak.ReadPacket(-1, buffer), 6);
        CHECK(buffer == Bytes("world!"));
    }

    raw.back() ^= 1;
    WriteFile(folder.Path() / "sum.pak", raw);
    MCPacketFile bad;
    CHECK_EQ(bad.Open(folder / "sum.pak"), static_cast<int32_t>(0xBADF0004));
}

/// <summary>
/// Port-only: a file held to a most unpacked size (as a save is, MCPacketFile::SetMostUnpacked) refuses an LZ packet
/// claiming more, though its LZ data could make it; held to more it opens, and its hold ends as it closes.
/// </summary>
TEST_CASE("packet file: a file held to a most unpacked size refuses an LZ packet claiming more")
{
    constexpr int32_t Unpacked = 10000;
    ScratchFolder folder("mostunpacked");
    {
        MCPacketFile out;
        REQUIRE_EQ(out.Create(folder / "held.pak"), NO_ERR);
        out.Reserve(1);
        out.WritePacket(0, Repetitive(Unpacked), MCPacketStorage::Lzd);
    }

    MCPacketFile pak;
    REQUIRE_EQ(pak.Open(folder / "held.pak"), NO_ERR);
    pak.SetMostUnpacked(Unpacked - 1);
    CHECK(pak.SeekPacket(0) != NO_ERR);
    CHECK_EQ(pak.GetPacketSize(), 0);
    pak.SetMostUnpacked(Unpacked);
    REQUIRE_EQ(pak.SeekPacket(0), NO_ERR);
    CHECK_EQ(pak.GetPacketSize(), Unpacked);

    pak.SetMostUnpacked(Unpacked - 1);
    pak.Close();
    REQUIRE_EQ(pak.Open(folder / "held.pak"), NO_ERR);
    CHECK_EQ(pak.SeekPacket(0), NO_ERR);
}

namespace
{
    /// <summary>
    /// Runs <paramref name="check"/> on the packet file <paramref name="bytes"/> opened from a file on disk (in the
    /// scratch folder <paramref name="name"/>), then from a test's file in memory (read whole).
    /// </summary>
    void OnDiskAndInMemory(std::string_view name, const std::vector<uint8_t>& bytes,
                           const std::function<void(MCPacketFile&)>& check)
    {
        {
            MCTest::Scope place("on disk");
            ScratchFolder folder(name);
            WriteFile(folder.Path() / "test.pak", bytes);
            MCPacketFile pak;
            REQUIRE_EQ(pak.Open(folder / "test.pak"), NO_ERR);
            check(pak);
        }

        MCTest::Scope place("in memory");
        MCTestContextScope scope;
        MCMemoryFileSource& files = scope.Context().SetFiles(std::make_unique<MCMemoryFileSource>());
        files.AddFile("data\\test.pak", bytes);
        MCPacketFile pak;
        REQUIRE_EQ(pak.Open("data\\test.pak"), NO_ERR);
        check(pak);
    }

    /// <summary>Packets <paramref name="first"/> to <paramref name="last"/>.</summary>
    std::vector<int32_t> PacketsFrom(int32_t first, int32_t last)
    {
        std::vector<int32_t> packets(static_cast<size_t>(last - first + 1));
        std::iota(packets.begin(), packets.end(), first);
        return packets;
    }
}

/// <summary>
/// Port-only: packets read together (MCPacketFile::ReadPackets) are what ReadPacket reads of each, in few reads: in the
/// order they lie in the file, neighbours within 64 KB of each other in one read whatever the order asked, before the
/// first asked or after it; a gap past 64 KB two reads; no read past 1 MB, a bigger packet read alone; nothing read for
/// a Nul or empty packet; a packet asked twice read once. On disk, each thread its own handle, and in memory.
/// </summary>
TEST_CASE("packet file: packets read together come in few reads, neighbours within 64 KB in one, none past 1 MB")
{
    using namespace MCPakBytes;
    constexpr size_t Gap = MCDiskFile::RunGapBytes;
    constexpr size_t Most = MCDiskFile::RunMostBytes;
    constexpr size_t Small = 3000;
    constexpr size_t Wide = 60u * 1024u;
    constexpr int32_t WideCount = 20;
    std::vector<MCStored> stored;

    // 0-7: small packets back to back, raw and LZ in turn.
    for (uint32_t i = 0; i < 8; ++i)
    {
        stored.push_back(i % 2 == 0 ? Raw(Filled(Small, i)) : Lz(Filled(Small, i)));
    }

    // 8: a byte more than a read crosses; 9 past it. 10-29: 1.2 MB of neighbours.
    stored.push_back(Raw(Filled(Gap + 1, 8)));
    stored.push_back(Raw(Filled(1000, 9)));

    for (int32_t i = 0; i < WideCount; ++i)
    {
        stored.push_back(Raw(Filled(Wide, static_cast<uint32_t>(10 + i))));
    }

    // 30: bigger than a read. 31: Nul, 32: empty. 33, then just what a read crosses (34), then 35.
    stored.push_back(Raw(Filled(Most + 1, 30)));
    stored.push_back(As(MCPacketStorage::Nul, {}));
    stored.push_back(Raw({}));
    stored.push_back(Raw(Filled(100, 33)));
    stored.push_back(Raw(Filled(Gap, 34)));
    stored.push_back(Raw(Filled(100, 35)));

    OnDiskAndInMemory("packets-together", Pak(stored),
                      [&](MCPacketFile& pak)
                      {
                          // Read together, each as ReadPacket reads it alone.
                          const auto together = [&](const std::vector<int32_t>& packets)
                          {
                              MCPacketBatch batch = pak.ReadPackets(packets);
                              REQUIRE_EQ(batch.Packets.size(), packets.size());

                              for (size_t i = 0; i < packets.size(); ++i)
                              {
                                  MCTest::Scope packet(std::format("packet {}", packets[i]));
                                  REQUIRE(batch.Packets[i].has_value());
                                  CHECK(*batch.Packets[i] == ReadAlone(pak, packets[i]));
                              }

                              return batch;
                          };

                          CHECK_EQ(together({5, 2, 7, 0, 3, 6, 1, 4}).Reads, 1u);
                          CHECK_EQ(together({4, 0, 7}).Reads, 1u);
                          CHECK_EQ(together({7, 9}).Reads, 2u);
                          CHECK_EQ(together({35, 33}).Reads, 1u);
                          const MCPacketBatch wide = together(PacketsFrom(10, 10 + WideCount - 1));
                          CHECK_EQ(wide.Reads, 2u);
                          CHECK_EQ(wide.MostReadBytes, Most / Wide * Wide);
                          const MCPacketBatch alone = together({29, 30, 33});
                          CHECK_EQ(alone.Reads, 3u);
                          CHECK_EQ(alone.MostReadBytes, Most + 1);
                          const MCPacketBatch empty = together({31, 32});
                          CHECK_EQ(empty.Reads, 0u);
                          CHECK(empty.Packets[0]->empty());
                          CHECK(empty.Packets[1]->empty());
                          CHECK_EQ(together({3, 5, 3}).Reads, 1u);
                          // 0-24 (to 1 MB), 25-29, 30 alone, 32-35.
                          CHECK_EQ(together(PacketsFrom(0, 35)).Reads, 4u);
                      });
}

/// <summary>
/// Port-only: runs of a file's packets wanted as stored (MCPacketsWanted::Stored: a mech's art, for its stops' hash)
/// come with the packets read together, each as ReadStoredPackets gives it (a Nul packet's bytes in it), in the same
/// reads: a packet both wanted and in a run, or in two runs, read once, and one bigger than a read in one read however
/// it's wanted. A run of none, or one past the table's end, comes as nothing, the caller's to read.
/// </summary>
TEST_CASE("packet file: runs wanted as stored come in the packets' reads, as ReadStoredPackets gives them")
{
    using namespace MCPakBytes;
    constexpr size_t Most = MCDiskFile::RunMostBytes;
    constexpr size_t Small = 3000;
    constexpr size_t NulBytes = 100;
    constexpr size_t Last = 100;
    // The small packets (0-5), then the Nul one (6), the one bigger than a read (7) and the last (8).
    constexpr int32_t SmallCount = 6;
    constexpr int32_t Nul = SmallCount;
    constexpr int32_t Big = Nul + 1;
    std::vector<MCStored> stored;

    for (uint32_t i = 0; i < static_cast<uint32_t>(SmallCount); ++i)
    {
        stored.push_back(i % 2 == 0 ? Raw(Filled(Small, i)) : Lz(Filled(Small, i)));
    }

    stored.push_back(As(MCPacketStorage::Nul, Filled(NulBytes, Nul)));
    stored.push_back(Raw(Filled(Most + 1, Big)));
    stored.push_back(Raw(Filled(Last, Big + 1)));
    const auto count = static_cast<int32_t>(stored.size());

    OnDiskAndInMemory(
        "packets-stored", Pak(stored),
        [&](MCPacketFile& pak)
        {
            const std::vector<int32_t> packets{1, 3, Big, Big + 1};
            // Two runs sharing 2 and 3, one from the Nul packet to the end, one of none, one past the end.
            const std::vector<MCStoredRun> runs{
                MCStoredRun{.First = 0, .Count = 4}, MCStoredRun{.First = 2, .Count = 5},
                MCStoredRun{.First = Nul, .Count = 3}, MCStoredRun{.First = 0, .Count = 0},
                MCStoredRun{.First = count - 2, .Count = 3}};
            const std::set<size_t> none{3, 4};
            const std::array<MCPacketsWanted, 1> withPackets{MCPacketsWanted{pak, packets, runs}};
            const std::array<MCPacketsWanted, 1> runsAlone{MCPacketsWanted{pak, {}, runs}};

            for (const auto& [wanted, name] : {std::pair{withPackets, "with packets"}, std::pair{runsAlone, "alone"}})
            {
                MCTest::Scope scope(name);
                const std::vector<MCPacketBatch> batches = MCPacketFile::ReadPackets(wanted);
                REQUIRE_EQ(batches.size(), 1u);
                const MCPacketBatch& batch = batches[0];
                // 0-6 in one read, 7 alone, 8 alone (7 fills a read).
                CHECK_EQ(batch.Reads, 3u);
                REQUIRE_EQ(batch.Packets.size(), wanted[0].Packets.size());

                for (size_t i = 0; i < batch.Packets.size(); ++i)
                {
                    MCTest::Scope packet(std::format("packet {}", packets[i]));
                    REQUIRE(batch.Packets[i].has_value());
                    CHECK(*batch.Packets[i] == ReadAlone(pak, packets[i]));
                }

                REQUIRE_EQ(batch.Stored.size(), runs.size());

                for (size_t i = 0; i < runs.size(); ++i)
                {
                    MCTest::Scope run(std::format("run from {}, {} of them", runs[i].First, runs[i].Count));
                    const std::vector<uint8_t> alone = pak.ReadStoredPackets(runs[i].First, runs[i].Count);
                    REQUIRE_EQ(batch.Stored[i].has_value(), !none.contains(i));
                    CHECK_EQ(alone.empty(), none.contains(i));

                    if (batch.Stored[i].has_value())
                    {
                        CHECK(*batch.Stored[i] == alone);
                    }
                }

                // The Nul packet's stored bytes are in its runs: the table, then 6's, 7's and 8's bytes.
                REQUIRE(batch.Stored[2].has_value());
                CHECK_EQ(batch.Stored[2]->size(), 3 * sizeof(uint32_t) + NulBytes + Most + 1 + Last);
            }
        });
}

/// <summary>
/// Port-only: packets read together leave the caller what ReadPacket doesn't read plainly, to read itself: a packet
/// stored other than raw, LZ or Nul (SeekPacket keeps the size the packet before gave), an LZ packet claiming more than
/// its data could make or the file is held to (issue #25), one that doesn't unpack to its size or is too short to hold
/// it, a packet at the header, one ending past the file's end or starting past it (a file cut short of its table), a
/// number outside the table. The rest still come; an LZ packet of nothing comes empty.
/// </summary>
TEST_CASE("packet file: packets read together leave the caller what ReadPacket doesn't read plainly")
{
    using namespace MCPakBytes;
    constexpr uint32_t Fwf = 1;
    constexpr uint32_t Huffman = 3;
    constexpr uint32_t Zlib = 4;
    constexpr std::array<uint32_t, 2> Unnamed{5, 6};
    const std::vector<uint8_t> data = Filled(4000, 6);
    const auto lzMost = static_cast<int32_t>((Lz(data).Bytes.size() - sizeof(int32_t)) * 4096);
    // The packet at the header first: the one before a packet at 0 would end before it starts.
    const std::vector<MCStored> stored{
        MCStored{.Bytes = Filled(100, 0), .Offset = 0},
        Lz(Filled(5000, 1)),
        MCStored{.Storage = Fwf, .Bytes = Filled(300, 2)},
        MCStored{.Storage = Huffman, .Bytes = Filled(300, 3)},
        MCStored{.Storage = Zlib, .Bytes = Filled(300, 4)},
        MCStored{.Storage = Unnamed[0], .Bytes = Filled(300, 5)},
        MCStored{.Storage = Unnamed[1], .Bytes = Filled(300, 6)},
        Lz(data, lzMost + 1),
        Lz(data, static_cast<int32_t>(data.size()) + 50),
        As(MCPacketStorage::Lzd, {0, 0}),
        Raw(Filled(100, 10)),
        MCStored{.Offset = 0x100000},
        Raw(Filled(100, 12)),
        Lz({}),
    };

    const std::set<int32_t> plain{1, 12, 13};

    OnDiskAndInMemory("packets-plainly", Pak(stored),
                      [&](MCPacketFile& pak)
                      {
                          REQUIRE_EQ(pak.GetNumPackets(), static_cast<int32_t>(stored.size()));
                          std::vector<int32_t> packets = PacketsFrom(-1, pak.GetNumPackets());
                          const MCPacketBatch batch = pak.ReadPackets(packets);

                          for (size_t i = 0; i < packets.size(); ++i)
                          {
                              MCTest::Scope packet(std::format("packet {}", packets[i]));
                              REQUIRE_EQ(batch.Packets[i].has_value(), plain.contains(packets[i]));

                              if (batch.Packets[i].has_value())
                              {
                                  CHECK(*batch.Packets[i] == ReadAlone(pak, packets[i]));
                              }
                          }

                          // Packets from -1: packet 13, an LZ packet of nothing, comes empty.
                          CHECK(batch.Packets[13 + 1]->empty());
                          CHECK_EQ(batch.Packets[1 + 1]->size(), 5000u);
                          // Held to less than packet 1 unpacks to.
                          pak.SetMostUnpacked(4999);
                          CHECK(!pak.ReadPackets(std::vector{1}).Packets[0].has_value());
                          CHECK(ReadAlone(pak, 1).empty());
                      });
}

/// <summary>
/// Port-only: a packet file that can't hand out readers of its own (a file written, a file closed, a file on disk
/// changed since it opened) leaves every packet read together to the caller.
/// </summary>
TEST_CASE("packet file: packets read together are the caller's from a file written, closed or changed")
{
    using namespace MCPakBytes;
    ScratchFolder folder("packets-readers");
    const std::vector<uint8_t> bytes = Pak({Raw(Filled(100, 0)), Raw(Filled(100, 1))});
    WriteFile(folder.Path() / "test.pak", bytes);
    const std::vector<int32_t> both{0, 1};
    const auto noneRead = [&](const MCPacketFile& pak)
    {
        const MCPacketBatch batch = pak.ReadPackets(both);
        return !pak.OpenReader().has_value() && !batch.Packets[0].has_value() && !batch.Packets[1].has_value() &&
               batch.Reads == 0;
    };

    MCPacketFile written;
    REQUIRE_EQ(written.Create(folder / "written.pak"), NO_ERR);
    written.Reserve(2);
    written.WritePacket(0, Filled(10, 2), MCPacketStorage::Raw);
    CHECK(noneRead(written));
    CHECK(noneRead(MCPacketFile()));

    MCPacketFile changed;
    REQUIRE_EQ(changed.Open(folder / "test.pak"), NO_ERR);
    REQUIRE(changed.OpenReader().has_value());
    CHECK_EQ(changed.ReadPackets(both).Reads, 1u);
    std::vector<uint8_t> longer = bytes;
    longer.push_back(0);
    WriteFile(folder.Path() / "test.pak", longer);
    CHECK(noneRead(changed));
}

/// <summary>
/// Port-only: a child window into a packet file on disk (a mech's PAK inside a part PAK's packet) hands out readers of
/// its own bytes, read from its parent's file at its place there and no further, so its packets read together are
/// ReadPacket's; and two windows into one file read together share reads, their neighbours joined across them.
/// </summary>
TEST_CASE("packet file: a child window's packets read together come from its parent's file, two windows' in one read")
{
    using namespace MCPakBytes;
    const std::vector<uint8_t> first = Pak({Raw(Filled(100, 0)), Lz(Filled(3000, 1)), Raw(Filled(200, 2))});
    const std::vector<uint8_t> second = Pak({Raw(Filled(150, 3)), Lz(Filled(2000, 4))});
    ScratchFolder folder("packets-children");
    WriteFile(folder.Path() / "parts.pak", Pak({Raw(Filled(500, 5)), Raw(first), Raw(second)}));
    MCPacketFile parts;
    REQUIRE_EQ(parts.Open(folder / "parts.pak"), NO_ERR);
    std::array<MCPacketFile, 2> children;

    for (int32_t k = 0; k < 2; ++k)
    {
        REQUIRE_EQ(parts.SeekPacket(k + 1), NO_ERR);
        REQUIRE_EQ(children[static_cast<size_t>(k)].Open(parts, static_cast<uint32_t>(parts.GetPacketSize())), NO_ERR);
    }

    // A reader of the first child reads its bytes, and none past them.
    std::optional<MCFileReader> reader = children[0].OpenReader();
    REQUIRE(reader.has_value());
    std::vector<uint8_t> read(first.size() + 10, 0);
    CHECK_EQ(reader->ReadAt(0, read), first.size());
    CHECK(std::equal(first.begin(), first.end(), read.begin()));
    CHECK_EQ(reader->ReadAt(static_cast<uint32_t>(first.size()), read), 0u);

    const std::vector<int32_t> ofFirst = PacketsFrom(0, 2);
    const std::vector<int32_t> ofSecond = PacketsFrom(0, 1);
    const MCPacketBatch alone = children[0].ReadPackets(ofFirst);
    CHECK_EQ(alone.Reads, 1u);

    for (size_t i = 0; i < ofFirst.size(); ++i)
    {
        REQUIRE(alone.Packets[i].has_value());
        CHECK(*alone.Packets[i] == ReadAlone(children[0], ofFirst[i]));
    }

    const std::array<MCPacketsWanted, 2> both{MCPacketsWanted{children[0], ofFirst},
                                              MCPacketsWanted{children[1], ofSecond}};
    const std::vector<MCPacketBatch> together = MCPacketFile::ReadPackets(both);
    REQUIRE_EQ(together.size(), 2u);
    CHECK_EQ(together[0].Reads + together[1].Reads, 1u);

    for (size_t i = 0; i < ofSecond.size(); ++i)
    {
        REQUIRE(together[1].Packets[i].has_value());
        CHECK(*together[1].Packets[i] == ReadAlone(children[1], ofSecond[i]));
    }

    CHECK(together[0].Packets == alone.Packets);
}

/// <summary>
/// Port-only: packets held (MCPacketFile::HoldPackets: a mission's load's object types) seek and read as SeekPacket and
/// ReadPacket leave and give them, the file's position and the packet's size included; let go, they're read as ever.
/// A FIT file inside one opens from what's held.
/// </summary>
TEST_CASE("packet file: packets held seek and read as SeekPacket and ReadPacket do")
{
    using namespace MCPakBytes;
    const std::vector<uint8_t> fit = Bytes("FITini\r\n[ObjectClass]\r\nl ObjectTypeNum = 3\r\n\r\nFITend\r\n");
    const std::vector<MCStored> stored{Raw(Filled(300, 0)), Lz(Filled(4000, 1)), As(MCPacketStorage::Nul, {}), Lz(fit),
                                       Raw(Filled(100, 2))};

    OnDiskAndInMemory("packets-held", Pak(stored),
                      [&](MCPacketFile& pak)
                      {
                          MCPacketFile plain;
                          REQUIRE_EQ(plain.Open(pak.GetFilename()), NO_ERR);
                          const std::vector<int32_t> held = PacketsFrom(0, 3);
                          const MCPacketsHeld kept = pak.HoldPackets(held);
                          CHECK_EQ(kept.Packets, held.size());
                          CHECK_EQ(kept.Bytes, 300u + 4000u + fit.size());

                          for (const int32_t packet : PacketsFrom(-1, 5))
                          {
                              MCTest::Scope scope(std::format("packet {}", packet));
                              CHECK_EQ(pak.Holds(packet), packet >= 0 && packet <= 3);
                              CHECK_EQ(pak.SeekPacket(packet), plain.SeekPacket(packet));
                              CHECK_EQ(pak.GetPacketSize(), plain.GetPacketSize());
                              CHECK_EQ(pak.GetLogicalPosition(), plain.GetLogicalPosition());
                              std::vector<uint8_t> ours(static_cast<size_t>(std::max(pak.GetPacketSize(), 0)) + 5,
                                                        0xcc);
                              std::vector<uint8_t> theirs = ours;
                              CHECK_EQ(pak.ReadPacket(packet, ours), plain.ReadPacket(packet, theirs));
                              CHECK(ours == theirs);
                              CHECK_EQ(pak.GetLogicalPosition(), plain.GetLogicalPosition());
                          }

                          pak.ReleaseHeld();
                          CHECK(!pak.Holds(0));
                          CHECK(ReadAlone(pak, 1) == ReadAlone(plain, 1));
                      });

    // A FIT file in a held packet opens from what's held, as MCObjectTypeManager::Load opens a type's (a child window
    // reads only from a file on disk).
    ScratchFolder folder("packets-held-fit");
    WriteFile(folder.Path() / "test.pak", Pak(stored));
    MCPacketFile pak;
    REQUIRE_EQ(pak.Open(folder / "test.pak"), NO_ERR);
    CHECK_EQ(pak.HoldPackets(std::vector{3}).Packets, 1u);
    REQUIRE_EQ(pak.SeekPacket(3), NO_ERR);
    MCFitIniFile classFile;
    REQUIRE_EQ(classFile.Open(pak, static_cast<uint32_t>(pak.GetPacketSize())), 0);
    REQUIRE_EQ(classFile.SeekBlock("ObjectClass"), 0);
    CHECK(classFile.Read<int32_t>("ObjectTypeNum") == MCFitResult<int32_t>(3));
}

/// <summary>A FIT file stored as a packet opens straight from the packet file (read into memory).</summary>
TEST_CASE("packet file: a FIT file inside a packet opens as a child")
{
    ScratchFolder folder("fitpacket");
    const std::vector<uint8_t> fit =
        Bytes("FITini\r\n[Mech]\r\nl Tonnage = 35\r\nst Name = \"Uller\"\r\n\r\nFITend\r\n");
    {
        MCPacketFile out;
        REQUIRE_EQ(out.Create(folder / "fits.pak"), NO_ERR);
        out.Reserve(2);
        out.WritePacket(0, Bytes("not a fit"), MCPacketStorage::Raw);
        out.WritePacket(1, fit, MCPacketStorage::Lzd);
    }

    MCPacketFile pak;
    REQUIRE_EQ(pak.Open(folder / "fits.pak"), NO_ERR);
    REQUIRE_EQ(pak.SeekPacket(1), NO_ERR);
    MCFitIniFile profile;
    REQUIRE_EQ(profile.Open(pak, static_cast<uint32_t>(pak.GetPacketSize())), 0);
    REQUIRE_EQ(profile.SeekBlock("Mech"), 0);
    CHECK(profile.Read<int32_t>("Tonnage") == MCFitResult<int32_t>(35));
    CHECK(profile.Read<std::string>("Name") == MCFitResult<std::string>("Uller"));

    REQUIRE_EQ(pak.SeekPacket(0), NO_ERR);
    MCFitIniFile notFit;
    CHECK_EQ(notFit.Open(pak, static_cast<uint32_t>(pak.GetPacketSize())), NOT_A_FITINIFILE);

    // The FIT closes with its packet file, though its bytes are in memory (as the original's parent closed it).
    pak.Close();
    CHECK(!profile.IsOpen());
    CHECK_EQ(profile.SeekBlock("Mech"), BLOCK_NOT_FOUND);
    CHECK_EQ(profile.GetNumBlocks(), 0);
}

/// <summary>
/// Port: a packed packet opened as a plain child reads unpacked (a room packet's description, which the 2019 fan maps
/// pack); a raw one reads the same, as a window into the file.
/// </summary>
TEST_CASE("packet file: a packed packet opens as a child unpacked")
{
    ScratchFolder folder("packedchild");
    const std::vector<uint8_t> text = Bytes("Capture the base. Capture the base.\r\nHold it to the end.\r\n");
    {
        MCPacketFile out;
        REQUIRE_EQ(out.Create(folder / "room.mpk"), NO_ERR);
        out.Reserve(2);
        out.WritePacket(0, text, MCPacketStorage::Raw);
        out.WritePacket(1, text, MCPacketStorage::Lzd);
    }

    MCPacketFile pak;
    REQUIRE_EQ(pak.Open(folder / "room.mpk"), NO_ERR);
    const auto readBack = [&pak](int32_t packet, MCPacketStorage storage)
    {
        REQUIRE_EQ(pak.SeekPacket(packet), NO_ERR);
        CHECK(pak.GetStorageType() == storage);
        MCFile child;
        REQUIRE_EQ(child.Open(pak, static_cast<uint32_t>(pak.GetPacketSize())), NO_ERR);
        CHECK_EQ(child.ReadLine(80), "Capture the base. Capture the base.");
        CHECK_EQ(child.ReadLine(80), "Hold it to the end.");
        CHECK(child.Eof());
    };

    readBack(0, MCPacketStorage::Raw);
    readBack(1, MCPacketStorage::Lzd);
}

/// <summary>
/// Port fix: the packet before the last ends with the file when the last starts past the file's end, as the original
/// read it (three 2003 fan maps' room packets list an empty third packet 7 bytes past their end); the packet past the
/// end, and an earlier packet whose next one starts past the end, are still refused.
/// </summary>
TEST_CASE("packet file: a packet whose next one starts past the file's end ends with the file")
{
    ScratchFolder folder("packetpastend");
    const std::vector<uint8_t> facts = Bytes("FITini\r\nFITend\r\n");
    const std::vector<uint8_t> text = Bytes("Capture the base.\r\nHold it.\r\n");
    constexpr uint32_t PastEnd = 7;
    const auto factsSize = static_cast<uint32_t>(facts.size());

    // The magic, the first packet's offset, then the table, then the facts and the text: packets' offsets from the
    // first one's (after the table) and the end (after the text).
    const auto write = [&](std::string_view name, std::initializer_list<uint32_t> fromFirst, uint32_t pastEnd)
    {
        const auto packets = static_cast<uint32_t>(fromFirst.size() + 1);
        const uint32_t first = 8 + packets * 4;
        const uint32_t end = first + factsSize + static_cast<uint32_t>(text.size());
        std::vector<uint8_t> bytes;
        const auto put = [&bytes](uint32_t value)
        {
            for (uint32_t shift = 0; shift < 32; shift += 8)
            {
                bytes.push_back(static_cast<uint8_t>(value >> shift));
            }
        };

        put(static_cast<uint32_t>(MCPacketFile::PacketFileMagic));
        put(first);

        for (const uint32_t offset : fromFirst)
        {
            put(first + offset);
        }

        put(end + pastEnd);
        bytes.insert(bytes.end(), facts.begin(), facts.end());
        bytes.insert(bytes.end(), text.begin(), text.end());
        WriteFile(folder.Path() / name, bytes);
    };

    write("room.mpk", {0, factsSize}, PastEnd);
    MCPacketFile pak;
    REQUIRE_EQ(pak.Open(folder / "room.mpk"), NO_ERR);
    REQUIRE_EQ(pak.GetNumPackets(), 3);
    REQUIRE_EQ(pak.SeekPacket(1), NO_ERR);
    CHECK_EQ(pak.GetPacketSize(), static_cast<int32_t>(text.size()));
    MCFile child;
    REQUIRE_EQ(child.Open(pak, static_cast<uint32_t>(pak.GetPacketSize())), NO_ERR);
    CHECK_EQ(child.ReadLine(80), "Capture the base.");
    CHECK_EQ(child.ReadLine(80), "Hold it.");
    CHECK(child.Eof());
    CHECK(pak.SeekPacket(2) != NO_ERR);

    // Two packets past the end: the second's text isn't the one before the last, so it's refused.
    const uint32_t textSize = static_cast<uint32_t>(text.size());
    write("early.mpk", {0, factsSize, factsSize + textSize + PastEnd}, PastEnd);
    MCPacketFile early;
    REQUIRE_EQ(early.Open(folder / "early.mpk"), NO_ERR);
    REQUIRE_EQ(early.GetNumPackets(), 4);
    CHECK(early.SeekPacket(1) != NO_ERR);
}

/// <summary>A packet file inside a packet file closes with it: its packets read as missing.</summary>
TEST_CASE("packet file: a packet file inside one closes with its parent")
{
    ScratchFolder folder("nestedpak");
    {
        MCPacketFile out;
        REQUIRE_EQ(out.Create(folder / "inner.pak"), NO_ERR);
        out.Reserve(1);
        out.WritePacket(0, Bytes("shape"), MCPacketStorage::Raw);
    }

    const std::vector<uint8_t> inner = ReadFile(folder.Path() / "inner.pak");
    {
        MCPacketFile out;
        REQUIRE_EQ(out.Create(folder / "outer.pak"), NO_ERR);
        out.Reserve(1);
        out.WritePacket(0, inner, MCPacketStorage::Raw);
    }

    auto outer = std::make_unique<MCPacketFile>();
    REQUIRE_EQ(outer->Open(folder / "outer.pak"), NO_ERR);
    REQUIRE_EQ(outer->SeekPacket(0), NO_ERR);
    MCPacketFile child;
    REQUIRE_EQ(child.Open(*outer, static_cast<uint32_t>(outer->GetPacketSize())), NO_ERR);
    REQUIRE_EQ(child.GetNumPackets(), 1);
    std::vector<uint8_t> buffer(5);
    CHECK_EQ(child.ReadPacket(0, buffer), 5);
    CHECK(buffer == Bytes("shape"));

    outer.reset();
    CHECK_EQ(child.SeekPacket(0), static_cast<int32_t>(0xBADF0004));
    CHECK_EQ(child.GetNumPackets(), 0);
    CHECK_EQ(child.ReadPacket(0, buffer), 0);
}

/// <summary>
/// Port-only: low-priority workers' helpers (the sharp pictures' maker's) run a step below the thread they were made
/// for, as HD art's readers do (MCSetCurrentThreadPriority's step below), not at SDL's low priority (Windows' lowest).
/// </summary>
TEST_CASE("workers: low-priority helpers run a step below the thread they were made for, as HD art's readers")
{
    constexpr size_t Helpers = 2;
    constexpr size_t Parts = 8;
    constexpr auto PartTime = std::chrono::milliseconds(20);
    constexpr bool Below = true;
    const MCThreadPriority like = MCCurrentThreadPriority();
    // What a thread a step below it gets by the readers' rule.
    MCThreadPriority below;
    std::thread(
        [&]
        {
            MCSetCurrentThreadPriority(like, Below);
            below = MCCurrentThreadPriority();
        })
        .join();
    MCWorkers workers(Helpers, MCWorkers::Priority::Low, like);
    const std::thread::id caller = std::this_thread::get_id();
    std::vector<std::optional<MCThreadPriority>> onHelpers(Parts);
    workers.Run(Parts,
                [&](size_t part)
                {
                    std::this_thread::sleep_for(PartTime);

                    if (std::this_thread::get_id() != caller)
                    {
                        onHelpers[part] = MCCurrentThreadPriority();
                    }
                });

    REQUIRE(std::ranges::any_of(onHelpers, [](const auto& priority) { return priority.has_value(); }));

    for (const std::optional<MCThreadPriority>& priority : onHelpers)
    {
        if (priority.has_value())
        {
            CHECK(*priority == below);
        }
    }
}

/// <summary>
/// Port-only: the drawing threads' step (Windows): the game's thread takes it at once and its drawing helpers with their
/// next batch, other helpers never; what's run a step below the game's thread, low-priority helpers made meanwhile too,
/// is measured from where it was without it; and both go back as they were.
/// </summary>
TEST_CASE("workers: the drawing helpers follow the game's thread a step up and back, the others don't")
{
    constexpr size_t Helpers = 2;
    constexpr size_t Parts = 8;
    constexpr auto PartTime = std::chrono::milliseconds(20);
#ifdef _WIN32
    constexpr int32_t Step = 1;
#else
    constexpr int32_t Step = 0;
#endif
    const std::thread::id caller = std::this_thread::get_id();
    // The priorities the system gives the helpers that take a part of a batch.
    const auto onHelpers = [&](MCWorkers& workers)
    {
        std::vector<std::optional<MCThreadPriority>> taken(Parts);
        workers.Run(Parts,
                    [&](size_t part)
                    {
                        std::this_thread::sleep_for(PartTime);

                        if (std::this_thread::get_id() != caller)
                        {
                            taken[part] = MCSystemThreadPriority();
                        }
                    });
        std::erase(taken, std::nullopt);
        return taken;
    };

    const auto allAt = [&](MCWorkers& workers, int32_t value)
    {
        const auto taken = onHelpers(workers);
        return !taken.empty() &&
               std::ranges::all_of(taken, [&](const auto& priority) { return priority->Value == value; });
    };

    MCWorkers drawing(Helpers, MCWorkers::Priority::Drawing);
    MCWorkers others(Helpers);
    const int32_t game = MCSystemThreadPriority().Value;
    int32_t helper = 0;
    std::thread([&] { helper = MCSystemThreadPriority().Value; }).join();
    CHECK(allAt(drawing, helper));
    // What low-priority helpers made while nothing is raised run at.
    int32_t low = 0;
    std::thread(
        [&, like = MCCurrentThreadPriority()]
        {
            MCWorkers::LowerThisThread(like);
            low = MCSystemThreadPriority().Value;
        })
        .join();

    // Twice over: a step asked for again isn't a second one.
    for (int32_t asked = 0; asked < 2; ++asked)
    {
        CHECK(MCRaiseDrawingThreads(true));
        CHECK_EQ(MCSystemThreadPriority().Value, game + Step);
        CHECK_EQ(MCCurrentThreadPriority().Value, game);
        CHECK(allAt(drawing, helper + Step));
        CHECK(allAt(others, helper));
        MCWorkers ahead(Helpers, MCWorkers::Priority::Low);
        CHECK(allAt(ahead, low));
    }

    CHECK(MCRaiseDrawingThreads(false));
    CHECK_EQ(MCSystemThreadPriority().Value, game);
    CHECK(allAt(drawing, helper));
}

/// <summary>
/// The open list pops the smallest key first. Equal keys come out last in, first out (an insert climbs past equal
/// parents), which decides between equally good path steps (rule R5).
/// </summary>
TEST_CASE("pqueue: smallest key first, ties last in first out")
{
    MCPriorityQueue queue(16, -1000000);
    const int32_t keys[] = {50, 10, 70, 30, 20, 60, 40};

    for (int32_t i = 0; i < 7; ++i)
    {
        CHECK(queue.Insert({keys[i], 100 + i, i, i}));
    }

    CHECK(queue.Find(102) > 0);
    CHECK_EQ(queue.GetItem(queue.Find(102)).Key, 70);
    CHECK_EQ(queue.Find(999), 0);

    // Lower 70 to 5: it comes out first; raise 10 to 65: it comes out after 60.
    queue.Change(queue.Find(102), 5);
    queue.Change(queue.Find(101), 65);
    std::vector<int32_t> ids;

    while (!queue.IsEmpty())
    {
        ids.push_back(queue.Pop().Id);
    }

    CHECK((ids == std::vector<int32_t>{102, 104, 103, 106, 100, 105, 101}));

    for (int32_t id = 1; id <= 3; ++id)
    {
        CHECK(queue.Insert({5, id, 0, 0}));
    }

    CHECK_EQ(queue.Pop().Id, 3);
    CHECK_EQ(queue.Pop().Id, 2);
    CHECK_EQ(queue.Pop().Id, 1);
}

/// <summary>The queue holds two items more than its size (the original counted its spare slots), and refuses more.</summary>
TEST_CASE("pqueue: a full queue refuses an insert")
{
    MCPriorityQueue queue(2, -1000);

    for (int32_t i = 0; i < 4; ++i)
    {
        CHECK(queue.Insert({10 - i, i, 0, 0}));
    }

    CHECK(!queue.Insert({0, 9, 0, 0}));
    CHECK_EQ(queue.Size(), 4);
    queue.Clear();
    CHECK(queue.IsEmpty());
    CHECK(queue.Insert({0, 9, 0, 0}));
}

TEST_CASE("cident: ids keep seven characters, and game paths join")
{
    MCIDString id;
    id.Init("ABCDEFGHIJ");
    CHECK_EQ(id.Id, std::string("ABCDEFG"));
    CHECK(id == "ABCDEFG");
    CHECK(!(id == "ABCDEFGH"));
    CHECK(!(id == "ABCDEFX"));
    CHECK(!(id == "ABC"));
    id.Init("TBlk12");
    CHECK(id == "TBlk12");

    CHECK_EQ(GamePath("data\\missions\\", "mcx0101", ".fit"), std::string("data\\missions\\mcx0101.fit"));
    CHECK_EQ(GamePath("data\\", "x"), std::string("data\\x"));
}

TEST_CASE("cvmath: vector products and random ranges")
{
    const MCVector3D x(1.0f, 0.0f, 0.0f);
    const MCVector3D y(0.0f, 1.0f, 0.0f);
    const MCVector3D z = x & y;
    CHECK_EQ(z.X, 0.0f);
    CHECK_EQ(z.Y, 0.0f);
    CHECK_EQ(z.Z, 1.0f);
    CHECK_EQ(x | y, 0.0);
    MCVector3D v(3.0f, 4.0f, 0.0f);
    CHECK_EQ(v.Magnitude(), 5.0);
    v.Normalize();
    CHECK_EQ(v.X, 0.6f);
    MCFrameOfRef frame;
    frame.ResetToWorldFrame();
    CHECK_EQ(frame.K.Z, 1.0f);
    CHECK_EQ(NullFrameOfRef.J.Y, 1.0f);
    CHECK_EQ(frame.MyAcos(2.0f), 0.0);
    CHECK_EQ(AcosMatherr(-2.0), 3.14159265359);

    for (int i = 0; i < 1000; ++i)
    {
        const int32_t r = RandomNumber(10);
        CHECK(r >= 0 && r < 10);
        const int32_t s = SignedRandomNumber(5);
        CHECK(s >= -5 && s < 5);
    }

    CHECK(!RollDice(0));
    CHECK(RollDice(101));
}

TEST_CASE("game: every FastFile entry unpacks to its recorded size")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    int checked = 0;
    int packed = 0;

    for (const std::string_view name : {"ART.FST", "MISSION.FST", "MISC.FST", "SHAPES.FST", "TERRAIN.FST"})
    {
        MCTest::Scope scope(name);
        auto fastFile = MCFastFile::Create(name);
        REQUIRE(fastFile.has_value());
        MCFastFile& archive = **fastFile;
        CHECK(archive.GetNumFiles() > 0);
        std::vector<uint8_t> buffer;

        for (int32_t i = 0; i < archive.GetNumFiles(); ++i)
        {
            const MCFileEntry& entry = archive.GetEntries()[static_cast<size_t>(i)];
            MCTest::Scope entryScope(std::string(entry.GetName()));
            REQUIRE(archive.Find(entry.GetName()).has_value());
            buffer.assign(static_cast<size_t>(entry.RealSize), 0);
            CHECK_EQ(archive.ReadEntry(i, buffer), entry.RealSize);
            packed += entry.Size != entry.RealSize ? 1 : 0;
            ++checked;
        }
    }

    CHECK(checked > 1000);
    CHECK(packed > 100);
}

TEST_CASE("game: File falls back to the FastFiles")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    MCTestGame::OpenFastFiles();
    MCFile file;
    REQUIRE_EQ(file.Open("data\\art\\access00.tga"), 0);
    CHECK(file.GetLength() > 18);
    // A TGA header: no image id, no colour map or a colour map, type 1/2/9/10.
    static_cast<void>(file.ReadByte());
    const uint8_t mapType = file.ReadByte();
    const uint8_t imageType = file.ReadByte();
    CHECK(mapType <= 1);
    CHECK(imageType == 1 || imageType == 2 || imageType == 9 || imageType == 10);
    file.Close();
    CHECK(!file.IsOpen());
}

TEST_CASE(
    "game: files read ahead open as the archives and the folders give them until let go, and one written is looked for "
    "again")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    MCTestGame::OpenFastFiles();
    MCFastFileSet& archives = MCGameContext::Current().FastFiles();
    REQUIRE(!archives.Files().empty());

    // An entry stored packed and one stored as is, a name no archive or folder holds, a loose file, one dropped.
    std::optional<std::string> packed;
    std::optional<std::string> raw;

    for (const std::unique_ptr<MCFastFile>& archive : archives.Files())
    {
        for (const MCFileEntry& entry : archive->GetEntries())
        {
            std::optional<std::string>& kind = entry.Size != entry.RealSize ? packed : raw;

            if (!kind.has_value() && entry.RealSize > 0 && !MCFileSystem::Exists(entry.GetName()))
            {
                kind = std::string(entry.GetName());
            }
        }
    }

    REQUIRE(packed.has_value());
    REQUIRE(raw.has_value());
    const std::string missing = "data\\art\\no such picture.tga";
    const std::string loose = "system.cfg";
    REQUIRE(MCFileSystem::Exists(loose));
    const std::string dropped = *raw;
    const auto read = [](const std::string& name)
    {
        MCFile file;
        const int32_t opened = file.Open(name);
        std::vector<uint8_t> bytes(file.IsOpen() ? file.GetLength() : 0);
        file.Read(bytes);
        return std::pair(opened, bytes);
    };

    const auto [packedOpened, packedBytes] = read(*packed);
    REQUIRE_EQ(packedOpened, 0);
    const size_t taken = MCFilesAhead::TakenCount();
    MCFilesAhead::ReadAhead({*packed, missing, loose, dropped}, archives);
    MCFilesAhead::Drop(dropped);
    const auto [aheadOpened, aheadBytes] = read(*packed);
    CHECK_EQ(aheadOpened, 0);
    CHECK(aheadBytes == packedBytes);
    CHECK(read(*packed).second == packedBytes);
    CHECK_EQ(read(missing).first, FILE_NOT_FOUND);
    CHECK_EQ(MCFilesAhead::TakenCount() - taken, 3u);

    // The loose file and the one dropped were left to their opens.
    CHECK(!MCFilesAhead::Take(loose).has_value());
    CHECK(!MCFilesAhead::Take(dropped).has_value());
    CHECK_EQ(read(loose).first, 0);

    // A write to any spelling of a path drops it; a spelling the archives don't hold (they match slashes as spelled) is
    // not found as spelled, not in another's place.
    std::string slashed = *packed;
    std::ranges::replace(slashed, '\\', '/');
    REQUIRE(slashed != *packed);
    MCFilesAhead::Drop(slashed);
    CHECK(!MCFilesAhead::Take(*packed).has_value());
    MCFilesAhead::ReadAhead({slashed}, archives);
    CHECK_EQ(read(slashed).first, FILE_NOT_FOUND);
    CHECK(read(*packed).second == packedBytes);
    MCFilesAhead::Forget();
    CHECK_EQ(MCFilesAhead::HeldCount(), 0u);
    CHECK(!MCFilesAhead::Take(slashed).has_value());

    // What's noted: the files looked for in the archives, found or not; not a loose file.
    MCFilesAhead::StartNoting();
    std::ignore = read(*raw);
    std::ignore = read(missing);
    std::ignore = read(loose);
    MCFilesAhead::StopNoting();
    const std::vector<std::string> noted = MCFilesAhead::Noted();
    CHECK(std::ranges::find(noted, *raw) != noted.end());
    CHECK(std::ranges::find(noted, missing) != noted.end());
    CHECK(std::ranges::find(noted, loose) == noted.end());
}

namespace
{
    /// <summary>The bytes of each read a test makes of a file, and how far apart pieces lie that one read joins or not.</summary>
    constexpr size_t PieceTestBytes = 4096;
    constexpr uint64_t JoinedGap = MCDiskFile::RunGapBytes / 2;
    constexpr uint64_t FarAt = 1024u * 1024u;
    /// <summary>The bytes of a table's read a test makes, and the gap one read would join across but for the table.</summary>
    constexpr size_t TestTableBytes = 64;
    constexpr uint64_t TableGap = 16;

    /// <summary>
    /// A loose file of the game folder's at least two far reads long: its path, and its name from the game folder as
    /// spelled on the disk (a list's); none if there is none.
    /// </summary>
    std::optional<std::pair<std::filesystem::path, std::string>> LongGameFile()
    {
        const std::filesystem::path root = MCFileSystem::GameRoot();

        for (const std::filesystem::directory_entry& entry : std::filesystem::recursive_directory_iterator(root))
        {
            if (entry.is_regular_file() && entry.file_size() > FarAt * 2)
            {
                std::string name = MCFileSystem::ToUtf8(entry.path().lexically_relative(root));
                std::ranges::replace(name, '\\', '/');
                return std::pair(entry.path(), std::move(name));
            }
        }

        return std::nullopt;
    }
}

TEST_CASE("game: the pieces of the game folder's files a thread reads from the disk are noted, joined, listed and read "
          "ahead")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    // A loose file of the game folder's at least a far read long, by its spelling on the disk.
    const std::optional<std::pair<std::filesystem::path, std::string>> longFile = LongGameFile();
    REQUIRE(longFile.has_value());
    const std::optional<std::filesystem::path> found = longFile->first;
    const std::string& name = longFile->second;
    const uint64_t length = std::filesystem::file_size(*found);
    std::optional<MCDiskFile> file = MCDiskFile::Open(*found, MCDiskFileMode::Read, MCDiskFileReads::Direct);
    REQUIRE(file.has_value());
    std::vector<uint8_t> bytes(PieceTestBytes);

    // A file outside the game folder (a test's own, in the system's temporary folder), read too: not one of the game
    // folder's.
    const std::filesystem::path outside = std::filesystem::temp_directory_path() / "pieces-outside.bin";
    std::ofstream(outside, std::ios::binary) << std::string(PieceTestBytes, 'x');
    std::optional<MCDiskFile> other = MCDiskFile::Open(outside, MCDiskFileMode::Read, MCDiskFileReads::Direct);
    REQUIRE(other.has_value());

    MCFilesAhead::StartNotingPieces();
    file->ReadAt(0, bytes);
    file->ReadAt(static_cast<uint32_t>(PieceTestBytes + JoinedGap), bytes);
    file->ReadAt(static_cast<uint32_t>(FarAt), bytes);
    other->ReadAt(0, bytes);

    // Another thread's reads are its own.
    std::thread([&] { MCDiskFile::Open(*found, MCDiskFileMode::Read, MCDiskFileReads::Direct)->ReadAt(0, bytes); })
        .join();
    MCFilesAhead::StopNotingPieces();
    file->ReadAt(static_cast<uint32_t>(FarAt * 2), bytes);

    const std::vector<MCFilesAhead::MCFilePiece> noted = MCFilesAhead::NotedPieces();
    const MCTest::Scope listed(MCFilesAhead::PiecesText(noted));
    REQUIRE_EQ(noted.size(), 2u);
    const MCFilesAhead::MCFilePiece joined{name, 0, PieceTestBytes * 2 + JoinedGap};
    const MCFilesAhead::MCFilePiece far{name, FarAt, PieceTestBytes};
    CHECK(noted[0] == joined);
    CHECK(noted[1] == far);

    // As a list's lines and back; a line naming no file under the game folder, or no bytes, left out.
    CHECK(MCFilesAhead::PiecesOfText(MCFilesAhead::PiecesText(noted)) == noted);
    CHECK(MCFilesAhead::PiecesOfText("/etc/hosts\t0\t10\n../up\t0\t10\nnone\t0\t0\nshort\t1\nbad\t1x\t2\n").empty());

    // Read ahead whole, and a piece past the file's end as far as it goes.
    std::vector<MCFilesAhead::MCFilePiece> ahead = noted;
    ahead.push_back({name, length - PieceTestBytes / 2, PieceTestBytes});
    const uint64_t from = MCFilesAhead::PiecesReadBytes();
    MCFilesAhead::ReadPiecesAhead(ahead);
    CHECK(MCTestGame::WaitForPiecesRead(from, PieceTestBytes * 3 + JoinedGap + PieceTestBytes / 2));
    MCFilesAhead::ForgetPieces();
    CHECK_EQ(MCFilesAhead::PiecesReadBytes() - from, PieceTestBytes * 3 + JoinedGap + PieceTestBytes / 2);
    other.reset();
    std::filesystem::remove(outside);
}

/// <summary>
/// Port-only: a read of a file's bytes alone (MCDiskFile::ReadExactAt, a packet file's table's) reads exactly them, from
/// a buffered file's buffer when it holds them, and a load's list joins its piece only to those it meets, never across a
/// gap: the gap is its packets (a sprite PAK's are the original's pictures, which a version 2 HD pack draws in their
/// place).
/// </summary>
TEST_CASE("game: a table's read reads its bytes alone, and a load's list joins its piece only to those it meets")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    const std::optional<std::pair<std::filesystem::path, std::string>> longFile = LongGameFile();
    REQUIRE(longFile.has_value());
    const auto& [path, name] = *longFile;
    std::optional<MCDiskFile> file = MCDiskFile::Open(path, MCDiskFileMode::Read, MCDiskFileReads::Direct);
    REQUIRE(file.has_value());
    std::vector<uint8_t> bytes(PieceTestBytes);
    std::vector<uint8_t> table(TestTableBytes);

    // A run, a table a gap after it and another meeting that one, then a run a gap after them: each gap one read
    // would take but for the table beside it.
    const uint64_t tableAt = PieceTestBytes + TableGap;
    const uint64_t afterAt = tableAt + TestTableBytes * 2 + TableGap;
    MCFilesAhead::StartNotingPieces();
    file->ReadAt(0, bytes);
    CHECK_EQ(file->ReadExactAt(static_cast<uint32_t>(tableAt), table), TestTableBytes);
    CHECK_EQ(file->ReadExactAt(static_cast<uint32_t>(tableAt + TestTableBytes), table), TestTableBytes);
    file->ReadAt(static_cast<uint32_t>(afterAt), bytes);
    MCFilesAhead::StopNotingPieces();
    const std::vector<MCFilesAhead::MCFilePiece> noted = MCFilesAhead::NotedPieces();
    const MCTest::Scope listed(MCFilesAhead::PiecesText(noted));
    const std::vector<MCFilesAhead::MCFilePiece> apart = {
        {name, 0, PieceTestBytes}, {name, tableAt, TestTableBytes * 2}, {name, afterAt, PieceTestBytes}};
    CHECK(noted == apart);

    // Buffered: a read fills the buffer around its bytes; a table inside it asks the system for nothing, one past it
    // reads its own bytes and no more, the same bytes as a direct read's.
    std::optional<MCDiskFile> buffered = MCDiskFile::Open(path, MCDiskFileMode::Read, MCDiskFileReads::Buffered);
    REQUIRE(buffered.has_value());
    buffered->ReadAt(0, std::span(bytes).first(1));
    const size_t reads = buffered->SystemReads();
    CHECK_EQ(buffered->ReadExactAt(static_cast<uint32_t>(tableAt), table), TestTableBytes);
    CHECK_EQ(buffered->SystemReads(), reads);
    MCFilesAhead::StartNotingPieces();
    CHECK_EQ(buffered->ReadExactAt(static_cast<uint32_t>(FarAt), table), TestTableBytes);
    MCFilesAhead::StopNotingPieces();
    CHECK_EQ(buffered->SystemReads(), reads + 1);
    const std::vector<MCFilesAhead::MCFilePiece> alone = {{name, FarAt, TestTableBytes}};
    CHECK(MCFilesAhead::NotedPieces() == alone);
    std::vector<uint8_t> direct(TestTableBytes);
    file->ReadAt(static_cast<uint32_t>(FarAt), direct);
    CHECK(table == direct);
}

/// <summary>
/// Port-only: a sprite PAK's open, and its appearances' (packets that are packet files themselves, opened as the sprite
/// manager opens one), read their headers and tables from the disk and none of the pictures between them, a load's list
/// naming those bytes alone; MCPacketFile::TablesIn finds the same tables from the file.
/// </summary>
TEST_CASE("game: a sprite PAK's open and its appearances' read their tables alone, none of their pictures")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    constexpr size_t Appearances = 3;
    MCPacketFile pak;
    std::array<MCPacketFile, Appearances> appearances;
    std::array<uint32_t, Appearances> at{};
    size_t opened = 0;
    MCFilesAhead::StartNotingPieces();
    REQUIRE_EQ(pak.Open("data\\sprites\\shapes90.pak"), 0);

    for (int32_t packet = 0; packet < pak.GetNumPackets() && opened < Appearances; ++packet)
    {
        if (pak.SeekPacket(packet) != 0 || pak.GetPacketSize() == 0)
        {
            continue;
        }

        at[opened] = pak.StoredPacket(packet).value().Offset;
        REQUIRE_EQ(appearances[opened].Open(pak, static_cast<uint32_t>(pak.GetPacketSize())), 0);
        REQUIRE(appearances[opened].GetNumPackets() > 0);
        ++opened;
    }

    MCFilesAhead::StopNotingPieces();
    REQUIRE_EQ(opened, Appearances);

    // A packet file's header and table: two words, and one a packet. A table meeting the one before joins it.
    const auto tableBytes = [](const MCPacketFile& file)
    { return (uint64_t{2} + static_cast<uint64_t>(file.GetNumPackets())) * sizeof(uint32_t); };
    std::vector<MCPacketTable> tables = {{.Offset = 0, .Bytes = tableBytes(pak)}};
    std::vector<std::pair<uint64_t, uint64_t>> expected = {{0, tableBytes(pak)}};

    for (size_t appearance = 0; appearance < Appearances; ++appearance)
    {
        tables.push_back({.Offset = at[appearance], .Bytes = tableBytes(appearances[appearance])});

        if (expected.back().first + expected.back().second == at[appearance])
        {
            expected.back().second += tableBytes(appearances[appearance]);
        }
        else
        {
            expected.emplace_back(at[appearance], tableBytes(appearances[appearance]));
        }
    }

    const std::vector<MCFilesAhead::MCFilePiece> noted = MCFilesAhead::NotedPieces();
    const MCTest::Scope listed(MCFilesAhead::PiecesText(noted));
    REQUIRE_EQ(noted.size(), expected.size());

    for (size_t piece = 0; piece < noted.size(); ++piece)
    {
        CHECK_EQ(noted[piece].File, noted.front().File);
        CHECK_EQ(noted[piece].Offset, expected[piece].first);
        CHECK_EQ(noted[piece].Bytes, expected[piece].second);
    }

    // The same tables found from the file, every appearance's.
    const std::filesystem::path path = MCFileSystem::GameRoot() / MCFileSystem::FromUtf8(noted.front().File);
    std::ifstream in(path, std::ios::binary);
    const std::vector<MCPacketTable> found = MCPacketFile::TablesIn(
        [&in](uint64_t offset, std::span<uint8_t> into)
        {
            in.clear();
            in.seekg(static_cast<std::streamoff>(offset));
            in.read(reinterpret_cast<char*>(into.data()), static_cast<std::streamsize>(into.size()));
            return in.gcount() == static_cast<std::streamsize>(into.size());
        },
        std::filesystem::file_size(path));
    REQUIRE(found.size() > tables.size());
    CHECK(std::ranges::equal(std::span(found).first(tables.size()), tables));
}

TEST_CASE("game: packet files open and read")
{
    if (!MCTestGame::Available())
    {
        return;
    }

    MCTestGame::OpenFastFiles();
    MCPacketFile pak;
    REQUIRE_EQ(pak.Open("data\\art\\art.pak"), 0);
    CHECK(pak.GetNumPackets() > 0);
    std::vector<uint8_t> buffer;

    for (int32_t i = 0; i < pak.GetNumPackets(); ++i)
    {
        MCTest::Scope scope(std::format("packet {}", i));

        if (pak.SeekPacket(i) != 0)
        {
            continue;
        }

        buffer.assign(static_cast<size_t>(pak.GetPacketSize()) + 1, 0);
        CHECK_EQ(pak.ReadPacket(i, std::span(buffer).first(static_cast<size_t>(pak.GetPacketSize()))),
                 pak.GetPacketSize());
    }
}

/// <summary>
/// An update's patch (HDiffPatch's window diff, with xxh128 checksums) turns its old file into the new one byte for
/// byte, with the patch as hdiffz wrote it.
/// </summary>
TEST_CASE("file patch: an update's patch turns its old file into the new one, byte for byte")
{
    ScratchFolder folder("file-patch");
    WriteFile(folder.Path() / "old.bin", PatchOld());
    WriteFile(folder.Path() / "patch.hdiff", CheckedPatch);

    const auto applied =
        MCFilePatch::Apply(folder.Path() / "old.bin", folder.Path() / "patch.hdiff", folder.Path() / "new.bin");
    REQUIRE(applied.has_value());
    CHECK(ReadFile(folder.Path() / "new.bin") == PatchNew());

    // Held to the size wanted (the list's): another is refused before anything is written.
    const auto sized = MCFilePatch::Apply(folder.Path() / "old.bin", folder.Path() / "patch.hdiff",
                                          folder.Path() / "sized.bin", {}, PatchNew().size());
    REQUIRE(sized.has_value());
    CHECK(ReadFile(folder.Path() / "sized.bin") == PatchNew());
    const auto longer = MCFilePatch::Apply(folder.Path() / "old.bin", folder.Path() / "patch.hdiff",
                                           folder.Path() / "longer.bin", {}, PatchNew().size() + 1);
    CHECK(longer.error_or("").find("makes a file of") != std::string::npos);
    CHECK(!std::filesystem::exists(folder.Path() / "longer.bin"));

#ifndef _WIN32
    // A link where the new file goes is replaced, never written through.
    WriteFile(folder.Path() / "elsewhere.bin", Bytes("not the patch's"));
    std::filesystem::create_symlink(folder.Path() / "elsewhere.bin", folder.Path() / "linked.bin");
    REQUIRE(MCFilePatch::Apply(folder.Path() / "old.bin", folder.Path() / "patch.hdiff", folder.Path() / "linked.bin")
                .has_value());
    CHECK(!std::filesystem::is_symlink(folder.Path() / "linked.bin"));
    CHECK(ReadFile(folder.Path() / "linked.bin") == PatchNew());
    CHECK(ReadFile(folder.Path() / "elsewhere.bin") == Bytes("not the patch's"));
#endif
}

/// <summary>
/// A patch applied to another old file, a damaged or cut short one, one without checksums, a file that isn't a patch,
/// or a patch written over its own old file writes nothing, and says why; a file an earlier attempt left where it
/// would write goes too.
/// </summary>
TEST_CASE("file patch: one for another file, damaged, without checksums or no patch at all writes nothing")
{
    ScratchFolder folder("file-patch-refused");
    const std::filesystem::path old = folder.Path() / "old.bin";
    const std::filesystem::path patch = folder.Path() / "patch.hdiff";
    const std::filesystem::path out = folder.Path() / "new.bin";
    const auto refused = [&](std::string_view expected)
    {
        WriteFile(out, Bytes("an earlier attempt's"));
        const auto applied = MCFilePatch::Apply(old, patch, out);
        CHECK(!applied.has_value());
        CHECK(!std::filesystem::exists(out));

        if (!applied.has_value())
        {
            CHECK(applied.error().find(expected) != std::string::npos);
        }
    };

    std::vector<uint8_t> other = PatchOld();
    other[PatchReferencedByte] ^= 1;
    WriteFile(old, other);
    WriteFile(patch, CheckedPatch);
    refused("another file");

    WriteFile(old, PatchOld());
    std::vector<uint8_t> damaged(CheckedPatch.begin(), CheckedPatch.end());
    damaged[damaged.size() - PatchDataFromEnd] ^= 1;
    WriteFile(patch, damaged);
    refused("damaged");

    WriteFile(patch, std::span(CheckedPatch).first(PatchCutShort));
    refused("patch.hdiff");
    WriteFile(patch, UncheckedPatch);
    refused("no xxh128 checksums");
    WriteFile(patch, PatchOld());
    refused("isn't a patch");

    WriteFile(patch, CheckedPatch);
    CHECK(!MCFilePatch::Apply(old, patch, old).has_value());
    CHECK(ReadFile(old) == PatchOld());
}

/// <summary>
/// A patch asked to stop as it reads (the old file's checksum first) or writes ends at once, as stopped, and leaves
/// nothing, wherever it's asked.
/// </summary>
TEST_CASE("file patch: a patch stopped as it reads or writes ends at once and writes nothing")
{
    ScratchFolder folder("file-patch-stopped");
    WriteFile(folder.Path() / "old.bin", PatchOld());
    WriteFile(folder.Path() / "patch.hdiff", CheckedPatch);
    int asks = 0;
    REQUIRE(MCFilePatch::Apply(folder.Path() / "old.bin", folder.Path() / "patch.hdiff", folder.Path() / "new.bin",
                               [&]
                               {
                                   ++asks;
                                   return true;
                               })
                .has_value());
    REQUIRE(asks > 1);

    for (int stopAt = 1; stopAt <= asks; ++stopAt)
    {
        int asked = 0;
        const auto stopped = MCFilePatch::Apply(folder.Path() / "old.bin", folder.Path() / "patch.hdiff",
                                                folder.Path() / "new.bin", [&] { return ++asked < stopAt; });
        CHECK_EQ(stopped.error_or(""), std::string(MCFilePatch::StoppedError));
        CHECK_EQ(asked, stopAt);
        CHECK(!std::filesystem::exists(folder.Path() / "new.bin"));
    }
}

/// <summary>
/// Tool: <c>--file-patch &lt;out&gt; --patch-old &lt;file&gt; --patch-file &lt;patch&gt;</c> applies an update's patch
/// with the game's code (MCFilePatch::Apply), printing the new file's size and the time taken: to check the release
/// script's patches (made with hdiffz) on real files.
/// </summary>
TEST_CASE_ISOLATED("tool: --file-patch applies an update's patch to a file")
{
    const std::optional<std::string_view> out = MCTest::Option("file-patch");

    if (!out.has_value())
    {
        return;
    }

    const std::optional<std::string_view> old = MCTest::Option("patch-old");
    const std::optional<std::string_view> patch = MCTest::Option("patch-file");
    REQUIRE(old.has_value());
    REQUIRE(patch.has_value());
    const auto started = std::chrono::steady_clock::now();
    const auto applied =
        MCFilePatch::Apply(MCFileSystem::FromUtf8(*old), MCFileSystem::FromUtf8(*patch), MCFileSystem::FromUtf8(*out));

    if (!applied)
    {
        std::cout << std::format("  {}\n", applied.error());
    }

    REQUIRE(applied.has_value());
    std::cout << std::format("  {}: {} bytes, {:.1f} s\n", *out,
                             std::filesystem::file_size(MCFileSystem::FromUtf8(*out)),
                             std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count());
}

TEST_CASE(
    "retry delay: waits double to their cap, each drawn from its last share at random, the first spread when asked")
{
    using std::chrono::milliseconds;
    // Random fractions from the draw's ends: none (each wait its longest), and all but nothing (its least).
    const MCRetryDelay::MCRandom none = [] { return 0.0; };
    const MCRetryDelay::MCRandom all = [] { return std::nextafter(1.0, 0.0); };
    const MCRetryDelay::MCRandom half = [] { return 0.5; };

    // The progression: from the first, doubling, held at the most from there on (however many tries).
    const MCRetryDelay delay{.First = milliseconds(1000), .Most = milliseconds(30000), .Jitter = 0.5};
    const std::array<int64_t, 8> longest = {1000, 2000, 4000, 8000, 16000, 30000, 30000, 30000};

    for (size_t tries = 0; tries < longest.size(); tries++)
    {
        const auto at = static_cast<int32_t>(tries);
        CHECK_EQ(delay.Longest(at).count(), longest[tries]);
        CHECK_EQ(delay.Wait(at, none).count(), longest[tries]);
        CHECK_EQ(delay.Wait(at, half).count(), longest[tries] * 3 / 4);
        CHECK_EQ(delay.Wait(at, all).count(), longest[tries] / 2);
    }

    CHECK_EQ(delay.Longest(MCRetryDelay::MostDoublings).count(), 30000);
    CHECK_EQ(delay.Longest(std::numeric_limits<int32_t>::max()).count(), 30000);
    CHECK_EQ(delay.Longest(-1).count(), 1000);

    // The jitter's bounds: drawn from the thread's own source, every wait from its least to its longest, and spread.
    std::set<int64_t> drawn;

    for (int draw = 0; draw < 200; draw++)
    {
        const milliseconds wait = delay.Wait(2);
        CHECK(wait >= milliseconds(2000));
        CHECK(wait <= milliseconds(4000));
        drawn.insert(wait.count());
    }

    CHECK(drawn.size() > 10);

    // No jitter: each wait its longest. All of it: from nothing to its longest.
    const MCRetryDelay exact{.First = milliseconds(10), .Most = milliseconds(40), .Jitter = 0};
    CHECK_EQ(exact.Wait(1, all).count(), 20);
    const MCRetryDelay full{.First = milliseconds(10), .Most = milliseconds(40), .Jitter = 1};
    CHECK_EQ(full.Wait(1, all).count(), 0);
    CHECK_EQ(full.Wait(1, none).count(), 20);

    // The first try spread: anywhere from none to the spread, the tries after it as ever.
    const MCRetryDelay spread{
        .First = milliseconds(1000), .Most = milliseconds(30000), .FirstSpread = milliseconds(3000)};
    CHECK_EQ(spread.Wait(0, none).count(), 0);
    CHECK_EQ(spread.Wait(0, half).count(), 1500);
    CHECK_EQ(spread.Wait(0, all).count(), 3000);
    CHECK_EQ(spread.Wait(1, none).count(), 2000);
    CHECK_EQ(spread.Wait(1, all).count(), 1000);

    // Waits of nothing stay nothing (the tests' services come back at once).
    const MCRetryDelay atOnce{};
    CHECK_EQ(atOnce.Wait(0, none).count(), 0);
    CHECK_EQ(atOnce.Wait(MCRetryDelay::MostDoublings, all).count(), 0);
}

TEST_CASE("thread keeper: a thread handed over is joined off the caller's thread, and JoinAll joins what's left")
{
    constexpr auto Patience = std::chrono::seconds(5);
    constexpr auto Step = std::chrono::milliseconds(1);
    constexpr auto Released = std::chrono::milliseconds(50);
    MCThreadKeeper keeper;

    // A thread that ends at once: joined soon after, with no one waiting for it.
    std::atomic<bool> ran = false;
    keeper.Keep(std::thread([&] { ran = true; }));
    const auto deadline = std::chrono::steady_clock::now() + Patience;

    while (keeper.Kept() > 0 && std::chrono::steady_clock::now() < deadline)
    {
        std::this_thread::sleep_for(Step);
    }

    CHECK_EQ(keeper.Kept(), size_t{0});
    CHECK(ran);

    // A thread still running (until another lets it go): Keep returns at once, and JoinAll waits for its end.
    std::mutex lock;
    std::condition_variable changed;
    bool release = false;
    std::atomic<bool> ended = false;
    keeper.Keep(std::thread(
        [&]
        {
            std::unique_lock held(lock);
            changed.wait(held, [&] { return release; });
            ended = true;
        }));
    CHECK(!ended);
    CHECK_EQ(keeper.Kept(), size_t{1});
    std::thread releaser(
        [&]
        {
            std::this_thread::sleep_for(Released);

            {
                const std::scoped_lock released(lock);
                release = true;
            }

            changed.notify_all();
        });
    keeper.JoinAll();
    CHECK(ended);
    CHECK_EQ(keeper.Kept(), size_t{0});
    releaser.join();

    // It keeps threads after a JoinAll as before; one not running isn't kept.
    std::atomic<int> later = 0;
    keeper.Keep(std::thread([&] { later++; }));
    keeper.Keep(std::thread([&] { later++; }));
    keeper.Keep(std::thread());
    keeper.JoinAll();
    CHECK_EQ(later.load(), 2);
    CHECK_EQ(keeper.Kept(), size_t{0});
}

TEST_CASE("thread keeper: a thread handed over while JoinAll waits is waited for too, and one kept before never missed")
{
    constexpr auto Settling = std::chrono::milliseconds(50);
    MCThreadKeeper keeper;
    std::mutex lock;
    std::condition_variable changed;
    int released = 0;
    std::atomic<int> ended = 0;
    // Each ends once `released` reaches its turn.
    const auto waiter = [&](int turn)
    {
        return std::thread(
            [&, turn]
            {
                std::unique_lock held(lock);
                changed.wait(held, [&] { return released >= turn; });
                ended++;
            });
    };

    const auto release = [&](int turn)
    {
        {
            const std::scoped_lock held(lock);
            released = turn;
        }

        changed.notify_all();
    };

    // The reaper joins the first while the second waits queued; JoinAll starts; a third is kept meanwhile.
    keeper.Keep(waiter(1));
    keeper.Keep(waiter(3));
    std::atomic<bool> joined = false;
    std::thread joiner(
        [&]
        {
            keeper.JoinAll();
            joined = true;
        });
    std::this_thread::sleep_for(Settling);
    keeper.Keep(waiter(2));
    release(2);
    std::this_thread::sleep_for(Settling);
    CHECK_EQ(ended.load(), 2);
    CHECK(!joined);
    release(3);
    joiner.join();
    CHECK(joined);
    CHECK_EQ(ended.load(), 3);
    CHECK_EQ(keeper.Kept(), size_t{0});
}
