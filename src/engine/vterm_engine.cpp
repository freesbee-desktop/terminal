#include "engine/vterm_engine.h"

#include <vterm.h>

#include <algorithm>
#include <cstring>

namespace terminal {

namespace {

constexpr int kMaxTitleChars = 200;
constexpr qsizetype kMaxPasteChars = 1024 * 1024; // 1 MiB

VTermModifier toVTermMod(int mods)
{
    int out = VTERM_MOD_NONE;
    if (mods & ModShift) out |= VTERM_MOD_SHIFT;
    if (mods & ModAlt)   out |= VTERM_MOD_ALT;
    if (mods & ModCtrl)  out |= VTERM_MOD_CTRL;
    return static_cast<VTermModifier>(out);
}

VTermKey toVTermKey(SpecialKey key)
{
    switch (key) {
    case SpecialKey::Enter:     return VTERM_KEY_ENTER;
    case SpecialKey::Tab:       return VTERM_KEY_TAB;
    case SpecialKey::Backspace: return VTERM_KEY_BACKSPACE;
    case SpecialKey::Escape:    return VTERM_KEY_ESCAPE;
    case SpecialKey::Up:        return VTERM_KEY_UP;
    case SpecialKey::Down:      return VTERM_KEY_DOWN;
    case SpecialKey::Left:      return VTERM_KEY_LEFT;
    case SpecialKey::Right:     return VTERM_KEY_RIGHT;
    case SpecialKey::Insert:    return VTERM_KEY_INS;
    case SpecialKey::Delete:    return VTERM_KEY_DEL;
    case SpecialKey::Home:      return VTERM_KEY_HOME;
    case SpecialKey::End:       return VTERM_KEY_END;
    case SpecialKey::PageUp:    return VTERM_KEY_PAGEUP;
    case SpecialKey::PageDown:  return VTERM_KEY_PAGEDOWN;
    case SpecialKey::F1:        return static_cast<VTermKey>(VTERM_KEY_FUNCTION_0 + 1);
    case SpecialKey::F2:        return static_cast<VTermKey>(VTERM_KEY_FUNCTION_0 + 2);
    case SpecialKey::F3:        return static_cast<VTermKey>(VTERM_KEY_FUNCTION_0 + 3);
    case SpecialKey::F4:        return static_cast<VTermKey>(VTERM_KEY_FUNCTION_0 + 4);
    case SpecialKey::F5:        return static_cast<VTermKey>(VTERM_KEY_FUNCTION_0 + 5);
    case SpecialKey::F6:        return static_cast<VTermKey>(VTERM_KEY_FUNCTION_0 + 6);
    case SpecialKey::F7:        return static_cast<VTermKey>(VTERM_KEY_FUNCTION_0 + 7);
    case SpecialKey::F8:        return static_cast<VTermKey>(VTERM_KEY_FUNCTION_0 + 8);
    case SpecialKey::F9:        return static_cast<VTermKey>(VTERM_KEY_FUNCTION_0 + 9);
    case SpecialKey::F10:       return static_cast<VTermKey>(VTERM_KEY_FUNCTION_0 + 10);
    case SpecialKey::F11:       return static_cast<VTermKey>(VTERM_KEY_FUNCTION_0 + 11);
    case SpecialKey::F12:       return static_cast<VTermKey>(VTERM_KEY_FUNCTION_0 + 12);
    }
    return VTERM_KEY_NONE;
}

TermColor convertColor(const VTermColor &col, bool isForeground)
{
    TermColor out;
    if (VTERM_COLOR_IS_DEFAULT_FG(&col)) {
        out.kind = TermColor::Kind::DefaultFg;
        return out;
    }
    if (VTERM_COLOR_IS_DEFAULT_BG(&col)) {
        out.kind = TermColor::Kind::DefaultBg;
        return out;
    }
    if (VTERM_COLOR_IS_INDEXED(&col)) {
        out.kind = TermColor::Kind::Indexed;
        out.index = col.indexed.idx;
        return out;
    }
    if (VTERM_COLOR_IS_RGB(&col)) {
        out.kind = TermColor::Kind::Rgb;
        out.r = col.rgb.red;
        out.g = col.rgb.green;
        out.b = col.rgb.blue;
        return out;
    }
    out.kind = isForeground ? TermColor::Kind::DefaultFg : TermColor::Kind::DefaultBg;
    return out;
}

// C callback trampolines for libvterm
void cbOutput(const char *s, size_t len, void *user)
{
    static_cast<VTermEngine *>(user)->handleOutput(s, len);
}

int cbDamage(VTermRect, void *user)
{
    static_cast<VTermEngine *>(user)->handleDamage();
    return 1;
}

int cbMoveCursor(VTermPos pos, VTermPos, int visible, void *user)
{
    static_cast<VTermEngine *>(user)->handleMoveCursor(pos.row, pos.col, visible != 0);
    return 1;
}

int cbSetTermProp(VTermProp prop, VTermValue *val, void *user)
{
    auto *engine = static_cast<VTermEngine *>(user);
    switch (prop) {
    case VTERM_PROP_TITLE: {
        const QString chunk = QString::fromUtf8(val->string.str, static_cast<qsizetype>(val->string.len));
        engine->handleTitleChunk(chunk, val->string.initial != 0, val->string.final != 0);
        return 1;
    }
    case VTERM_PROP_CURSORVISIBLE:
        engine->handleCursorVisible(val->boolean != 0);
        return 1;
    case VTERM_PROP_CURSORSHAPE:
        switch (val->number) {
        case VTERM_PROP_CURSORSHAPE_UNDERLINE:
            engine->handleCursorShape(CursorState::Shape::Underline);
            break;
        case VTERM_PROP_CURSORSHAPE_BAR_LEFT:
            engine->handleCursorShape(CursorState::Shape::Bar);
            break;
        default:
            engine->handleCursorShape(CursorState::Shape::Block);
            break;
        }
        return 1;
    case VTERM_PROP_ALTSCREEN:
        engine->handleAltScreen(val->boolean != 0);
        return 1;
    default:
        return 0;
    }
}

int cbBell(void *user)
{
    static_cast<VTermEngine *>(user)->handleBell();
    return 1;
}

int cbSbPushLine(int cols, const VTermScreenCell *cells, void *user)
{
    static_cast<VTermEngine *>(user)->handlePushScrollback(cols, cells);
    return 1;
}

int cbSbPopLine(int cols, VTermScreenCell *cells, void *user)
{
    return static_cast<VTermEngine *>(user)->handlePopScrollback(cols, cells);
}

const VTermScreenCallbacks kScreenCallbacks = {
    /* damage      */ cbDamage,
    /* moverect    */ nullptr,
    /* movecursor  */ cbMoveCursor,
    /* settermprop */ cbSetTermProp,
    /* bell        */ cbBell,
    /* resize      */ nullptr,
    /* sb_pushline */ cbSbPushLine,
    /* sb_popline  */ cbSbPopLine,
    /* sb_clear    */ nullptr,
};

} // namespace

VTermEngine::VTermEngine(int rows, int cols, int maxScrollback)
    : m_rows(std::max(1, rows))
    , m_cols(std::max(1, cols))
    , m_maxScrollback(std::max(0, maxScrollback))
{
    m_vterm = vterm_new(m_rows, m_cols);
    vterm_set_utf8(m_vterm, 1);
    vterm_output_set_callback(m_vterm, cbOutput, this);

    VTermState *state = vterm_obtain_state(m_vterm);
    VTermColor defFg{};
    VTermColor defBg{};
    vterm_color_rgb(&defFg, 0xEE, 0xF1, 0xF4);
    vterm_color_rgb(&defBg, 0x0E, 0x1A, 0x27);
    vterm_state_set_default_colors(state, &defFg, &defBg);

    m_screen = vterm_obtain_screen(m_vterm);
    vterm_screen_set_callbacks(m_screen, &kScreenCallbacks, this);
    vterm_screen_enable_altscreen(m_screen, 1);
    vterm_screen_set_damage_merge(m_screen, VTERM_DAMAGE_SCROLL);
    vterm_screen_reset(m_screen, 1);
}

VTermEngine::~VTermEngine()
{
    if (m_vterm)
        vterm_free(m_vterm);
}

void VTermEngine::resize(int rows, int cols)
{
    rows = std::max(1, rows);
    cols = std::max(1, cols);
    if (rows == m_rows && cols == m_cols)
        return;

    m_rows = rows;
    m_cols = cols;
    vterm_set_size(m_vterm, m_rows, m_cols);
    vterm_screen_flush_damage(m_screen);
    if (m_dirtyCb)
        m_dirtyCb();
}

void VTermEngine::feed(const QByteArray &data)
{
    if (data.isEmpty())
        return;
    vterm_input_write(m_vterm, data.constData(), static_cast<size_t>(data.size()));
    vterm_screen_flush_damage(m_screen);
}

void VTermEngine::sendUnicode(uint32_t codepoint, int mods)
{
    vterm_keyboard_unichar(m_vterm, codepoint, toVTermMod(mods));
}

void VTermEngine::sendKey(SpecialKey key, int mods)
{
    vterm_keyboard_key(m_vterm, toVTermKey(key), toVTermMod(mods));
}

void VTermEngine::sendPaste(const QString &text)
{
    if (text.isEmpty())
        return;

    // Strip ESC (0x1B) and C1 CSI (0x9B) so pasted content cannot break out of
    // bracketed paste mode (\x1b[201~) or inject terminal escape sequences.
    QString sanitized;
    const qsizetype limit = std::min<qsizetype>(text.size(), kMaxPasteChars);
    sanitized.reserve(limit);
    for (qsizetype i = 0; i < limit; ++i) {
        const QChar ch = text.at(i);
        const ushort u = ch.unicode();
        if (u == 0x1B || u == 0x9B)
            continue;
        if (ch == QLatin1Char('\r')) {
            if (i + 1 < limit && text.at(i + 1) == QLatin1Char('\n'))
                ++i;
            sanitized.append(QLatin1Char('\r'));
        } else if (ch == QLatin1Char('\n')) {
            sanitized.append(QLatin1Char('\r'));
        } else {
            sanitized.append(ch);
        }
    }

    if (sanitized.isEmpty())
        return;

    vterm_keyboard_start_paste(m_vterm);
    const QByteArray utf8 = sanitized.toUtf8();
    if (m_outputCb && !utf8.isEmpty())
        m_outputCb(utf8);
    vterm_keyboard_end_paste(m_vterm);
}

void VTermEngine::reset()
{
    m_scrollback.clear();
    vterm_screen_reset(m_screen, 1);
    if (m_dirtyCb)
        m_dirtyCb();
}

void VTermEngine::clearScrollback()
{
    m_scrollback.clear();
    if (m_dirtyCb)
        m_dirtyCb();
}

TermCell VTermEngine::convertCell(const VTermScreenCell &src)
{
    TermCell out;
    out.width = static_cast<uint8_t>(src.width);
    out.fg = convertColor(src.fg, true);
    out.bg = convertColor(src.bg, false);
    out.bold = src.attrs.bold != 0;
    out.italic = src.attrs.italic != 0;
    out.underline = src.attrs.underline != 0;
    out.strike = src.attrs.strike != 0;
    out.reverse = src.attrs.reverse != 0;

    if (src.chars[0] != 0) {
        QString text;
        for (int i = 0; i < VTERM_MAX_CHARS_PER_CELL && src.chars[i] != 0; ++i) {
            const uint32_t cp = src.chars[i];
            if (cp <= 0xFFFF) {
                text.append(QChar(static_cast<char16_t>(cp)));
            } else {
                const char32_t u32 = cp;
                text.append(QString::fromUcs4(&u32, 1));
            }
        }
        out.text = std::move(text);
    }
    return out;
}

TermCell VTermEngine::cellAt(int virtualRow, int col) const
{
    if (col < 0)
        return {};

    const int sbSize = static_cast<int>(m_scrollback.size());
    if (virtualRow < 0)
        return {};

    if (virtualRow < sbSize) {
        const auto &line = m_scrollback[static_cast<size_t>(virtualRow)];
        return (col < line.size()) ? line.at(col) : TermCell{};
    }

    const int screenRow = virtualRow - sbSize;
    if (screenRow < 0 || screenRow >= m_rows || col >= m_cols)
        return {};

    VTermScreenCell raw{};
    const VTermPos pos{screenRow, col};
    if (vterm_screen_get_cell(m_screen, pos, &raw) == 0)
        return {};
    return convertCell(raw);
}

QString VTermEngine::extractText(int startRow, int startCol, int endRow, int endCol) const
{
    const int totalRows = static_cast<int>(m_scrollback.size()) + m_rows;
    if (totalRows <= 0 || m_cols <= 0)
        return {};

    if (startRow > endRow || (startRow == endRow && startCol > endCol)) {
        std::swap(startRow, endRow);
        std::swap(startCol, endCol);
    }

    startRow = std::clamp(startRow, 0, totalRows - 1);
    endRow = std::clamp(endRow, 0, totalRows - 1);
    startCol = std::clamp(startCol, 0, m_cols - 1);
    endCol = std::clamp(endCol, 0, m_cols - 1);

    QString out;
    for (int r = startRow; r <= endRow; ++r) {
        const int c0 = (r == startRow) ? startCol : 0;
        const int c1 = (r == endRow) ? endCol : (m_cols - 1);
        QString line;
        for (int c = c0; c <= c1; ++c) {
            const TermCell cell = cellAt(r, c);
            if (cell.width == 0)
                continue;
            line.append(cell.text.isEmpty() ? QStringLiteral(" ") : cell.text);
        }
        // Trim trailing whitespace on each line.
        while (!line.isEmpty() && line.back() == QLatin1Char(' '))
            line.chop(1);
        out.append(line);
        if (r < endRow)
            out.append(QLatin1Char('\n'));
    }
    return out;
}

QString VTermEngine::sanitizeTitle(const QString &raw)
{
    QString clean;
    clean.reserve(std::min<qsizetype>(raw.size(), kMaxTitleChars));
    for (const QChar ch : raw) {
        if (clean.size() >= kMaxTitleChars)
            break;
        if (ch.category() == QChar::Other_Control)
            continue;
        clean.append(ch);
    }
    return clean.trimmed();
}

void VTermEngine::setOutputCallback(std::function<void(const QByteArray &)> cb) { m_outputCb = std::move(cb); }
void VTermEngine::setDirtyCallback(std::function<void()> cb) { m_dirtyCb = std::move(cb); }
void VTermEngine::setTitleCallback(std::function<void(const QString &)> cb) { m_titleCb = std::move(cb); }
void VTermEngine::setBellCallback(std::function<void()> cb) { m_bellCb = std::move(cb); }

void VTermEngine::handleOutput(const char *bytes, size_t len)
{
    if (m_outputCb && len > 0)
        m_outputCb(QByteArray(bytes, static_cast<qsizetype>(len)));
}

void VTermEngine::handleDamage()
{
    if (m_dirtyCb)
        m_dirtyCb();
}

void VTermEngine::handleMoveCursor(int row, int col, bool visible)
{
    m_cursor.row = row;
    m_cursor.col = col;
    m_cursor.visible = visible;
    if (m_dirtyCb)
        m_dirtyCb();
}

void VTermEngine::handleTitleChunk(const QString &chunk, bool initial, bool finalChunk)
{
    if (initial && finalChunk) {
        m_titleBuffer.clear();
        handleTitle(chunk);
        return;
    }
    if (initial)
        m_titleBuffer.clear();
    if (m_titleBuffer.size() < kMaxTitleChars * 2)
        m_titleBuffer.append(chunk);
    if (finalChunk) {
        const QString full = m_titleBuffer;
        m_titleBuffer.clear();
        handleTitle(full);
    }
}

void VTermEngine::handleTitle(const QString &rawTitle)
{
    const QString sanitized = sanitizeTitle(rawTitle);
    if (sanitized == m_title)
        return;
    m_title = sanitized;
    if (m_titleCb)
        m_titleCb(m_title);
}

void VTermEngine::handleCursorShape(CursorState::Shape shape)
{
    m_cursor.shape = shape;
    if (m_dirtyCb)
        m_dirtyCb();
}

void VTermEngine::handleCursorVisible(bool visible)
{
    m_cursor.visible = visible;
    if (m_dirtyCb)
        m_dirtyCb();
}

void VTermEngine::handleAltScreen(bool active)
{
    m_altScreen = active;
    if (m_dirtyCb)
        m_dirtyCb();
}

void VTermEngine::handleBell()
{
    if (m_bellCb)
        m_bellCb();
}

void VTermEngine::handlePushScrollback(int cols, const VTermScreenCell *cells)
{
    if (m_maxScrollback <= 0 || cols <= 0 || !cells)
        return;

    QVector<TermCell> line;
    line.reserve(cols);
    for (int c = 0; c < cols; ++c)
        line.append(convertCell(cells[c]));

    m_scrollback.push_back(std::move(line));
    while (static_cast<int>(m_scrollback.size()) > m_maxScrollback)
        m_scrollback.pop_front();
}

int VTermEngine::handlePopScrollback(int cols, VTermScreenCell *cells)
{
    if (m_scrollback.empty() || !cells || cols <= 0)
        return 0;

    const QVector<TermCell> line = std::move(m_scrollback.back());
    m_scrollback.pop_back();

    for (int c = 0; c < cols; ++c) {
        std::memset(&cells[c], 0, sizeof(VTermScreenCell));
        cells[c].width = 1;
        cells[c].fg.type = VTERM_COLOR_DEFAULT_FG;
        cells[c].bg.type = VTERM_COLOR_DEFAULT_BG;

        if (c < line.size()) {
            const TermCell &src = line.at(c);
            cells[c].width = src.width;
            cells[c].attrs.bold = src.bold ? 1 : 0;
            cells[c].attrs.italic = src.italic ? 1 : 0;
            cells[c].attrs.underline = src.underline ? 1 : 0;
            cells[c].attrs.strike = src.strike ? 1 : 0;
            cells[c].attrs.reverse = src.reverse ? 1 : 0;

            if (src.fg.kind == TermColor::Kind::Indexed)
                vterm_color_indexed(&cells[c].fg, src.fg.index);
            else if (src.fg.kind == TermColor::Kind::Rgb)
                vterm_color_rgb(&cells[c].fg, src.fg.r, src.fg.g, src.fg.b);

            if (src.bg.kind == TermColor::Kind::Indexed)
                vterm_color_indexed(&cells[c].bg, src.bg.index);
            else if (src.bg.kind == TermColor::Kind::Rgb)
                vterm_color_rgb(&cells[c].bg, src.bg.r, src.bg.g, src.bg.b);

            const auto ucs4 = src.text.toUcs4();
            const qsizetype count = std::min<qsizetype>(ucs4.size(), VTERM_MAX_CHARS_PER_CELL);
            for (qsizetype i = 0; i < count; ++i)
                cells[c].chars[i] = static_cast<uint32_t>(ucs4.at(i));
        }
    }
    return 1;
}

} // namespace terminal
