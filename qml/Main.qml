pragma ComponentBehavior: Bound
import QtQuick
import Freesbee.UI
import Freesbee.Terminal

FreesbeeWindow {
    id: window

    required property TerminalController controller

    width: 780
    height: 490
    minimumWidth: 420
    minimumHeight: 260
    visible: true
    title: view.activeTitle
    appName: qsTr("Terminal")
    helpPage: "terminal"
    menus: view.menus

    Component.onCompleted: {
        if (window.controller.startDark)
            Theme.dark = true
    }

    TerminalView {
        id: view
        anchors.fill: parent
        controller: window.controller
        onCloseWindowRequested: window.close()
    }
}
