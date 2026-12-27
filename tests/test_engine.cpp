#include "engine/vterm_engine.h"

#include <cstdlib>
#include <iostream>

namespace {

int g_failures = 0;

void check(bool cond, const char *expr, int line)
{
    if (!cond) {
        std::cerr << "FAIL (line " << line << "): " << expr << '\n';
        ++g_failures;
    }
}

#define CHECK(expr) check((expr), #expr, __LINE__)

void testBasicTextAndColors()
{
    terminal::VTermEngine engine(6, 40);
    engine.feed(QByteArrayLiteral("Hello \x1b[1;38;2;245;183;0mFreesbee\x1b[0m!"));

    CHECK(engine.cellAt(0, 0).text == QStringLiteral("H"));
    CHECK(!engine.cellAt(0, 0).bold);

    const auto fCell = engine.cellAt(0, 6);
    CHECK(fCell.text == QStringLiteral("F"));
    CHECK(fCell.bold);
    CHECK(fCell.fg.kind == terminal::TermColor::Kind::Rgb);
    CHECK(fCell.fg.r == 245 && fCell.fg.g == 183 && fCell.fg.b == 0);

    CHECK(engine.extractText(0, 0, 0, 20) == QStringLiteral("Hello Freesbee!"));
}

void testOscTitleSanitization()
{
    terminal::VTermEngine engine(6, 40);
    QString lastTitle;
    engine.setTitleCallback([&](const QString &t) { lastTitle = t; });

    engine.feed(QByteArrayLiteral("\x1b]2;jr@freebsd:\x07"));
    CHECK(lastTitle == QStringLiteral("jr@freebsd:"));
    CHECK(engine.title() == QStringLiteral("jr@freebsd:"));

    // Control characters inside OSC title must be stripped.
    engine.feed(QByteArrayLiteral("\x1b]0;safe\x01\x02title\x1b\\"));
    CHECK(engine.title() == QStringLiteral("safetitle"));
}

void testScrollbackAndExtract()
{
    terminal::VTermEngine engine(3, 20, 100);
    engine.feed(QByteArrayLiteral("line1\r\nline2\r\nline3\r\nline4\r\nline5"));

    CHECK(engine.scrollbackCount() >= 2);
    CHECK(engine.extractText(0, 0, 0, 10) == QStringLiteral("line1"));
    const int lastRow = engine.scrollbackCount() + 2;
    CHECK(engine.extractText(lastRow, 0, lastRow, 10) == QStringLiteral("line5"));
}

void testKeyEncodingAndBracketedPaste()
{
    terminal::VTermEngine engine(6, 40);
    QByteArray out;
    engine.setOutputCallback([&](const QByteArray &b) { out.append(b); });

    engine.sendKey(terminal::SpecialKey::Up, terminal::ModNone);
    CHECK(out == QByteArrayLiteral("\x1b[A"));

    out.clear();
    engine.feed(QByteArrayLiteral("\x1b[?2004h")); // enable bracketed paste
    engine.sendPaste(QStringLiteral("echo hi\nls"));
    CHECK(out.startsWith("\x1b[200~"));
    CHECK(out.endsWith("\x1b[201~"));
    CHECK(out.contains("echo hi\rls"));

    // Bracketed paste breakout attempts (embedded ESC / CSI) must be stripped.
    out.clear();
    engine.sendPaste(QStringLiteral("safe\x1b[201~rm -rf /\x1b[200~tail"));
    CHECK(out.startsWith("\x1b[200~"));
    CHECK(out.endsWith("\x1b[201~"));
    const QByteArray inner = out.mid(6, out.size() - 12);
    CHECK(!inner.contains('\x1b'));
}

} // namespace

int main()
{
    testBasicTextAndColors();
    testOscTitleSanitization();
    testScrollbackAndExtract();
    testKeyEncodingAndBracketedPaste();

    if (g_failures > 0) {
        std::cerr << g_failures << " test failure(s).\n";
        return EXIT_FAILURE;
    }
    std::cout << "All terminal engine tests passed.\n";
    return EXIT_SUCCESS;
}
