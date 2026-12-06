#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace sdgo::crash_zip
{
    uint32_t Crc32(const void* data, size_t size, uint32_t seed = 0) noexcept;

    class ZipWriter
    {
    public:
        bool AddBytes(const std::string& entryName, const void* data, size_t size);
        bool AddText(const std::string& entryName, const std::string& text);
        bool AddFile(const std::string& entryName, const std::wstring& diskPath, size_t maxBytes = 32u * 1024u * 1024u);
        bool WriteArchive(const std::wstring& destinationPath) const;

    private:
        struct Entry
        {
            std::string name;
            std::vector<uint8_t> data;
            uint32_t crc32 = 0;
            uint16_t dosTime = 0;
            uint16_t dosDate = 0;
        };
        std::vector<Entry> entries_;
    };
}
