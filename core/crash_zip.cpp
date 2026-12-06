#include "crash_zip.h"

#include <windows.h>

#include <algorithm>
#include <cstring>

namespace
{
    void AppendU16(std::vector<uint8_t>& out, uint16_t v)
    {
        out.push_back(static_cast<uint8_t>(v & 0xFF));
        out.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
    }

    void AppendU32(std::vector<uint8_t>& out, uint32_t v)
    {
        out.push_back(static_cast<uint8_t>(v & 0xFF));
        out.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
        out.push_back(static_cast<uint8_t>((v >> 16) & 0xFF));
        out.push_back(static_cast<uint8_t>((v >> 24) & 0xFF));
    }

    void CurrentDosTimestamp(uint16_t& dosTime, uint16_t& dosDate) noexcept
    {
        SYSTEMTIME st{};
        GetLocalTime(&st);
        const uint16_t year = st.wYear >= 1980 ? static_cast<uint16_t>(st.wYear - 1980) : 0;
        dosDate = static_cast<uint16_t>(((year & 0x7Fu) << 9) | ((st.wMonth & 0x0Fu) << 5) | (st.wDay & 0x1Fu));
        dosTime = static_cast<uint16_t>(((st.wHour & 0x1Fu) << 11) | ((st.wMinute & 0x3Fu) << 5) | ((st.wSecond / 2) & 0x1Fu));
    }

    bool WriteAll(HANDLE file, const void* data, size_t size) noexcept
    {
        const auto* ptr = static_cast<const uint8_t*>(data);
        size_t remaining = size;
        while (remaining > 0) {
            const DWORD chunk = static_cast<DWORD>(std::min<size_t>(remaining, 1024u * 1024u));
            DWORD written = 0;
            if (!WriteFile(file, ptr, chunk, &written, nullptr) || written != chunk)
                return false;
            ptr += written;
            remaining -= written;
        }
        return true;
    }
}

namespace sdgo::crash_zip
{
    uint32_t Crc32(const void* data, size_t size, uint32_t seed) noexcept
    {
        if (!data && size)
            return seed;
        uint32_t crc = ~seed;
        const auto* bytes = static_cast<const uint8_t*>(data);
        for (size_t i = 0; i < size; ++i) {
            crc ^= bytes[i];
            for (int bit = 0; bit < 8; ++bit) {
                const uint32_t mask = static_cast<uint32_t>(-static_cast<int32_t>(crc & 1u));
                crc = (crc >> 1) ^ (0xEDB88320u & mask);
            }
        }
        return ~crc;
    }

    bool ZipWriter::AddBytes(const std::string& entryName, const void* data, size_t size)
    {
        if (entryName.empty() || entryName.size() > 0xFFFFu)
            return false;
        if (size > 0 && !data)
            return false;
        if (size > 0x7FFFFFFFu)
            return false;
        Entry entry;
        entry.name = entryName;
        std::replace(entry.name.begin(), entry.name.end(), '\\', '/');
        if (size > 0) {
            entry.data.resize(size);
            std::memcpy(entry.data.data(), data, size);
        }
        entry.crc32 = Crc32(entry.data.data(), entry.data.size());
        CurrentDosTimestamp(entry.dosTime, entry.dosDate);
        entries_.push_back(std::move(entry));
        return true;
    }

    bool ZipWriter::AddText(const std::string& entryName, const std::string& text)
    {
        return AddBytes(entryName, text.data(), text.size());
    }

    bool ZipWriter::AddFile(const std::string& entryName, const std::wstring& diskPath, size_t maxBytes)
    {
        HANDLE file = CreateFileW(
            diskPath.c_str(), GENERIC_READ,
            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
            nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE)
            return false;

        LARGE_INTEGER fileSize{};
        if (!GetFileSizeEx(file, &fileSize) || fileSize.QuadPart < 0) {
            CloseHandle(file);
            return false;
        }

        const size_t totalSize = static_cast<size_t>(std::min<uint64_t>(static_cast<uint64_t>(fileSize.QuadPart), maxBytes));
        if (static_cast<uint64_t>(fileSize.QuadPart) > maxBytes) {
            LARGE_INTEGER offset{};
            offset.QuadPart = static_cast<LONGLONG>(static_cast<uint64_t>(fileSize.QuadPart) - maxBytes);
            SetFilePointerEx(file, offset, nullptr, FILE_BEGIN);
        }

        std::vector<uint8_t> buffer(totalSize);
        size_t totalRead = 0;
        while (totalRead < totalSize) {
            const DWORD want = static_cast<DWORD>(std::min<size_t>(totalSize - totalRead, 65536u));
            DWORD got = 0;
            if (!ReadFile(file, buffer.data() + totalRead, want, &got, nullptr)) {
                CloseHandle(file);
                return false;
            }
            if (got == 0)
                break;
            totalRead += got;
        }
        CloseHandle(file);
        buffer.resize(totalRead);
        return AddBytes(entryName, buffer.data(), buffer.size());
    }

    bool ZipWriter::WriteArchive(const std::wstring& destinationPath) const
    {
        const std::wstring tempPath = destinationPath + L".tmp";
        HANDLE file = CreateFileW(
            tempPath.c_str(), GENERIC_WRITE, 0, nullptr,
            CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE)
            return false;

        std::vector<uint32_t> localOffsets;
        localOffsets.reserve(entries_.size());
        uint32_t cursor = 0;
        bool ok = true;

        for (const Entry& entry : entries_) {
            localOffsets.push_back(cursor);
            std::vector<uint8_t> header;
            header.reserve(30 + entry.name.size());
            AppendU32(header, 0x04034B50u); // Local file header signature
            AppendU16(header, 20);          // Version needed (2.0)
            AppendU16(header, 0x0800u);     // UTF-8 filename flag
            AppendU16(header, 0);           // Method: store
            AppendU16(header, entry.dosTime);
            AppendU16(header, entry.dosDate);
            AppendU32(header, entry.crc32);
            AppendU32(header, static_cast<uint32_t>(entry.data.size()));
            AppendU32(header, static_cast<uint32_t>(entry.data.size()));
            AppendU16(header, static_cast<uint16_t>(entry.name.size()));
            AppendU16(header, 0);           // Extra field length
            header.insert(header.end(), entry.name.begin(), entry.name.end());

            if (!WriteAll(file, header.data(), header.size()) ||
                (!entry.data.empty() && !WriteAll(file, entry.data.data(), entry.data.size()))) {
                ok = false;
                break;
            }
            cursor += static_cast<uint32_t>(header.size() + entry.data.size());
        }

        const uint32_t cdOffset = cursor;
        std::vector<uint8_t> centralDirectory;
        if (ok) {
            for (size_t i = 0; i < entries_.size(); ++i) {
                const Entry& entry = entries_[i];
                AppendU32(centralDirectory, 0x02014B50u); // Central file header
                AppendU16(centralDirectory, 20);
                AppendU16(centralDirectory, 20);
                AppendU16(centralDirectory, 0x0800u);
                AppendU16(centralDirectory, 0);
                AppendU16(centralDirectory, entry.dosTime);
                AppendU16(centralDirectory, entry.dosDate);
                AppendU32(centralDirectory, entry.crc32);
                AppendU32(centralDirectory, static_cast<uint32_t>(entry.data.size()));
                AppendU32(centralDirectory, static_cast<uint32_t>(entry.data.size()));
                AppendU16(centralDirectory, static_cast<uint16_t>(entry.name.size()));
                AppendU16(centralDirectory, 0); // Extra length
                AppendU16(centralDirectory, 0); // Comment length
                AppendU16(centralDirectory, 0); // Disk number start
                AppendU16(centralDirectory, 0); // Internal attrs
                AppendU32(centralDirectory, 0); // External attrs
                AppendU32(centralDirectory, localOffsets[i]);
                centralDirectory.insert(centralDirectory.end(), entry.name.begin(), entry.name.end());
            }

            const uint32_t cdSize = static_cast<uint32_t>(centralDirectory.size());
            std::vector<uint8_t> eocd;
            eocd.reserve(22);
            AppendU32(eocd, 0x06054B50u);
            AppendU16(eocd, 0);
            AppendU16(eocd, 0);
            AppendU16(eocd, static_cast<uint16_t>(entries_.size()));
            AppendU16(eocd, static_cast<uint16_t>(entries_.size()));
            AppendU32(eocd, cdSize);
            AppendU32(eocd, cdOffset);
            AppendU16(eocd, 0);

            if ((!centralDirectory.empty() && !WriteAll(file, centralDirectory.data(), centralDirectory.size())) ||
                !WriteAll(file, eocd.data(), eocd.size())) {
                ok = false;
            }
        }

        if (ok)
            FlushFileBuffers(file);
        CloseHandle(file);

        if (!ok || !MoveFileExW(tempPath.c_str(), destinationPath.c_str(), MOVEFILE_REPLACE_EXISTING)) {
            DeleteFileW(tempPath.c_str());
            return false;
        }
        return true;
    }
}
