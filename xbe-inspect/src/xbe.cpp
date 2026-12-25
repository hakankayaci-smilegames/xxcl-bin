#include "xbe.hpp"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string_view>
#include <strings.h>

namespace xbe {
namespace {

// Certificate names occupy 40 UTF-16 code units and may lack a terminator.
// Keep both SDL titles and --title output on a single UTF-8 line.
std::string title_text(std::u16string_view text) {
    std::string result;
    for (size_t i = 0; i < text.size() && text[i]; ++i) {
        uint32_t ch = text[i];
        if (ch >= 0xD800 && ch <= 0xDBFF && i + 1 < text.size() &&
            text[i + 1] >= 0xDC00 && text[i + 1] <= 0xDFFF) {
            ch = 0x10000 + ((ch - 0xD800) << 10) + (text[++i] - 0xDC00);
        } else if (ch >= 0xD800 && ch <= 0xDFFF) {
            ch = 0xFFFD;
        }
        if (ch <= 0x20 || (ch >= 0x7F && ch <= 0xA0) || ch == 0x2028 || ch == 0x2029) {
            if (!result.empty() && result.back() != ' ') result += ' ';
            continue;
        }
        if (ch < 0x80) {
            result += static_cast<char>(ch);
            continue;
        }
        if (ch < 0x800) {
            result += static_cast<char>(0xC0 | (ch >> 6));
        } else {
            if (ch < 0x10000) {
                result += static_cast<char>(0xE0 | (ch >> 12));
            } else {
                result += static_cast<char>(0xF0 | (ch >> 18));
                result += static_cast<char>(0x80 | ((ch >> 12) & 63));
            }
            result += static_cast<char>(0x80 | ((ch >> 6) & 63));
        }
        result += static_cast<char>(0x80 | (ch & 63));
    }
    if (!result.empty() && result.back() == ' ') result.pop_back();
    return result;
}

// The uninitialized tail of a section exists in memory only.
struct FileRange {
    uint32_t offset;
    uint32_t size;
};

bool contains(uint32_t base, uint32_t size, uint32_t address, uint32_t count = 1) {
    return address >= base && count <= size && address - base <= size - count;
}

std::optional<FileRange> file_range(const ParseResult& image, uint32_t va) {
    const auto range = [va](uint32_t start, uint32_t length, uint32_t offset) {
        const auto delta = va - start;
        return FileRange{offset + delta, length - delta};
    };
    if (contains(image.base_address, image.header_size, va))
        return range(image.base_address, image.header_size, 0);
    for (const auto& section : image.sections) {
        const auto size = std::min(section.virtual_size, section.raw_size);
        if (contains(section.virtual_address, size, va))
            return range(section.virtual_address, size, section.raw_address);
    }
    return {};
}

bool load_thunks(std::ifstream& file, ParseResult& image) {
    const auto raw = image.kernel_thunk_address_raw;
    if (raw == 0) return true; // standalone image without kernel imports
    for (const auto address : {raw ^ 0x5B6D40B6u, raw ^ 0xEFB1F152u, raw}) {
        const auto range = file_range(image, address);
        if (!range || (address & 3)) continue;
        file.clear();
        file.seekg(range->offset);
        image.kernel_imports.clear();
        for (size_t i = 0; i < range->size / sizeof(uint32_t); ++i) {
            uint32_t value;
            if (!file.read(reinterpret_cast<char*>(&value), sizeof(value))) return false;
            if (!value) {
                image.kernel_thunk_address = address;
                return true;
            }
            if (!(value & 0x80000000u) || !(value & 0x7FFFFFFFu)) break;
            image.kernel_imports.push_back(value & 0x7FFFFFFFu);
        }
    }
    return false;
}

} // namespace

ParseResult parse_file(const std::string& filepath) {
    ParseResult image{};
    const auto fail = [](const std::string& message) {
        ParseResult result{};
        result.error_message = message;
        return result;
    };
    std::ifstream file(filepath, std::ios::binary | std::ios::ate);
    if (!file) return fail("Dosya acilamadi: " + filepath);
    const auto length = file.tellg();
    file.seekg(0);
    Header header{};
    if (!file.read(reinterpret_cast<char*>(&header), sizeof(header)) || header.magic != MAGIC_XBEH)
        return fail("Gecersiz XBE basligi.");
    if (header.sizeof_headers < sizeof(Header) || header.sizeof_headers > header.sizeof_image ||
        header.sizeof_headers > length || header.sizeof_image > UINT32_MAX - header.base_address)
        return fail("Gecersiz XBE boyutlari.");
    image.base_address = header.base_address;
    image.header_size = header.sizeof_headers;
    image.image_size = header.sizeof_image;
    image.entry_point_raw = header.entry_point;
    image.entry_point_retail = header.entry_point ^ ENTRY_POINT_RETAIL_KEY;
    image.entry_point_debug = header.entry_point ^ ENTRY_POINT_DEBUG_KEY;
    image.kernel_thunk_address_raw = header.kernel_image_thunk_address;

    if (header.number_of_sections > header.sizeof_headers / sizeof(SectionHeader) ||
        !contains(image.base_address, image.header_size, header.section_headers_address,
                  header.number_of_sections * sizeof(SectionHeader)))
        return fail("Bolum tablosu XBE basligi disinda.");
    std::vector<SectionHeader> sections(header.number_of_sections);
    file.seekg(header.section_headers_address - image.base_address);
    if (!file.read(reinterpret_cast<char*>(sections.data()), sections.size() * sizeof(SectionHeader)))
        return fail("Bolum tablosu okunamadi.");
    for (const auto& section : sections) {
        if (!contains(image.base_address, image.image_size, section.virtual_address, section.virtual_size) ||
            uint64_t{section.raw_address} + section.raw_size > static_cast<uint64_t>(length))
            return fail("Bolum sinirlari gecersiz.");
        image.sections.push_back({{}, section.virtual_address, section.virtual_size,
                                  section.raw_address, section.raw_size});
    }

    for (size_t i = 0; i < sections.size(); ++i) {
        auto& name = image.sections[i].name;
        if (auto range = file_range(image, sections[i].section_name_address)) {
            file.clear();
            file.seekg(range->offset);
            char ch;
            while (name.size() < std::min(255u, range->size) && file.get(ch) && ch) name += ch;
        }
        if (name.empty()) name = "<Bilinmiyor>";
    }
    if (const auto cert = file_range(image, header.certificate_address);
        cert && cert->size >= offsetof(Certificate, title_name) + sizeof(Certificate::title_name)) {
        char16_t title[40]{};
        file.clear();
        file.seekg(cert->offset + offsetof(Certificate, title_name));
        if (!file.read(reinterpret_cast<char*>(title), sizeof(title))) return fail("Sertifika okunamadi.");
        image.title_name = title_text({title, std::size(title)});
    }

    const auto is_code = [&](uint32_t va) {
        return std::any_of(image.sections.begin(), image.sections.end(), [va](const SectionInfo& s) {
            return contains(s.virtual_address, std::min(s.virtual_size, s.raw_size), va);
        });
    };
    for (auto entry : {image.entry_point_retail, image.entry_point_debug, image.entry_point_raw}) {
        if (is_code(entry)) {
            image.entry_point = entry;
            break;
        }
    }
    if (!load_thunks(file, image)) return fail("Cekirdek cagri tablosu gecersiz veya eksik.");
    image.valid = true;
    return image;
}

std::string display_title(const ParseResult& image, const std::string& filepath) {
    if (!image.title_name.empty()) return image.title_name;
    const std::filesystem::path path(filepath);
    auto name = path.stem();
    if (strcasecmp(path.filename().c_str(), "default.xbe") == 0) {
        std::error_code error;
        const auto parent = std::filesystem::absolute(path, error).lexically_normal().parent_path();
        if (!error && parent.has_filename()) name = parent.filename();
    }
    try {
        if (auto title = title_text(name.u16string()); !title.empty()) return title;
    } catch (const std::filesystem::filesystem_error&) {
        // Linux paths can contain bytes that are not UTF-8.
    }
    return "XBE";
}

} // namespace xbe
