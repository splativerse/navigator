// A copy of the prompt in src/apps/ray/terminal.cpp of https://github.com/splativerse/ray,
// so that the two feel the same and neither needs the other.
#include "prompt.h"
#include <algorithm>
#include <initializer_list>
#include <tuple>

namespace {
bool inside(char c) { return (static_cast<unsigned char>(c) & 0xc0) == 0x80; } // a letter that began before
size_t before(const std::string& s, size_t at) {
    if (at) --at;
    while (at && inside(s[at])) --at;
    return at;
}
size_t after(const std::string& s, size_t at) {
    if (at < s.size()) ++at;
    while (at < s.size() && inside(s[at])) ++at;
    return at;
}
// The columns that the letter at a place takes. The C library would need the
// language of the terminal for this. Rare scripts can still be off by one.
size_t columnsAt(const std::string& s, size_t at) {
    const auto lead = static_cast<unsigned char>(s[at]);
    if (lead < 0xc0) return 1;
    char32_t letter = lead & (lead < 0xe0 ? 0x1f : lead < 0xf0 ? 0x0f : 0x07);
    for (size_t i = at + 1; i < after(s, at); ++i) letter = letter << 6 | (s[i] & 0x3f);
    const auto in = [&](std::initializer_list<std::pair<char32_t, char32_t>> ranges) {
        return std::any_of(ranges.begin(), ranges.end(), [&](const auto& r) { return letter >= r.first && letter <= r.second; });
    };
    // Accents and joiners sit on the letter before them.
    if (in({{0x300, 0x36f}, {0x483, 0x489}, {0x591, 0x5bd}, {0x64b, 0x65f}, {0x1ab0, 0x1aff}, {0x1dc0, 0x1dff}, {0x200b, 0x200f}, {0x20d0, 0x20ff}, {0xfe00, 0xfe0f}, {0xfe20, 0xfe2f}}))
        return 0;
    return in({{0x1100, 0x115f}, {0x231a, 0x231b}, {0x2e80, 0x303e}, {0x3041, 0xa4cf}, {0xa960, 0xa97c}, {0xac00, 0xd7a3}, {0xf900, 0xfaff}, {0xfe30, 0xfe6f}, {0xff00, 0xff60}, {0xffe0, 0xffe6}, {0x1f300, 0x1f64f}, {0x1f680, 0x1f6ff}, {0x1f900, 0x1f9ff}, {0x20000, 0x3fffd}}) ? 2 : 1;
}
constexpr size_t longest = 4096;
} // namespace

void Prompt::recall(int step) {
    if (step > 0 ? back >= history.size() : !back) return;
    if (!back) draft = line;
    back = step > 0 ? back + 1 : back - 1;
    line = back ? history[history.size() - back] : draft;
    at = line.size();
}

void Prompt::key(char final, const std::string& number) {
    if (final == 'A') recall(1);
    if (final == 'B') recall(-1);
    if (final == 'C') at = after(line, at);
    if (final == 'D') at = before(line, at);
    if (final == 'H' || (final == '~' && (number == "1" || number == "7"))) at = 0;
    if (final == 'F' || (final == '~' && (number == "4" || number == "8"))) at = line.size();
    if (final == '~' && number == "3") line.erase(at, after(line, at) - at);
}

std::vector<std::string> Prompt::type(const std::string& bytes) {
    std::vector<std::string> done;
    offers.clear();
    for (const char c : bytes) {
        if (c == 3) {
            escape.clear(), line.clear(), draft.clear(), offers.clear(), at = back = 0;
            if (interrupt) interrupt();
            continue;
        }
        if (!escape.empty()) {
            const bool begun = escape.size() > 1;
            if (begun || c == '[' || c == 'O') {
                escape += c;
                // Numbers and marks come first, then one letter ends it.
                if (!begun || (c >= 0x20 && c < 0x40 && escape.size() < 32)) continue;
                key(c, escape.substr(2, escape.find_first_of(";~", 2) - 2));
                escape.clear();
                continue;
            }
            escape.clear(); // that was the Esc key alone, and this is the next key
        }
        switch (c) {
        case 0x1b: escape = c; break;
        case '\r':
        case '\n':
            if (!line.empty() && (history.empty() || history.back() != line)) history.push_back(line);
            done.push_back(std::move(line));
            line.clear(), draft.clear(), at = back = 0;
            break;
        case 0x7f:
        case '\b': {
            const auto start = before(line, at);
            line.erase(start, at - start), at = start;
            break;
        }
        case '\t':
            if (complete && at == line.size()) std::tie(line, offers) = complete(line), at = line.size();
            break;
        case 0x01: at = 0; break;                    // Ctrl+A
        case 0x05: at = line.size(); break;          // Ctrl+E
        case 0x15: line.erase(0, at), at = 0; break; // Ctrl+U
        default: {
            const auto byte = static_cast<unsigned char>(c);
            // Control characters can also come as two bytes, c2 80 to c2 9f.
            if (byte >= 0x80 && byte < 0xa0 && at && line[at - 1] == '\xc2') line.erase(--at, 1);
            else if (byte >= 0x20 && line.size() < longest) line.insert(at++, 1, c);
        }
        }
    }
    return done;
}

std::string Prompt::show(int width, bool color) const {
    const std::string sign = "> ", hint = "type a command, or help";
    const size_t most = size_t(std::max(1, width));
    if (most < 5) return "";
    if (line.empty()) {
        const auto rest = hint.substr(1, most - sign.size() - 1);
        return sign + "\x1b[7m" + hint[0] + "\x1b[0m" + (color ? "\x1b[2m" + rest + "\x1b[0m" : rest);
    }
    // The part around the cursor, which has a place of its own behind the line.
    const size_t room = most - sign.size();
    size_t start = at, end = after(line, at), used = at < line.size() ? std::max<size_t>(1, columnsAt(line, at)) : 1;
    if (used > room) return sign;
    while (start && used + columnsAt(line, before(line, start)) <= room) start = before(line, start), used += columnsAt(line, start);
    while (end < line.size() && used + columnsAt(line, end) <= room) used += columnsAt(line, end), end = after(line, end);
    const auto under = at < line.size() ? line.substr(at, after(line, at) - at) : std::string(" ");
    const auto rest = at < line.size() ? after(line, at) : line.size();
    return sign + line.substr(start, at - start) + "\x1b[7m" + under + "\x1b[0m" + line.substr(rest, end - rest);
}
