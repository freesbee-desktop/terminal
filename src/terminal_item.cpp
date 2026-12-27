#include "terminal_item.h"

#include "engine/vterm_engine.h"

#include <QClipboard>
#include <QCursor>
#include <QDateTime>
#include <QFontMetricsF>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QWheelEvent>

#include <algorithm>
#include <array>
#include <cmath>

namespace terminal {

namespace {

constexpr int kDefaultFontSize = 13;
constexpr int kMinFontSize = 8;
constexpr int kMaxFontSize = 28;

// 16-color ANSI palettes harmonized with Freesbee's dark and light themes.
const std::array<QColor, 16> kDarkAnsi = {{
    QColor(0x14, 0x1A, 0x22), // 0 black
    QColor(0xE5, 0x53, 0x3D), // 1 red (Freesbee coral)
    QColor(0x5F, 0xD3, 0x8D), // 2 green
    QColor(0xF5, 0xB7, 0x00), // 3 yellow (Freesbee honey)
    QColor(0x6B, 0xA3, 0xFF), // 4 blue
    QColor(0xC7, 0x92, 0xEA), // 5 magenta
    QColor(0x56, 0xD4, 0xDD), // 6 cyan
    QColor(0xCE, 0xD6, 0xE0), // 7 white
    QColor(0x5A, 0x67, 0x76), // 8 bright black
    QColor(0xF2, 0x74, 0x62), // 9 bright red
    QColor(0x7E, 0xE3, 0xA6), // 10 bright green
    QColor(0xFF, 0xCC, 0x33), // 11 bright yellow
    QColor(0x8C, 0xBA, 0xFF), // 12 bright blue
    QColor(0xDC, 0xB3, 0xF5), // 13 bright magenta
    QColor(0x7D, 0xE2, 0xE9), // 14 bright cyan
    QColor(0xEE, 0xF1, 0xF4), // 15 bright white
}};

const std::array<QColor, 16> kLightAnsi = {{
    QColor(0x1F, 0x29, 0x33), // 0 black
    QColor(0xC4, 0x39, 0x1F), // 1 red
    QColor(0x23, 0x7A, 0x3E), // 2 green
    QColor(0xB8, 0x6E, 0x08), // 3 yellow (amber)
    QColor(0x22, 0x5C, 0xC2), // 4 blue
    QColor(0x86, 0x45, 0xB8), // 5 magenta
    QColor(0x0F, 0x7A, 0x72), // 6 cyan
    QColor(0x6B, 0x74, 0x80), // 7 white
    QColor(0x8B, 0x95, 0xA1), // 8 bright black
    QColor(0xD9, 0x47, 0x2F), // 9 bright red
    QColor(0x2E, 0x85, 0x40), // 10 bright green
    QColor(0xD9, 0x93, 0x00), // 11 bright yellow
    QColor(0x2F, 0x6F, 0xDE), // 12 bright blue
    QColor(0x9E, 0x5A, 0xD1), // 13 bright magenta
    QColor(0x13, 0x8A, 0x7E), // 14 bright cyan
    QColor(0x14, 0x28, 0x3D), // 15 bright white
}};

QColor xterm256Color(uint8_t idx, bool darkMode)
{
    if (idx < 16)
        return darkMode ? kDarkAnsi[idx] : kLightAnsi[idx];
    if (idx < 232) {
        const int v = idx - 16;
        const int r = v / 36;
        const int g = (v / 6) % 6;
        const int b = v % 6;
        auto ch = [](int n) -> int { return n == 0 ? 0 : (55 + n * 40); };
        return QColor(ch(r), ch(g), ch(b));
    }
    const int gray = 8 + (idx - 232) * 10;
    return QColor(gray, gray, gray);
}

int toEngineMods(Qt::KeyboardModifiers mods)
{
    int out = ModNone;
    if (mods & Qt::ShiftModifier)   out |= ModShift;
    if (mods & Qt::AltModifier)     out |= ModAlt;
    if (mods & Qt::ControlModifier) out |= ModCtrl;
    return out;
}

} // namespace

TerminalSurface::TerminalSurface(QQuickItem *parent)
    : QQuickPaintedItem(parent)
    , m_engine(std::make_unique<VTermEngine>(24, 80, 10000))
{
    setFlag(ItemAcceptsInputMethod, true);
    setAcceptedMouseButtons(Qt::LeftButton | Qt::MiddleButton | Qt::RightButton);
    setFocus(true);
    setCursor(QCursor(Qt::IBeamCursor));
    setOpaquePainting(true);

    updateFontMetrics();

    m_engine->setOutputCallback([this](const QByteArray &bytes) {
        if (!m_demoMode)
            m_pty.write(bytes);
    });
    m_engine->setDirtyCallback([this] {
        update();
    });
    m_engine->setTitleCallback([this](const QString &) {
        emit titleChanged();
    });

    connect(&m_pty, &PtyProcess::dataReceived, this, [this](const QByteArray &data) {
        const bool wasAtBottom = (m_scrollOffset == 0);
        const int prevSb = m_engine->scrollbackCount();
        m_engine->feed(data);
        if (!wasAtBottom) {
            const int added = m_engine->scrollbackCount() - prevSb;
            m_scrollOffset = std::min(m_engine->scrollbackCount(), m_scrollOffset + std::max(0, added));
        }
        update();
    });

    connect(&m_pty, &PtyProcess::exited, this, [this](int exitCode) {
        m_running = false;
        emit runningChanged();
        emit sessionExited(exitCode);
    });
}

QString TerminalSurface::title() const
{
    const QString t = m_engine->title();
    return t.isEmpty() ? tr("Terminal") : t;
}

void TerminalSurface::setDarkMode(bool dark)
{
    if (m_darkMode == dark)
        return;
    m_darkMode = dark;
    emit darkModeChanged();
    update();
}

void TerminalSurface::setFontSize(int size)
{
    const int clamped = std::clamp(size, kMinFontSize, kMaxFontSize);
    if (m_fontSize == clamped)
        return;
    m_fontSize = clamped;
    updateFontMetrics();
    syncGridSize();
    emit fontSizeChanged();
    update();
}

void TerminalSurface::setDemoMode(bool demo)
{
    if (m_demoMode == demo)
        return;
    m_demoMode = demo;
    emit demoModeChanged();
}

void TerminalSurface::setWorkingDirectory(const QString &dir)
{
    if (m_workingDirectory == dir)
        return;
    m_workingDirectory = dir;
    emit workingDirectoryChanged();
}

void TerminalSurface::setCommand(const QStringList &cmd)
{
    if (m_command == cmd)
        return;
    m_command = cmd;
    emit commandChanged();
}

void TerminalSurface::componentComplete()
{
    QQuickPaintedItem::componentComplete();
    if (width() > m_padding * 2 + m_cellW && height() > m_padding * 2 + m_cellH) {
        syncGridSize();
        startSession();
    }
}

void TerminalSurface::startSession()
{
    if (m_started)
        return;
    m_started = true;

    if (m_demoMode) {
        loadDemoOutput();
        m_running = true;
        emit runningChanged();
        update();
        return;
    }

    m_running = m_pty.start(m_engine->rows(), m_engine->cols(), m_workingDirectory, m_command);
    emit runningChanged();
    if (!m_running) {
        m_engine->feed(tr("Failed to start shell session.\r\n").toUtf8());
        update();
    }
}

void TerminalSurface::loadDemoOutput()
{
    m_engine->feed(QByteArrayLiteral(
        "\x1b]2;jr@freebsd: ~/workspace/freesbee\x07"
        "\x1b[1;32mjr@freebsd\x1b[0m:\x1b[1;34m~/workspace/freesbee\x1b[0m\x1b[1;33m$ \x1b[0mfreebsd-version -u\r\n"
        "15.1-RELEASE\r\n"
        "\r\n"
        "\x1b[1;32mjr@freebsd\x1b[0m:\x1b[1;34m~/workspace/freesbee\x1b[0m\x1b[1;33m$ \x1b[0mbectl list\r\n"
        "\x1b[1;37mBE                Active Mountpoint Space Created\x1b[0m\r\n"
        "15.1-RELEASE      \x1b[1;32mNR\x1b[0m     /          4.82G 2026-12-20 09:14\r\n"
        "pre-freesbee-0.45 \x1b[38;5;8m-\x1b[0m      -          312M  2026-12-25 18:02\r\n"
        "\r\n"
        "\x1b[1;32mjr@freebsd\x1b[0m:\x1b[1;34m~/workspace/freesbee\x1b[0m\x1b[1;33m$ \x1b[0mgit status -sb\r\n"
        "\x1b[1;36m## main...origin/main\x1b[0m\r\n"
        " \x1b[1;31mM\x1b[0m shell/Apps.qml\r\n"
        "\x1b[1;33m??\x1b[0m apps/terminal/\r\n"
        "\r\n"
        "\x1b[1;32mjr@freebsd\x1b[0m:\x1b[1;34m~/workspace/freesbee\x1b[0m\x1b[1;33m$ \x1b[0m"));
}

void TerminalSurface::updateFontMetrics()
{
    m_font = QFont(QStringLiteral("JetBrains Mono"));
    m_font.setPixelSize(m_fontSize);
    m_font.setStyleHint(QFont::Monospace);
    m_font.setFixedPitch(true);

    const QFontMetricsF fm(m_font);
    m_cellW = std::max<qreal>(6.0, std::ceil(fm.horizontalAdvance(QLatin1Char('M'))));
    m_cellH = std::max<qreal>(12.0, std::ceil(fm.height() * 1.18));
    m_ascent = fm.ascent() + (m_cellH - fm.height()) * 0.5;
}

void TerminalSurface::syncGridSize()
{
    const qreal availW = std::max<qreal>(m_cellW, width() - m_padding * 2);
    const qreal availH = std::max<qreal>(m_cellH, height() - m_padding * 2);
    const int newCols = std::max(10, static_cast<int>(std::floor(availW / m_cellW)));
    const int newRows = std::max(3, static_cast<int>(std::floor(availH / m_cellH)));

    if (newRows != m_engine->rows() || newCols != m_engine->cols()) {
        m_engine->resize(newRows, newCols);
        m_scrollOffset = std::min(m_scrollOffset, m_engine->scrollbackCount());
        if (m_running && !m_demoMode)
            m_pty.resize(newRows, newCols);
        clearSelection();
    }
}

void TerminalSurface::geometryChange(const QRectF &newGeometry, const QRectF &oldGeometry)
{
    QQuickPaintedItem::geometryChange(newGeometry, oldGeometry);
    if (newGeometry.size() != oldGeometry.size()) {
        if (newGeometry.width() > m_padding * 2 + m_cellW &&
            newGeometry.height() > m_padding * 2 + m_cellH) {
            syncGridSize();
            if (!m_started && isComponentComplete())
                startSession();
        }
        update();
    }
}

QColor TerminalSurface::resolveColor(const TermColor &c, bool boldBright) const
{
    switch (c.kind) {
    case TermColor::Kind::DefaultFg:
        return m_darkMode ? QColor(0xEE, 0xF1, 0xF4) : QColor(0x1F, 0x29, 0x33);
    case TermColor::Kind::DefaultBg:
        return m_darkMode ? QColor(0x0E, 0x1A, 0x27) : QColor(0xF5, 0xF5, 0xF2);
    case TermColor::Kind::Indexed: {
        uint8_t idx = c.index;
        if (boldBright && idx < 8)
            idx = static_cast<uint8_t>(idx + 8);
        return xterm256Color(idx, m_darkMode);
    }
    case TermColor::Kind::Rgb:
        return QColor(c.r, c.g, c.b);
    }
    return m_darkMode ? QColor(0xEE, 0xF1, 0xF4) : QColor(0x1F, 0x29, 0x33);
}

void TerminalSurface::paint(QPainter *painter)
{
    const QColor defaultBg = m_darkMode ? QColor(0x0E, 0x1A, 0x27) : QColor(0xF5, 0xF5, 0xF2);
    const QColor cursorCol = m_darkMode ? QColor(0xF5, 0xB7, 0x00) : QColor(0xB8, 0x6E, 0x08);
    const QColor selBg = m_darkMode ? QColor(0xF5, 0xB7, 0x00, 72) : QColor(0x14, 0x28, 0x3D, 48);

    painter->fillRect(boundingRect(), defaultBg);
    painter->setRenderHint(QPainter::TextAntialiasing, true);

    const int rows = m_engine->rows();
    const int cols = m_engine->cols();
    const int sbCount = m_engine->scrollbackCount();
    const int clampedOffset = std::clamp(m_scrollOffset, 0, sbCount);
    const int firstVirtualRow = sbCount - clampedOffset;

    QFont drawFont = m_font;

    for (int r = 0; r < rows; ++r) {
        const int vRow = firstVirtualRow + r;
        const qreal y = m_padding + r * m_cellH;

        for (int c = 0; c < cols; ++c) {
            const TermCell cell = m_engine->cellAt(vRow, c);
            if (cell.width == 0)
                continue;

            const qreal x = m_padding + c * m_cellW;
            const qreal w = m_cellW * std::max<int>(1, cell.width);

            QColor fg = resolveColor(cell.fg, cell.bold);
            QColor bg = resolveColor(cell.bg, false);
            if (cell.reverse)
                std::swap(fg, bg);

            if (bg != defaultBg)
                painter->fillRect(QRectF(x, y, w, m_cellH), bg);

            if (m_hasSelection && isCellSelected(vRow, c))
                painter->fillRect(QRectF(x, y, w, m_cellH), selBg);

            if (!cell.text.isEmpty() && cell.text != QLatin1String(" ")) {
                drawFont.setBold(cell.bold);
                drawFont.setItalic(cell.italic);
                painter->setFont(drawFont);
                painter->setPen(fg);
                painter->drawText(QPointF(x, y + m_ascent), cell.text);
            }

            if (cell.underline) {
                painter->setPen(QPen(fg, 1.0));
                painter->drawLine(QPointF(x, y + m_ascent + 2.0), QPointF(x + w, y + m_ascent + 2.0));
            }
            if (cell.strike) {
                const qreal midY = y + m_cellH * 0.52;
                painter->setPen(QPen(fg, 1.0));
                painter->drawLine(QPointF(x, midY), QPointF(x + w, midY));
            }
        }
    }

    // Draw cursor when viewing the live bottom screen.
    const CursorState cur = m_engine->cursor();
    if (clampedOffset == 0 && cur.visible &&
        cur.row >= 0 && cur.row < rows && cur.col >= 0 && cur.col < cols) {
        const qreal cx = m_padding + cur.col * m_cellW;
        const qreal cy = m_padding + cur.row * m_cellH;

        if (cur.shape == CursorState::Shape::Underline) {
            painter->fillRect(QRectF(cx, cy + m_cellH - 2.5, m_cellW, 2.5), cursorCol);
        } else if (cur.shape == CursorState::Shape::Bar) {
            painter->fillRect(QRectF(cx, cy + 1.0, 2.0, m_cellH - 2.0), cursorCol);
        } else {
            const QRectF box(cx, cy + 1.0, m_cellW, m_cellH - 2.0);
            if (hasActiveFocus() || m_demoMode) {
                painter->setPen(Qt::NoPen);
                painter->setBrush(cursorCol);
                painter->drawRoundedRect(box, 1.5, 1.5);
                // Re-draw character underneath cursor in high-contrast ink.
                const TermCell under = m_engine->cellAt(sbCount + cur.row, cur.col);
                if (!under.text.isEmpty() && under.text != QLatin1String(" ")) {
                    drawFont.setBold(under.bold);
                    drawFont.setItalic(under.italic);
                    painter->setFont(drawFont);
                    painter->setPen(m_darkMode ? QColor(0x14, 0x28, 0x3D) : QColor(0xFF, 0xFF, 0xFF));
                    painter->drawText(QPointF(cx, cy + m_ascent), under.text);
                }
            } else {
                painter->setBrush(Qt::NoBrush);
                painter->setPen(QPen(cursorCol, 1.5));
                painter->drawRoundedRect(box.adjusted(0.5, 0.5, -0.5, -0.5), 1.5, 1.5);
            }
        }
    }

    // Subtle scroll indicator when scrolled up into scrollback history.
    if (sbCount > 0 && clampedOffset > 0) {
        const qreal trackH = std::max<qreal>(20.0, height() - 16.0);
        const qreal totalLines = sbCount + rows;
        const qreal thumbH = std::max<qreal>(24.0, trackH * (rows / totalLines));
        const qreal progress = 1.0 - (static_cast<qreal>(clampedOffset) / sbCount);
        const qreal thumbY = 8.0 + progress * (trackH - thumbH);
        const QColor barCol = m_darkMode ? QColor(0xEE, 0xF1, 0xF4, 70) : QColor(0x14, 0x28, 0x3D, 60);
        painter->setPen(Qt::NoPen);
        painter->setBrush(barCol);
        painter->drawRoundedRect(QRectF(width() - 7.0, thumbY, 4.0, thumbH), 2.0, 2.0);
    }
}

void TerminalSurface::keyPressEvent(QKeyEvent *event)
{
    const Qt::KeyboardModifiers mods = event->modifiers();
    const int key = event->key();

    // Let F1 bubble up to FreesbeeWindow's Help shortcut.
    if (key == Qt::Key_F1 && mods == Qt::NoModifier) {
        event->ignore();
        return;
    }

    // App-level terminal shortcuts (Ctrl+Shift+C/V/K, Ctrl+/-/0, Shift+PgUp/Dn).
    if ((mods & Qt::ControlModifier) && (mods & Qt::ShiftModifier)) {
        if (key == Qt::Key_C) {
            copySelection();
            event->accept();
            return;
        }
        if (key == Qt::Key_V) {
            pasteClipboard();
            event->accept();
            return;
        }
        if (key == Qt::Key_K) {
            clearTerminal();
            event->accept();
            return;
        }
        // Let Ctrl+Shift+T / W bubble to TerminalView for tab management.
        if (key == Qt::Key_T || key == Qt::Key_W) {
            event->ignore();
            return;
        }
    }

    if ((mods & Qt::ControlModifier) && !(mods & Qt::AltModifier)) {
        if (key == Qt::Key_Plus || key == Qt::Key_Equal) {
            zoomIn();
            event->accept();
            return;
        }
        if (key == Qt::Key_Minus) {
            zoomOut();
            event->accept();
            return;
        }
        if (key == Qt::Key_0) {
            resetZoom();
            event->accept();
            return;
        }
        if (key == Qt::Key_Tab || key == Qt::Key_Backtab) {
            event->ignore();
            return;
        }
    }

    if ((mods & Qt::ShiftModifier) && !(mods & Qt::ControlModifier) && !m_engine->inAltScreen()) {
        if (key == Qt::Key_PageUp) {
            scrollBy(std::max(1, m_engine->rows() - 2));
            event->accept();
            return;
        }
        if (key == Qt::Key_PageDown) {
            scrollBy(-std::max(1, m_engine->rows() - 2));
            event->accept();
            return;
        }
    }

    if (m_demoMode) {
        event->accept();
        return;
    }

    // Any real input snaps viewport back to bottom and clears selection.
    if (m_scrollOffset != 0) {
        m_scrollOffset = 0;
        update();
    }
    clearSelection();

    const int emods = toEngineMods(mods);
    switch (key) {
    case Qt::Key_Return:
    case Qt::Key_Enter:     m_engine->sendKey(SpecialKey::Enter, emods);     event->accept(); return;
    case Qt::Key_Tab:       m_engine->sendKey(SpecialKey::Tab, emods);       event->accept(); return;
    case Qt::Key_Backtab:   m_engine->sendKey(SpecialKey::Tab, emods | ModShift); event->accept(); return;
    case Qt::Key_Backspace: m_engine->sendKey(SpecialKey::Backspace, emods); event->accept(); return;
    case Qt::Key_Escape:    m_engine->sendKey(SpecialKey::Escape, emods);    event->accept(); return;
    case Qt::Key_Up:        m_engine->sendKey(SpecialKey::Up, emods);        event->accept(); return;
    case Qt::Key_Down:      m_engine->sendKey(SpecialKey::Down, emods);      event->accept(); return;
    case Qt::Key_Left:      m_engine->sendKey(SpecialKey::Left, emods);      event->accept(); return;
    case Qt::Key_Right:     m_engine->sendKey(SpecialKey::Right, emods);     event->accept(); return;
    case Qt::Key_Insert:    m_engine->sendKey(SpecialKey::Insert, emods);    event->accept(); return;
    case Qt::Key_Delete:    m_engine->sendKey(SpecialKey::Delete, emods);    event->accept(); return;
    case Qt::Key_Home:      m_engine->sendKey(SpecialKey::Home, emods);      event->accept(); return;
    case Qt::Key_End:       m_engine->sendKey(SpecialKey::End, emods);       event->accept(); return;
    case Qt::Key_PageUp:    m_engine->sendKey(SpecialKey::PageUp, emods);    event->accept(); return;
    case Qt::Key_PageDown:  m_engine->sendKey(SpecialKey::PageDown, emods);  event->accept(); return;
    case Qt::Key_F2:        m_engine->sendKey(SpecialKey::F2, emods);        event->accept(); return;
    case Qt::Key_F3:        m_engine->sendKey(SpecialKey::F3, emods);        event->accept(); return;
    case Qt::Key_F4:        m_engine->sendKey(SpecialKey::F4, emods);        event->accept(); return;
    case Qt::Key_F5:        m_engine->sendKey(SpecialKey::F5, emods);        event->accept(); return;
    case Qt::Key_F6:        m_engine->sendKey(SpecialKey::F6, emods);        event->accept(); return;
    case Qt::Key_F7:        m_engine->sendKey(SpecialKey::F7, emods);        event->accept(); return;
    case Qt::Key_F8:        m_engine->sendKey(SpecialKey::F8, emods);        event->accept(); return;
    case Qt::Key_F9:        m_engine->sendKey(SpecialKey::F9, emods);        event->accept(); return;
    case Qt::Key_F10:       m_engine->sendKey(SpecialKey::F10, emods);       event->accept(); return;
    case Qt::Key_F11:       m_engine->sendKey(SpecialKey::F11, emods);       event->accept(); return;
    case Qt::Key_F12:       m_engine->sendKey(SpecialKey::F12, emods);       event->accept(); return;
    default: break;
    }

    // Control + letter/symbol (e.g. Ctrl+C, Ctrl+D, Ctrl+L, Ctrl+Z).
    if ((mods & Qt::ControlModifier) && !(mods & Qt::AltModifier)) {
        if (key >= Qt::Key_A && key <= Qt::Key_Z) {
            const uint32_t ch = static_cast<uint32_t>('a' + (key - Qt::Key_A));
            m_engine->sendUnicode(ch, emods);
            event->accept();
            return;
        }
        if (key == Qt::Key_BracketLeft || key == Qt::Key_Backslash ||
            key == Qt::Key_BracketRight || key == Qt::Key_Space) {
            m_engine->sendUnicode(static_cast<uint32_t>(key), emods);
            event->accept();
            return;
        }
    }

    const QString text = event->text();
    if (!text.isEmpty()) {
        const auto ucs4 = text.toUcs4();
        const int charMods = (mods & Qt::AltModifier) ? ModAlt : ModNone;
        for (char32_t cp : ucs4)
            m_engine->sendUnicode(static_cast<uint32_t>(cp), charMods);
        event->accept();
        return;
    }

    event->ignore();
}

void TerminalSurface::pointToCell(const QPointF &pos, int &outVirtualRow, int &outCol) const
{
    const int sbCount = m_engine->scrollbackCount();
    const int firstVirtualRow = sbCount - std::clamp(m_scrollOffset, 0, sbCount);
    const int r = std::clamp(static_cast<int>(std::floor((pos.y() - m_padding) / m_cellH)),
                             0, std::max(0, m_engine->rows() - 1));
    const int c = std::clamp(static_cast<int>(std::floor((pos.x() - m_padding) / m_cellW)),
                             0, std::max(0, m_engine->cols() - 1));
    outVirtualRow = firstVirtualRow + r;
    outCol = c;
}

bool TerminalSurface::isCellSelected(int virtualRow, int col) const
{
    int r0 = m_selStartRow, c0 = m_selStartCol;
    int r1 = m_selEndRow, c1 = m_selEndCol;
    if (r0 > r1 || (r0 == r1 && c0 > c1)) {
        std::swap(r0, r1);
        std::swap(c0, c1);
    }
    if (virtualRow < r0 || virtualRow > r1)
        return false;
    if (r0 == r1)
        return col >= c0 && col <= c1;
    if (virtualRow == r0)
        return col >= c0;
    if (virtualRow == r1)
        return col <= c1;
    return true;
}

void TerminalSurface::clearSelection()
{
    if (!m_hasSelection && !m_selecting)
        return;
    m_selecting = false;
    m_hasSelection = false;
    emit selectionChanged();
    update();
}

void TerminalSurface::mousePressEvent(QMouseEvent *event)
{
    forceActiveFocus();

    if (event->button() == Qt::RightButton) {
        emit contextMenuRequested(event->position().x(), event->position().y());
        event->accept();
        return;
    }

    if (event->button() == Qt::MiddleButton) {
        if (QClipboard *cb = QGuiApplication::clipboard()) {
            QString txt = cb->text(QClipboard::Selection);
            if (txt.isEmpty())
                txt = cb->text(QClipboard::Clipboard);
            if (!txt.isEmpty() && !m_demoMode)
                m_engine->sendPaste(txt);
        }
        event->accept();
        return;
    }

    if (event->button() == Qt::LeftButton) {
        int r = 0, c = 0;
        pointToCell(event->position(), r, c);

        // Triple click within 400ms of double click selects the full line.
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        if (now - m_lastDoubleClickMs < 400) {
            m_lastDoubleClickMs = 0;
            m_selecting = false;
            m_hasSelection = true;
            m_selStartRow = r;
            m_selStartCol = 0;
            m_selEndRow = r;
            m_selEndCol = std::max(0, m_engine->cols() - 1);
            emit selectionChanged();
            update();
            event->accept();
            return;
        }

        m_selecting = true;
        m_hasSelection = false;
        m_selStartRow = m_selEndRow = r;
        m_selStartCol = m_selEndCol = c;
        emit selectionChanged();
        update();
        event->accept();
        return;
    }

    QQuickPaintedItem::mousePressEvent(event);
}

void TerminalSurface::mouseDoubleClickEvent(QMouseEvent *event)
{
    if (event->button() != Qt::LeftButton) {
        QQuickPaintedItem::mouseDoubleClickEvent(event);
        return;
    }

    int r = 0, c = 0;
    pointToCell(event->position(), r, c);
    auto isWordChar = [this, r](int col) {
        const QString txt = m_engine->cellAt(r, col).text;
        if (txt.isEmpty())
            return false;
        const QChar ch = txt.at(0);
        return !ch.isSpace() && ch != QLatin1Char('\0');
    };

    int left = c;
    int right = c;
    while (left > 0 && isWordChar(left - 1))
        --left;
    while (right + 1 < m_engine->cols() && isWordChar(right + 1))
        ++right;

    m_lastDoubleClickMs = QDateTime::currentMSecsSinceEpoch();
    m_selecting = false;
    m_hasSelection = true;
    m_selStartRow = m_selEndRow = r;
    m_selStartCol = left;
    m_selEndCol = right;
    emit selectionChanged();
    update();
    event->accept();
}

void TerminalSurface::mouseMoveEvent(QMouseEvent *event)
{
    if (!m_selecting) {
        QQuickPaintedItem::mouseMoveEvent(event);
        return;
    }

    int r = 0, c = 0;
    pointToCell(event->position(), r, c);
    m_selEndRow = r;
    m_selEndCol = c;
    const bool had = m_hasSelection;
    m_hasSelection = (m_selEndRow != m_selStartRow || m_selEndCol != m_selStartCol);
    if (had != m_hasSelection)
        emit selectionChanged();
    update();
    event->accept();
}

void TerminalSurface::mouseReleaseEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton && m_selecting) {
        m_selecting = false;
        if (m_hasSelection) {
            if (QClipboard *cb = QGuiApplication::clipboard(); cb && cb->supportsSelection()) {
                cb->setText(m_engine->extractText(m_selStartRow, m_selStartCol,
                                                  m_selEndRow, m_selEndCol),
                            QClipboard::Selection);
            }
        }
        event->accept();
        return;
    }
    QQuickPaintedItem::mouseReleaseEvent(event);
}

void TerminalSurface::wheelEvent(QWheelEvent *event)
{
    const int delta = event->angleDelta().y();
    if (delta == 0) {
        event->ignore();
        return;
    }
    const int lines = (delta > 0) ? 3 : -3;
    scrollBy(lines);
    event->accept();
}

void TerminalSurface::scrollBy(int deltaLines)
{
    if (m_engine->inAltScreen())
        return;
    const int maxOff = m_engine->scrollbackCount();
    const int next = std::clamp(m_scrollOffset + deltaLines, 0, maxOff);
    if (next != m_scrollOffset) {
        m_scrollOffset = next;
        update();
    }
}

void TerminalSurface::focusInEvent(QFocusEvent *event)
{
    QQuickPaintedItem::focusInEvent(event);
    update();
}

void TerminalSurface::focusOutEvent(QFocusEvent *event)
{
    QQuickPaintedItem::focusOutEvent(event);
    update();
}

void TerminalSurface::copySelection()
{
    if (!m_hasSelection)
        return;
    const QString text = m_engine->extractText(m_selStartRow, m_selStartCol,
                                               m_selEndRow, m_selEndCol);
    if (QClipboard *cb = QGuiApplication::clipboard(); cb && !text.isEmpty())
        cb->setText(text, QClipboard::Clipboard);
}

void TerminalSurface::pasteClipboard()
{
    if (m_demoMode)
        return;
    if (QClipboard *cb = QGuiApplication::clipboard()) {
        const QString text = cb->text(QClipboard::Clipboard);
        if (!text.isEmpty()) {
            m_scrollOffset = 0;
            clearSelection();
            m_engine->sendPaste(text);
        }
    }
}

void TerminalSurface::clearTerminal()
{
    clearSelection();
    m_scrollOffset = 0;
    m_engine->clearScrollback();
    if (!m_demoMode)
        m_engine->sendUnicode(static_cast<uint32_t>('l'), ModCtrl);
    update();
}

void TerminalSurface::zoomIn()    { setFontSize(m_fontSize + 1); }
void TerminalSurface::zoomOut()   { setFontSize(m_fontSize - 1); }
void TerminalSurface::resetZoom() { setFontSize(kDefaultFontSize); }

} // namespace terminal
