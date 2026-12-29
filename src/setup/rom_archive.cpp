#include "setup/rom_archive.hpp"

#include <archive.h>
#include <archive_entry.h>

#include <array>
#include <fstream>
#include <memory>

namespace ws {

namespace {

// Limits against archives made to never end.
constexpr std::uintmax_t kLargestArchive = 256ULL * 1024 * 1024;
constexpr int kMostEntries = 10000;

struct Closer {
    void operator()(archive* reader) const { archive_read_free(reader); }
};

RomFile none(const char* why) { return {{}, why}; }

}  // namespace

RomFile read_rom(const std::filesystem::path& path) {
    std::error_code error;
    const std::uintmax_t size = std::filesystem::file_size(path, error);
    if (error) return none("THE FILE CANNOT BE READ");
    if (size == kRomBytes) {
        RomFile rom{std::vector<uint8_t>(kRomBytes), {}};
        std::ifstream file(path, std::ios::binary);
        if (!file.read(reinterpret_cast<char*>(rom.data.data()), static_cast<std::streamsize>(kRomBytes)))
            return none("THE FILE CANNOT BE READ");
        return rom;
    }
    if (size > kLargestArchive) return none("THE FILE IS FAR TOO LARGE");

    const std::unique_ptr<archive, Closer> reader(archive_read_new());
    for (const auto support : {archive_read_support_format_zip, archive_read_support_format_rar,
                               archive_read_support_format_rar5, archive_read_support_format_7zip,
                               archive_read_support_format_tar, archive_read_support_format_gnutar,
                               archive_read_support_format_raw,  // a lone compressed file
                               archive_read_support_filter_gzip, archive_read_support_filter_bzip2,
                               archive_read_support_filter_xz})
        support(reader.get());
    constexpr std::size_t kBlock = 64 * 1024;
#ifdef _WIN32
    const int opened = archive_read_open_filename_w(reader.get(), path.c_str(), kBlock);
#else
    const int opened = archive_read_open_filename(reader.get(), path.c_str(), kBlock);
#endif
    if (opened != ARCHIVE_OK) return none("THIS IS NOT A ROM OR AN ARCHIVE");

    archive_entry* entry = nullptr;
    std::array<uint8_t, kBlock> block{};
    for (int count = 0; count < kMostEntries; ++count) {
        const int next = archive_read_next_header(reader.get(), &entry);
        if (next == ARCHIVE_EOF) break;
        if (next < ARCHIVE_WARN) return none("THE ARCHIVE IS DAMAGED");
        if (archive_entry_filetype(entry) != AE_IFREG) continue;
        if (archive_entry_is_encrypted(entry) != 0) return none("THE ARCHIVE HAS A PASSWORD: UNPACK IT FIRST");
        if (archive_entry_size_is_set(entry) != 0 && archive_entry_size(entry) != static_cast<la_int64_t>(kRomBytes))
            continue;
        std::vector<uint8_t> data;
        while (data.size() <= kRomBytes) {
            const la_ssize_t got = archive_read_data(reader.get(), block.data(), block.size());
            if (got < 0) return none("THE ARCHIVE CANNOT BE UNPACKED");
            if (got == 0) break;
            data.insert(data.end(), block.begin(), block.begin() + got);
        }
        if (data.size() == kRomBytes) return {std::move(data), {}};
    }
    return none("THERE IS NO ROM OF THE RIGHT SIZE IN THIS FILE");
}

}  // namespace ws
