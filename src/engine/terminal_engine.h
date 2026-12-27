#pragma once

#include <QByteArray>
#include <QString>

#include <cstdint>
#include <functional>

namespace terminal {

struct TermColor {
    enum class Kind : uint8_t {
        DefaultFg,
        DefaultBg,
        Indexed,
        Rgb,
    };

    Kind kind = Kind::DefaultFg;
    uint8_t index = 0;
    uint8_t r = 0;
    uint8_t g = 0;
    uint8_t b = 0;
};

struct TermCell {
    QString text;
    TermColor fg{TermColor::Kind::DefaultFg, 0, 0, 0, 0};
    TermColor bg{TermColor::Kind::DefaultBg, 0, 0, 0, 0};
    uint8_t width = 1; // 1 normal, 2 wide glyph, 0 continuation cell
    bool bold = false;
    bool italic = false;
    bool underline = false;
    bool strike = false;
    bool reverse = false;
};

struct CursorState {
    enum class Shape : uint8_t {
        Block,
        Underline,
        Bar,
    };

    int row = 0;
    int col = 0;
    bool visible = true;
    Shape shape = Shape::Block;
};

enum KeyMod : int {
    ModNone  = 0,
    ModShift = 1 << 0,
    ModAlt   = 1 << 1,
    ModCtrl  = 1 << 2,
};

enum class SpecialKey {
    Enter,
    Tab,
    Backspace,
    Escape,
    Up,
    Down,
    Left,
    Right,
    Insert,
    Delete,
    Home,
    End,
    PageUp,
    PageDown,
    F1, F2, F3, F4, F5, F6, F7, F8, F9, F10, F11, F12,
};

// Backend-agnostic terminal emulation interface. Implemented by VTermEngine
// today, and designed so alternative VT engines (e.g. libghostty-vt) can be
// plugged in without changing PTY handling or the Qt Quick UI.
class TerminalEngine {
public:
    virtual ~TerminalEngine() = default;

    virtual void resize(int rows, int cols) = 0;
    virtual int rows() const = 0;
    virtual int cols() const = 0;

    virtual void feed(const QByteArray &data) = 0;
    virtual void sendUnicode(uint32_t codepoint, int mods) = 0;
    virtual void sendKey(SpecialKey key, int mods) = 0;
    virtual void sendPaste(const QString &text) = 0;

    virtual void reset() = 0;
    virtual void clearScrollback() = 0;
    virtual int scrollbackCount() const = 0;
    virtual bool inAltScreen() const = 0;

    // Unified row index: [0 .. scrollbackCount()-1] is scrollback history,
    // [scrollbackCount() .. scrollbackCount()+rows()-1] is the live screen.
    virtual TermCell cellAt(int virtualRow, int col) const = 0;
    virtual CursorState cursor() const = 0;
    virtual QString title() const = 0;

    virtual QString extractText(int startRow, int startCol, int endRow, int endCol) const = 0;

    virtual void setOutputCallback(std::function<void(const QByteArray &)> cb) = 0;
    virtual void setDirtyCallback(std::function<void()> cb) = 0;
    virtual void setTitleCallback(std::function<void(const QString &)> cb) = 0;
    virtual void setBellCallback(std::function<void()> cb) = 0;
};

} // namespace terminal
