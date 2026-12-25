#include "PortableText.h"

#include <fstream>
#include <iterator>
#include <string>

namespace
{
    /// <summary><paramref name="text"/> with each CR LF as LF.</summary>
    std::string withoutReturns(const std::string& text)
    {
        std::string lines;

        for (const char character : text)
        {
            if (character == '\n' && lines.ends_with('\r'))
            {
                lines.pop_back();
            }

            lines += character;
        }

        return lines;
    }
}

std::FILE* openFile(LPCTSTR path, const char* mode)
{
    return openStream(portablePath(path), mode);
}

void FileIn::open(LPCTSTR path, std::ios::openmode mode)
{
    clear();
    str({});
    std::ifstream file(portablePath(path), std::ios::binary);
    _open = file.is_open();

    if (!_open)
    {
        setstate(std::ios::failbit);
        return;
    }

    std::string text((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    str((mode & std::ios::binary) != 0 ? std::move(text) : withoutReturns(text));
}

FileOut::FileOut(LPCTSTR path) : _file(openFile(path, "wb"))
{
    if (_file == nullptr)
    {
        setstate(std::ios::failbit);
    }
}

FileOut::~FileOut()
{
    if (_file != nullptr)
    {
        close();
    }
}

void FileOut::close()
{
    if (_file == nullptr)
    {
        setstate(std::ios::failbit);
        return;
    }

    std::string lines;

    for (const char character : view())
    {
        if (character == '\n')
        {
            lines += '\r';
        }

        lines += character;
    }

    const bool written = std::fwrite(lines.data(), 1, lines.size(), _file) == lines.size();
    const bool closed = std::fclose(_file) == 0;
    _file = nullptr;

    if (!written || !closed)
    {
        setstate(std::ios::failbit);
    }
}
