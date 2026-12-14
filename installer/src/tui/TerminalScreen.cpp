#include "tui/TerminalScreen.h"
#include "platform/Platform.h"

namespace pq::tui {

TerminalScreen::TerminalScreen(int cols, int rows, bool useColor)
    : cols_(cols < 40 ? 40 : cols),
      rows_(rows < 15 ? 15 : rows),
      useColor_(useColor) {}

void TerminalScreen::beginFrame() {
    buf_.str("");
    buf_.clear();
    // DEC synchronized output reduces flicker on modern Windows Terminal & Linux terminals
    buf_ << "\x1b[?2026h\x1b[H";
}

void TerminalScreen::moveTo(int row, int col) {
    if (row < 1) row = 1;
    if (col < 1) col = 1;
    buf_ << "\x1b[" << row << ";" << col << "H";
}

void TerminalScreen::clearToEndOfLine() {
    buf_ << "\x1b[K";
}

void TerminalScreen::setStyle(Color c, bool bold) {
    if (!useColor_) {
        if (c == Color::SelectedBg || c == Color::HeaderBg) {
            buf_ << "\x1b[7m";
        } else if (bold) {
            buf_ << "\x1b[1m";
        }
        return;
    }
    buf_ << "\x1b[";
    if (bold) buf_ << "1;";
    switch (c) {
        case Color::Default: buf_ << "39;49"; break;
        case Color::Accent: buf_ << "36;49"; break;
        case Color::Muted: buf_ << "90;49"; break;
        case Color::Green: buf_ << "32;49"; break;
        case Color::Yellow: buf_ << "33;49"; break;
        case Color::Red: buf_ << "31;49"; break;
        case Color::Cyan: buf_ << "96;49"; break;
        case Color::HeaderBg: buf_ << "97;44"; break;
        case Color::SelectedBg: buf_ << "30;106"; break;
    }
    buf_ << "m";
}

void TerminalScreen::resetStyle() {
    buf_ << "\x1b[0m";
}

void TerminalScreen::writeText(const std::string& text) {
    buf_ << text;
}

void TerminalScreen::writeLineAt(int row, const std::string& text, Color c, bool bold) {
    if (row < 1 || row > rows_) return;
    moveTo(row, 1);
    setStyle(c, bold);
    buf_ << padRight(fitWidth(text, cols_), cols_);
    resetStyle();
}

void TerminalScreen::drawHorizontalRule(int row, char ch) {
    if (row < 1 || row > rows_) return;
    moveTo(row, 1);
    setStyle(Color::Muted, false);
    buf_ << std::string(static_cast<size_t>(cols_), ch);
    resetStyle();
}

void TerminalScreen::flush() {
    buf_ << "\x1b[0m\x1b[?2026l";
    pq::platform::writeStdout(buf_.str());
}

std::string TerminalScreen::fitWidth(const std::string& s, int width) {
    if (width <= 0) return "";
    if (static_cast<int>(s.size()) <= width) return s;
    if (width <= 3) return s.substr(0, static_cast<size_t>(width));
    return s.substr(0, static_cast<size_t>(width - 3)) + "...";
}

std::string TerminalScreen::padRight(const std::string& s, int width) {
    std::string fitted = fitWidth(s, width);
    if (static_cast<int>(fitted.size()) < width) {
        fitted.append(static_cast<size_t>(width - static_cast<int>(fitted.size())), ' ');
    }
    return fitted;
}

} // namespace pq::tui
