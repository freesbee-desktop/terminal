#pragma once

#include "engine/pty_process.h"
#include "engine/terminal_engine.h"

#include <QColor>
#include <QFont>
#include <QQuickPaintedItem>
#include <QString>
#include <QStringList>
#include <qqmlregistration.h>

#include <memory>

namespace terminal {

class TerminalSurface : public QQuickPaintedItem {
    Q_OBJECT
    QML_NAMED_ELEMENT(TerminalSurface)

    Q_PROPERTY(QString title READ title NOTIFY titleChanged)
    Q_PROPERTY(bool darkMode READ darkMode WRITE setDarkMode NOTIFY darkModeChanged)
    Q_PROPERTY(int fontSize READ fontSize WRITE setFontSize NOTIFY fontSizeChanged)
    Q_PROPERTY(bool demoMode READ demoMode WRITE setDemoMode NOTIFY demoModeChanged)
    Q_PROPERTY(QString workingDirectory READ workingDirectory WRITE setWorkingDirectory NOTIFY workingDirectoryChanged)
    Q_PROPERTY(QStringList command READ command WRITE setCommand NOTIFY commandChanged)
    Q_PROPERTY(bool hasSelection READ hasSelection NOTIFY selectionChanged)
    Q_PROPERTY(bool running READ running NOTIFY runningChanged)

public:
    explicit TerminalSurface(QQuickItem *parent = nullptr);
    ~TerminalSurface() override = default;

    QString title() const;
    bool darkMode() const { return m_darkMode; }
    void setDarkMode(bool dark);

    int fontSize() const { return m_fontSize; }
    void setFontSize(int size);

    bool demoMode() const { return m_demoMode; }
    void setDemoMode(bool demo);

    QString workingDirectory() const { return m_workingDirectory; }
    void setWorkingDirectory(const QString &dir);

    QStringList command() const { return m_command; }
    void setCommand(const QStringList &cmd);

    bool hasSelection() const { return m_hasSelection; }
    bool running() const { return m_running; }

    Q_INVOKABLE void startSession();
    Q_INVOKABLE void copySelection();
    Q_INVOKABLE void pasteClipboard();
    Q_INVOKABLE void clearTerminal();
    Q_INVOKABLE void zoomIn();
    Q_INVOKABLE void zoomOut();
    Q_INVOKABLE void resetZoom();

    void paint(QPainter *painter) override;

signals:
    void titleChanged();
    void darkModeChanged();
    void fontSizeChanged();
    void demoModeChanged();
    void workingDirectoryChanged();
    void commandChanged();
    void selectionChanged();
    void runningChanged();
    void sessionExited(int exitCode);
    void contextMenuRequested(qreal x, qreal y);

protected:
    void componentComplete() override;
    void geometryChange(const QRectF &newGeometry, const QRectF &oldGeometry) override;
    void keyPressEvent(QKeyEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
    void focusInEvent(QFocusEvent *event) override;
    void focusOutEvent(QFocusEvent *event) override;

private:
    void updateFontMetrics();
    void syncGridSize();
    void loadDemoOutput();
    QColor resolveColor(const TermColor &c, bool boldBright) const;
    void pointToCell(const QPointF &pos, int &outVirtualRow, int &outCol) const;
    bool isCellSelected(int virtualRow, int col) const;
    void clearSelection();
    void scrollBy(int deltaLines);

    std::unique_ptr<TerminalEngine> m_engine;
    PtyProcess m_pty;

    bool m_darkMode = true;
    int m_fontSize = 13;
    bool m_demoMode = false;
    bool m_started = false;
    bool m_running = false;
    QString m_workingDirectory;
    QStringList m_command;

    QFont m_font;
    qreal m_cellW = 8.0;
    qreal m_cellH = 18.0;
    qreal m_ascent = 13.0;
    int m_padding = 12;

    int m_scrollOffset = 0; // lines scrolled up above live screen (0 = bottom)

    bool m_selecting = false;
    bool m_hasSelection = false;
    int m_selStartRow = 0;
    int m_selStartCol = 0;
    int m_selEndRow = 0;
    int m_selEndCol = 0;
    qint64 m_lastDoubleClickMs = 0;
};

} // namespace terminal
