pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import Freesbee.UI
import Freesbee.Terminal

Item {
    id: root

    required property TerminalController controller

    signal closeWindowRequested()

    property var surfaces: []
    property int activeIndex: -1
    property int nextTabId: 1
    property string activeTitle: qsTr("Terminal")
    property bool activeHasSelection: false

    readonly property int tabCount: tabsModel.count

    function activeSurface(): TerminalSurface {
        if (activeIndex < 0 || activeIndex >= surfaces.length)
            return null
        return surfaces[activeIndex]
    }

    function syncActiveState() {
        const cur = activeSurface()
        for (let i = 0; i < surfaces.length; ++i) {
            const s = surfaces[i]
            s.visible = (i === activeIndex)
        }
        if (cur) {
            activeTitle = cur.title
            activeHasSelection = cur.hasSelection
            cur.forceActiveFocus()
        } else {
            activeTitle = qsTr("Terminal")
            activeHasSelection = false
        }
    }

    function addTab(useInitialArgs: bool) {
        const id = nextTabId++
        const props = {
            darkMode: Qt.binding(() => Theme.dark),
            demoMode: root.controller.demoMode,
            workingDirectory: useInitialArgs ? root.controller.initialWorkdir : "",
            command: useInitialArgs ? root.controller.initialCommand : []
        }
        const surface = surfaceComponent.createObject(tabContainer, props) as TerminalSurface
        if (!surface)
            return

        surface.anchors.fill = tabContainer
        surface.titleChanged.connect(() => {
            for (let i = 0; i < tabsModel.count; ++i) {
                if (tabsModel.get(i).tabId === id) {
                    tabsModel.setProperty(i, "title", surface.title)
                    if (i === root.activeIndex)
                        root.activeTitle = surface.title
                    break
                }
            }
        })
        surface.selectionChanged.connect(() => {
            if (root.activeSurface() === surface)
                root.activeHasSelection = surface.hasSelection
        })
        surface.contextMenuRequested.connect((x, y) => {
            contextMenu.popup(x, y)
        })
        surface.sessionExited.connect(() => {
            for (let i = 0; i < tabsModel.count; ++i) {
                if (tabsModel.get(i).tabId === id) {
                    root.closeTab(i)
                    break
                }
            }
        })

        const list = surfaces.slice()
        list.push(surface)
        surfaces = list
        tabsModel.append({ tabId: id, title: surface.title })
        activeIndex = list.length - 1
        syncActiveState()
    }

    function selectTab(index: int) {
        if (index < 0 || index >= surfaces.length)
            return
        activeIndex = index
        syncActiveState()
    }

    function nextTab() {
        if (surfaces.length > 1)
            selectTab((activeIndex + 1) % surfaces.length)
    }

    function closeTab(index: int) {
        if (index < 0 || index >= surfaces.length)
            return

        const closing = surfaces[index]
        const list = surfaces.slice()
        list.splice(index, 1)
        surfaces = list
        tabsModel.remove(index)
        closing.destroy()

        if (list.length === 0) {
            activeIndex = -1
            syncActiveState()
            closeWindowRequested()
            return
        }

        if (activeIndex >= list.length)
            activeIndex = list.length - 1
        else if (activeIndex > index)
            activeIndex = activeIndex - 1
        syncActiveState()
    }

    Component.onCompleted: addTab(true)

    readonly property var menus: [
        {
            label: qsTr("File"),
            items: [
                { label: qsTr("New Tab"), shortcut: "Ctrl+Shift+T", action: function() { root.addTab(false) } },
                { label: qsTr("Close Tab"), shortcut: "Ctrl+Shift+W", action: function() { root.closeTab(root.activeIndex) } },
                { separator: true },
                { label: qsTr("Close Window"), action: function() { root.closeWindowRequested() } }
            ]
        },
        {
            label: qsTr("Edit"),
            items: [
                { label: qsTr("Copy"), shortcut: "Ctrl+Shift+C", action: function() { const s = root.activeSurface(); if (s) s.copySelection() } },
                { label: qsTr("Paste"), shortcut: "Ctrl+Shift+V", action: function() { const s = root.activeSurface(); if (s) s.pasteClipboard() } },
                { separator: true },
                { label: qsTr("Clear"), shortcut: "Ctrl+Shift+K", action: function() { const s = root.activeSurface(); if (s) s.clearTerminal() } }
            ]
        },
        {
            label: qsTr("View"),
            items: [
                { label: qsTr("Zoom In"), shortcut: "Ctrl++", action: function() { const s = root.activeSurface(); if (s) s.zoomIn() } },
                { label: qsTr("Zoom Out"), shortcut: "Ctrl+-", action: function() { const s = root.activeSurface(); if (s) s.zoomOut() } },
                { label: qsTr("Reset Zoom"), shortcut: "Ctrl+0", action: function() { const s = root.activeSurface(); if (s) s.resetZoom() } },
                { separator: true },
                {
                    label: Theme.dark ? qsTr("Light Mode") : qsTr("Dark Mode"),
                    action: function() { Theme.dark = !Theme.dark }
                }
            ]
        },
        {
            label: qsTr("Help"),
            items: [
                { label: qsTr("About Terminal"), action: function() { aboutDialog.open() } }
            ]
        }
    ]

    // Tab shortcuts
    Shortcut { sequence: "Ctrl+Shift+T"; onActivated: root.addTab(false) }
    Shortcut { sequence: "Ctrl+Shift+W"; onActivated: root.closeTab(root.activeIndex) }
    Shortcut { sequence: "Ctrl+Tab";     onActivated: root.nextTab() }
    Shortcut { sequence: "Alt+1"; onActivated: root.selectTab(0) }
    Shortcut { sequence: "Alt+2"; onActivated: root.selectTab(1) }
    Shortcut { sequence: "Alt+3"; onActivated: root.selectTab(2) }
    Shortcut { sequence: "Alt+4"; onActivated: root.selectTab(3) }
    Shortcut { sequence: "Alt+5"; onActivated: root.selectTab(4) }
    Shortcut { sequence: "Alt+6"; onActivated: root.selectTab(5) }
    Shortcut { sequence: "Alt+7"; onActivated: root.selectTab(6) }
    Shortcut { sequence: "Alt+8"; onActivated: root.selectTab(7) }
    Shortcut { sequence: "Alt+9"; onActivated: root.selectTab(8) }

    ListModel { id: tabsModel }

    Component {
        id: surfaceComponent
        TerminalSurface {
            anchors.fill: parent
        }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        // Auto-hiding tab bar: hidden when there is only 1 tab, appears with 2+.
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 34
            visible: root.tabCount > 1
            color: Theme.panel

            Rectangle {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                height: 1
                color: Theme.border
            }

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 8
                anchors.rightMargin: 8
                spacing: 4

                Flickable {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    contentWidth: tabRow.implicitWidth
                    contentHeight: height
                    clip: true
                    boundsBehavior: Flickable.StopAtBounds

                    Row {
                        id: tabRow
                        height: parent.height
                        spacing: 4

                        Repeater {
                            model: tabsModel

                            delegate: Rectangle {
                                id: tabItem

                                required property int index
                                required property string title

                                readonly property bool active: root.activeIndex === index

                                y: 4
                                width: Math.min(200, Math.max(120, tabTitle.implicitWidth + 40))
                                height: parent.height - 4
                                radius: Theme.radiusSm
                                color: active ? Theme.background : (tabHover.hovered ? Theme.surfaceVariant : "transparent")
                                border.color: active ? Theme.border : "transparent"
                                border.width: active ? 1 : 0

                                HoverHandler { id: tabHover }

                                // Honey top accent line on active tab
                                Rectangle {
                                    visible: tabItem.active
                                    anchors.top: parent.top
                                    anchors.left: parent.left
                                    anchors.right: parent.right
                                    anchors.leftMargin: 8
                                    anchors.rightMargin: 8
                                    height: 2
                                    color: FreesbeeTheme.honey
                                }

                                // Blend active tab bottom seamlessly with terminal canvas
                                Rectangle {
                                    visible: tabItem.active
                                    anchors.left: parent.left
                                    anchors.right: parent.right
                                    anchors.bottom: parent.bottom
                                    anchors.leftMargin: 1
                                    anchors.rightMargin: 1
                                    height: 3
                                    color: Theme.background
                                }

                                MouseArea {
                                    anchors.fill: parent
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: root.selectTab(tabItem.index)
                                }

                                Text {
                                    id: tabTitle
                                    anchors.left: parent.left
                                    anchors.right: closeBtn.left
                                    anchors.verticalCenter: parent.verticalCenter
                                    anchors.leftMargin: 10
                                    anchors.rightMargin: 4
                                    elide: Text.ElideRight
                                    textFormat: Text.PlainText
                                    text: tabItem.title
                                    font.family: Theme.fontFamily
                                    font.pixelSize: Theme.textXs
                                    font.weight: tabItem.active ? Font.DemiBold : Font.Normal
                                    color: tabItem.active ? Theme.textPrimary : Theme.textSecondary
                                }

                                Item {
                                    id: closeBtn
                                    anchors.right: parent.right
                                    anchors.verticalCenter: parent.verticalCenter
                                    anchors.rightMargin: 6
                                    width: 18
                                    height: 18

                                    Text {
                                        anchors.centerIn: parent
                                        text: "×"
                                        font.family: Theme.fontFamily
                                        font.pixelSize: 13
                                        color: closeHover.hovered ? Theme.textPrimary : Theme.textDisabled
                                    }

                                    HoverHandler { id: closeHover }

                                    MouseArea {
                                        anchors.fill: parent
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: root.closeTab(tabItem.index)
                                    }
                                }
                            }
                        }
                    }
                }

                // New tab '+' button
                Rectangle {
                    Layout.preferredWidth: 24
                    Layout.preferredHeight: 24
                    Layout.alignment: Qt.AlignVCenter
                    radius: Theme.radiusSm
                    color: plusHover.hovered ? Theme.surfaceVariant : "transparent"
                    border.color: Theme.border
                    border.width: 1

                    HoverHandler { id: plusHover }

                    Icon {
                        anchors.centerIn: parent
                        name: Icons.plus
                        size: 13
                        color: Theme.textSecondary
                    }

                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: root.addTab(false)
                    }
                }
            }
        }

        // Container hosting all live TerminalSurface instances
        Item {
            id: tabContainer
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
        }
    }

    ContextMenu {
        id: contextMenu
        anchor: tabContainer
        openOnRightClick: false
        model: [
            { label: qsTr("Copy"),    icon: Icons.copy, shortcut: "Ctrl+Shift+C", disabled: !root.activeHasSelection },
            { label: qsTr("Paste"),   icon: Icons.clipboard, shortcut: "Ctrl+Shift+V" },
            null,
            { label: qsTr("New Tab"), icon: Icons.plus, shortcut: "Ctrl+Shift+T" },
            { label: qsTr("Clear"),   shortcut: "Ctrl+Shift+K" },
            null,
            { label: Theme.dark ? qsTr("Light Mode") : qsTr("Dark Mode") },
            { label: qsTr("About Terminal"), icon: Icons.info }
        ]
        onTriggered: (index, item) => {
            const s = root.activeSurface()
            if (index === 0 && s)      s.copySelection()
            else if (index === 1 && s) s.pasteClipboard()
            else if (index === 3)      root.addTab(false)
            else if (index === 4 && s) s.clearTerminal()
            else if (index === 6)      Theme.dark = !Theme.dark
            else if (index === 7)      aboutDialog.open()
        }
    }

    AboutDialog {
        id: aboutDialog
        appVersion: root.controller.appVersion
        onOpenUrlRequested: url => root.controller.openUrl(url)
    }
}
