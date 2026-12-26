// Port-only (Redux HD): the map editor's packet files (src/apps/MCEditor/lib), apart from the other tests: their header has
// the names of MCCore's (lib/MCFile.h). Built as EditorWriterTests.cpp is.
#ifndef _WIN32

#include "../../MCEditor/stdafx.h"

#include "../../MCEditor/EditorFiles.h"
#include "../../MCEditor/lib/packet.h"
#include "MCScratchFolder.h"
#include "MCTest.h"

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <span>
#include <vector>

/// <summary>
/// A map somebody sent may be damaged: a packet that says it is shorter than it is stops at the end of its buffer, and one
/// stored as it is isn't read into a buffer it has no room in. (A port fix: the original wrote on.)
/// </summary>
TEST_CASE("Editor core: a damaged packet writes nothing past its buffer")
{
    constexpr int32_t Size = 1000;
    constexpr size_t Room = 40;
    constexpr uint8_t Untouched = 0xcd;
    constexpr int32_t Packed = 0;
    constexpr int32_t Raw = 1;
    // The header and the table of two packets.
    constexpr std::streamoff SizeOfPacked = 16;
    const MCScratchFolder folder("mc_editor", "damaged-packet");
    const std::filesystem::path path = folder.Path() / "map.obj";
    const std::vector<uint8_t> whole(Size, 7);
    PacketFile file;
    REQUIRE_EQ(file.create(path.c_str()), NO_ERR);
    file.reserve(2);
    std::vector<uint8_t> written = whole;
    REQUIRE(file.writePacket(Packed, written.data(), Size, STORAGE_TYPE_LZD) > 0);
    REQUIRE_EQ(file.writePacket(Raw, written.data(), Size, STORAGE_TYPE_RAW), Size);
    file.close();
    REQUIRE_EQ(file.open(path.c_str()), NO_ERR);
    CHECK(PacketBytes(file, Packed) == whole);
    CHECK(PacketBytes(file, Raw) == whole);
    file.close();

    {
        std::fstream damaged(path, std::ios::binary | std::ios::in | std::ios::out);
        damaged.seekp(SizeOfPacked);
        damaged.put(static_cast<char>(Room)).put('\0');
        REQUIRE(damaged.good());
    }

    REQUIRE_EQ(file.open(path.c_str()), NO_ERR);
    std::vector<uint8_t> buffer(Size, Untouched);
    static_cast<void>(file.readPacket(Packed, std::span(buffer).first(Room)));
    CHECK_EQ(file.getPacketSize(), static_cast<int32_t>(Room));
    CHECK_EQ(std::ranges::count(buffer, Untouched), static_cast<ptrdiff_t>(Size - Room));
    std::ranges::fill(buffer, Untouched);
    CHECK_EQ(file.readPacket(Raw, std::span(buffer).first(Room)), 0);
    CHECK_EQ(std::ranges::count(buffer, Untouched), static_cast<ptrdiff_t>(Size));
    file.close();
}

#endif
