#pragma once

#include <sstream>
#include <string>

namespace pq::tui {

enum class Color {
    Default,
    Accent,
    Muted,
    Green,
    Yellow,
    Red,
    Cyan,
    HeaderBg,
    SelectedBg
};

class TerminalScreen {
public:
    TerminalScreen(int cols, int rows, bool useColor);

    int cols() const {
        return cols_;
    }
    int rows() const {
        return rows_;
    }

    void beginFrame();
    void moveTo(int row, int col);
    void clearToEndOfLine();
    void setStyle(Color c, bool bold = false);
    void resetStyle();
    void writeText(const std::string& text);
    void writeLineAt(int row, const std::string& text, Color c = Color::Default, bool bold = false);
    void drawHorizontalRule(int row, char ch = '-');
    void flush();

    static std::string fitWidth(const std::string& s, int width);
    static std::string padRight(const std::string& s, int width);

private:
    int cols_;
    int rows_;
    bool useColor_;
    std::ostringstream buf_;
};

} // namespace pq::tui
