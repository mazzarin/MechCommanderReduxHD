#include "stdafx.h"
#include "HdMapDrawer.h"

#include <fstream>
#include <iterator>

HdMapDrawer::~HdMapDrawer()
{
    take();
}

void HdMapDrawer::start(MCMapPictures::MCMapData map, std::string tilesFile, MCMapPictures::MCPictureSize size,
                        std::function<void()> whenDone)
{
    ASSERT(!isBusy());
    _thread = std::thread(
        [this, map = std::move(map), tilesFile = std::move(tilesFile), size, whenDone = std::move(whenDone)]
        {
#ifndef MC_EDITOR_PORTABLE
            SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
#endif

            try
            {
                _drawn = draw(map, tilesFile, size);
            }
            catch (const std::exception& error)
            {
                // Too little memory, say: the 1998 map stays.
                TRACE("The HD tactical map: %s\n", error.what());
                _drawn = {};
            }

            _isDone = true;
            whenDone();
        });
}

HdMap HdMapDrawer::take()
{
    if (_thread.joinable())
    {
        _thread.join();
        _isDone = false;
    }

    return std::exchange(_drawn, {});
}

HdMap HdMapDrawer::draw(const MCMapPictures::MCMapData& map, const std::string& tilesFile,
                        MCMapPictures::MCPictureSize size)
{
    std::ifstream file(tilesFile, std::ios::binary);
    const std::string table((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    const std::expected<MCMapPictures::MCDrawn, std::string> drawn =
        MCMapPictures::DrawMinimap(map, MCMapPictures::MCTileTable::Read(table), size);

    if (!drawn.has_value())
    {
        TRACE("The HD tactical map: %s\n", drawn.error().c_str());
        return {};
    }

    constexpr size_t CHANNELS = 3;
    const MCMapPictures::MCRgbPicture& picture = drawn->Picture;
    HdMap out{.size = CSize(picture.Width, picture.Height),
              .pixels = std::vector<uint32_t>(picture.Rgb.size() / CHANNELS)};

    for (size_t i = 0; i < out.pixels.size(); i++)
    {
        const uint8_t* rgb = &picture.Rgb[i * CHANNELS];
        out.pixels[i] = static_cast<uint32_t>(rgb[0]) << 16 | static_cast<uint32_t>(rgb[1]) << 8 | rgb[2];
    }

    return out;
}
