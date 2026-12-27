#pragma once
#include <cstddef>
#include <string>

// Shared bounded ASCII field editing for numeric drafts and portable save names.
inline bool editAsciiText(std::string& value, bool& replace, char32_t character,
                          std::size_t limit) {
    if (character != 8 && (character < 32 || character >= 127))
        return false;
    if (replace)
        value.clear();
    if (character == 8) {
        if (!value.empty())
            value.pop_back();
    } else if (value.size() < limit)
        value += static_cast<char>(character);
    replace = false;
    return true;
}
