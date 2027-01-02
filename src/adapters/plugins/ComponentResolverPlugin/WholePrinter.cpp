#include "adapters/plugins/ComponentResolverPlugin/WholePrinter.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <regex>
#include <set>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace {

    // The smallest printer that was looked at has 1,500 parts in 93 MB. Toolheads have
    // up to 1,300 parts, but no frame and no bed.
    constexpr size_t k_leastParts = 1000;
    constexpr size_t k_leastFrameNames = 5;
    constexpr std::uintmax_t k_leastBytes = 20'000'000;

    constexpr size_t k_block = 4'000'000;
    constexpr size_t k_longest = 2000;   // characters of one line of the file that are looked at

    class Evidence
    {
    public:
        void addParts(size_t count) { m_parts += count; }

        void addName(const std::string& name)
        {
            if (!m_names.insert(name).second) return;
            static const std::regex frame("(^|[^0-9])(1515|2020|2040|3030)([^0-9]|$)|extrusion", std::regex::icase);
            static const std::regex bed("(^|[^a-z])(bed|heater|build[ _-]?plate)", std::regex::icase);
            if (std::regex_search(name, frame)) ++m_frame;
            if (std::regex_search(name, bed)) m_hasBed = true;
        }

        bool isPrinter() const { return m_parts >= k_leastParts && m_frame >= k_leastFrameNames && m_hasBed; }

    private:
        size_t m_parts = 0, m_frame = 0;
        bool m_hasBed = false;
        std::set<std::string> m_names;
    };

    // The text between the next two quotes, and `text` goes on after them.
    std::string nextQuoted(std::string_view& text)
    {
        const size_t from = text.find('\'');
        const size_t to = from == text.npos ? from : text.find('\'', from + 1);
        if (to == text.npos) return {};
        std::string quoted(text.substr(from + 1, to - from - 1));
        text.remove_prefix(to + 1);
        return quoted;
    }

    // What starts before `end` in the text. The rest is there to finish it.
    void look(std::string_view text, size_t end, Evidence& evidence)
    {
        constexpr std::string_view product = "PRODUCT", use = "NEXT_ASSEMBLY_USAGE_OCCURRENCE";
        size_t uses = 0;
        for (size_t at = text.find(use); at < end; at = text.find(use, at + use.size())) ++uses;
        evidence.addParts(uses);

        for (size_t at = text.find(product); at < end; at = text.find(product, at + product.size()))
        {
            // Not PRODUCT_DEFINITION or SHAPE_OF_PRODUCT.
            if (at > 0 && (std::isalpha(static_cast<unsigned char>(text[at - 1])) || text[at - 1] == '_')) continue;
            std::string_view rest = text.substr(at + product.size(), k_longest);
            const size_t open = rest.find_first_not_of(" \r\n");
            if (open == rest.npos || rest[open] != '(') continue;
            const std::string id = nextQuoted(rest), name = nextQuoted(rest);
            evidence.addName(name.empty() ? id : name);
        }
    }

}

bool resolver::isWholePrinter(const std::filesystem::path& stepFile)
{
    std::error_code error;
    const std::uintmax_t size = std::filesystem::file_size(stepFile, error);
    if (error || size < k_leastBytes) return false;

    std::ifstream file(stepFile, std::ios::binary);
    Evidence evidence;
    std::vector<char> text(k_block + k_longest);
    size_t kept = 0;   // of the block before
    while (file)
    {
        file.read(text.data() + kept, static_cast<std::streamsize>(text.size() - kept));
        const size_t length = kept + static_cast<size_t>(file.gcount());
        const size_t end = file ? length - k_longest : length;
        look(std::string_view(text.data(), length), end, evidence);
        if (evidence.isPrinter()) return true;
        std::copy(text.begin() + end, text.begin() + length, text.begin());
        kept = length - end;
    }
    return false;
}

bool resolver::isWholePrinter(const domain::v1::ComponentFile& file)
{
    if (file.parts.size() < k_leastParts) return false;
    Evidence evidence;
    evidence.addParts(file.parts.size());
    for (const auto& part : file.parts) evidence.addName(part.name);
    return evidence.isPrinter();
}
