#pragma once

#include "engine/terminal_engine.h"

#include <QVector>
#include <vterm.h>

#include <deque>

namespace terminal {

class VTermEngine final : public TerminalEngine {
public:
    explicit VTermEngine(int rows = 24, int cols = 80, int maxScrollback = 10000);
    ~VTermEngine() override;

    VTermEngine(const VTermEngine &) = delete;
    VTermEngine &operator=(const VTermEngine &) = delete;

    void resize(int rows, int cols) override;
    int rows() const override { return m_rows; }
    int cols() const override { return m_cols; }

    void feed(const QByteArray &data) override;
    void sendUnicode(uint32_t codepoint, int mods) override;
    void sendKey(SpecialKey key, int mods) override;
    void sendPaste(const QString &text) override;

    void reset() override;
    void clearScrollback() override;
    int scrollbackCount() const override { return static_cast<int>(m_scrollback.size()); }
    bool inAltScreen() const override { return m_altScreen; }

    TermCell cellAt(int virtualRow, int col) const override;
    CursorState cursor() const override { return m_cursor; }
    QString title() const override { return m_title; }

    QString extractText(int startRow, int startCol, int endRow, int endCol) const override;

    void setOutputCallback(std::function<void(const QByteArray &)> cb) override;
    void setDirtyCallback(std::function<void()> cb) override;
    void setTitleCallback(std::function<void(const QString &)> cb) override;
    void setBellCallback(std::function<void()> cb) override;

    // Internal callbacks invoked by libvterm C trampolines.
    void handleOutput(const char *bytes, size_t len);
    void handleDamage();
    void handleMoveCursor(int row, int col, bool visible);
    void handleTitleChunk(const QString &chunk, bool initial, bool finalChunk);
    void handleTitle(const QString &rawTitle);
    void handleCursorShape(CursorState::Shape shape);
    void handleCursorVisible(bool visible);
    void handleAltScreen(bool active);
    void handleBell();
    void handlePushScrollback(int cols, const VTermScreenCell *cells);
    int handlePopScrollback(int cols, VTermScreenCell *cells);

private:
    static TermCell convertCell(const VTermScreenCell &src);
    static QString sanitizeTitle(const QString &raw);

    VTerm *m_vterm = nullptr;
    VTermScreen *m_screen = nullptr;

    int m_rows = 24;
    int m_cols = 80;
    int m_maxScrollback = 10000;
    bool m_altScreen = false;

    CursorState m_cursor;
    QString m_title;
    QString m_titleBuffer;
    std::deque<QVector<TermCell>> m_scrollback;

    std::function<void(const QByteArray &)> m_outputCb;
    std::function<void()> m_dirtyCb;
    std::function<void(const QString &)> m_titleCb;
    std::function<void()> m_bellCb;
};

} // namespace terminal
