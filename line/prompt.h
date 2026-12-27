// A copy of the prompt in src/apps/ray/terminal.h of https://github.com/splativerse/ray.
#pragma once
#include <functional>
#include <string>
#include <utility>
#include <vector>

// The line that somebody types, from the bytes that a terminal sends.
class Prompt {
  public:
    // What Tab makes of the line, and names to show if there are several.
    std::function<std::pair<std::string, std::vector<std::string>>(const std::string&)> complete;
    std::function<void()> interrupt;
    // Returns the lines that Enter ended.
    std::vector<std::string> type(const std::string& bytes);
    std::vector<std::string> offers; // from the last Tab
    // The line with a mark for the cursor, no wider than the terminal.
    std::string show(int width, bool color) const;
    const std::string& text() const { return line; }

  private:
    void key(char final, const std::string& number); // the end of an escape sequence
    void recall(int step);
    std::string line, escape; // escape is a sequence that has only begun
    std::string draft;        // the line that history has covered
    std::vector<std::string> history;
    size_t at = 0, back = 0; // the cursor in bytes, and lines back in history
};
