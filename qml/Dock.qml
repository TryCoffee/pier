// SPDX-License-Identifier: GPL-3.0-or-later
// Pier: the dock's look. All geometry comes from DockLayout (C++); this file only draws.
import QtQuick
import org.kde.kirigami as Kirigami

Window {
    id: root

    required property QtObject backend
    required property QtObject layout

    color: "transparent"
    flags: Qt.FramelessWindowHint | Qt.WindowDoesNotAcceptFocus

    readonly property real iconSize: layout.iconSize
    // icons are rendered once at their largest size and scaled down on the GPU,
    // so the zoom never re-rasterises an SVG mid-animation
    readonly property real maxIcon: Math.ceil(layout.iconSize * layout.maxScale)
    readonly property real capsuleTop: height - backend.bottomMargin - backend.capsuleHeight
    readonly property real baseline: height - backend.bottomMargin - backend.capsulePadding
    // every geometry binding reads this, so all of them re-evaluate once per layout frame
    readonly property int f: layout.frame

    onWidthChanged: layout.setViewWidth(width)
    Component.onCompleted: layout.setViewWidth(width)

    FrameAnimation {
        running: root.layout.animating
        onTriggered: root.layout.advance(frameTime)
    }

    // KWin's minimise/restore animations aim at the icons: tell it where they are once settled
    Connections {
        target: root.layout
        function onAnimatingChanged() {
            if (!root.layout.animating) {
                for (let i = 0; i < tasksRepeater.count; ++i) {
                    root.backend.publishGeometry(i, tasksRepeater.itemAt(i));
                }
            }
        }
    }

    SystemPalette {
        id: pal
        colorGroup: SystemPalette.Active
    }

    Item {
        id: scene
        anchors.fill: parent

        HoverHandler {
            onPointChanged: {
                if (hovered) {
                    root.layout.pointerMoved(point.position.x);
                }
            }
            onHoveredChanged: {
                if (!hovered) {
                    root.layout.pointerLeft();
                }
            }
        }

        // Everything visible slides down when the dock dodges a window. The HoverHandler above
        // stays put, so the 1 px edge strip left while hidden still sees the pointer.
        Item {
            id: visual
            anchors.fill: parent
            transform: Translate {
                y: root.layout.hideOffset
            }

        // the glass shelf; KWin blurs what is behind it (see DockBackend::updateRegions)
        Rectangle {
            x: (root.f, root.layout.contentLeft - root.backend.capsulePadding)
            y: root.capsuleTop
            width: (root.f, root.layout.contentRight - root.layout.contentLeft + 2 * root.backend.capsulePadding)
            height: root.backend.capsuleHeight
            radius: Math.min(height * 0.32, 18)
            // True Glass: the KWin effect draws the shelf, so no fill or border of our own
            color: root.backend.glassActive ? "transparent" : Qt.rgba(pal.window.r, pal.window.g, pal.window.b, root.backend.shelfOpacity)
            border.width: root.backend.glassActive ? 0 : 1
            border.color: Qt.rgba(1, 1, 1, 0.13)
            antialiasing: true

            // right-click on the empty shelf: the dock's own menu (Dock Settings…).
            // Tap handlers grab passively, so a right-click on an icon reaches this one too:
            // leave it to the icon's own menu when a dock item is under the point.
            TapHandler {
                acceptedButtons: Qt.RightButton
                onTapped: eventPoint => {
                    const p = parent.mapToItem(visual, eventPoint.position.x, eventPoint.position.y);
                    if (visual.childAt(p.x, p.y)?.key !== undefined) {
                        return;
                    }
                    root.backend.showShelfMenu(parent, eventPoint.position.x, eventPoint.position.y);
                }
            }
        }

        Repeater {
            model: root.backend.dividerKeys
            delegate: Rectangle {
                required property string modelData
                width: 1
                height: root.iconSize * 0.62
                x: (root.f, root.layout.slotCenter(modelData)) - 0.5
                y: root.baseline - root.iconSize / 2 - height / 2
                color: Qt.rgba(1, 1, 1, 0.22)
                opacity: (root.f, root.layout.slotPresence(modelData))
            }
        }

        Repeater {
            id: tasksRepeater
            model: root.backend.tasksModel
            delegate: DockItem {
                id: task
                required property int index
                required property var model
                key: root.backend.rowKeys[index] ?? ""
                iconSource: root.backend.themed(model.decoration, root.backend.iconEpoch)
                label: model.AppName || model.display || ""
                running: model.IsWindow === true || (model.ChildCount ?? 0) > 0
                active: model.IsActive === true
                attention: model.IsStartup === true || model.IsDemandingAttention === true
                onClicked: root.backend.activate(index, task)
                onMiddleClicked: root.backend.newInstance(index)
                onMenuRequested: (px, py) => root.backend.showMenu(index, task, px, py)
                onDragStarted: root.backend.beginDrag(index)
                onDragMoved: sceneX => root.backend.dragTo(sceneX)
                onDragEnded: root.backend.endDrag()
            }
        }

        DockItem {
            id: trash
            key: "::trash"
            iconSource: root.backend.themed(root.backend.trashFull ? "user-trash-full" : "user-trash", root.backend.iconEpoch)
            label: "Trash"
            onClicked: root.backend.openTrash()
            onMenuRequested: (px, py) => root.backend.showTrashMenu(trash, px, py)
        }
        } // visual
    }

    component DockItem: Item {
        id: item

        property string key
        property var iconSource
        property string label
        property bool running: false
        property bool active: false
        property bool attention: false
        property real bounce: 0

        signal clicked()
        signal middleClicked()
        signal menuRequested(real px, real py)
        signal dragStarted()
        signal dragMoved(real sceneX)
        signal dragEnded()

        readonly property real size: (root.f, root.layout.slotSize(key))
        x: (root.f, root.layout.slotLeft(key))
        y: root.baseline - size
        width: size
        height: size
        opacity: (root.f, root.layout.slotPresence(key))

        Kirigami.Icon {
            width: root.maxIcon
            height: root.maxIcon
            source: item.iconSource
            roundToIconSize: false
            smooth: true
            active: false
            transform: [
                Scale {
                    xScale: item.size / root.maxIcon
                    yScale: item.size / root.maxIcon
                },
                Translate {
                    y: -item.bounce
                }
            ]
        }

        // running indicator, in the shelf below the icon
        Rectangle {
            visible: item.running
            width: 5
            height: 5
            radius: 2.5
            x: (item.width - width) / 2
            y: item.height + (root.backend.capsulePadding - height) / 2 + 0.5
            color: Qt.rgba(pal.windowText.r, pal.windowText.g, pal.windowText.b, item.active ? 0.95 : 0.5)
        }

        // name label above the hovered icon
        Rectangle {
            readonly property bool shown: root.layout.hoveredKey === item.key && root.backend.draggingRow < 0
            opacity: shown ? 1 : 0
            visible: opacity > 0
            Behavior on opacity {
                NumberAnimation { duration: 110 }
            }
            width: name.implicitWidth + 20
            height: name.implicitHeight + 10
            radius: 7
            x: (item.width - width) / 2
            y: -height - 9 - item.bounce
            color: Qt.rgba(0.07, 0.08, 0.10, 0.88)
            border.width: 1
            border.color: Qt.rgba(1, 1, 1, 0.12)
            Text {
                id: name
                anchors.centerIn: parent
                text: item.label
                color: "#f2f4f8"
                font.pixelSize: 13
            }
        }

        // launch / attention bounce
        SequentialAnimation on bounce {
            running: item.attention
            loops: Animation.Infinite
            alwaysRunToEnd: true
            NumberAnimation { to: root.iconSize * 0.42; duration: 260; easing.type: Easing.OutQuad }
            NumberAnimation { to: 0; duration: 260; easing.type: Easing.InQuad }
            PauseAnimation { duration: 90 }
        }

        TapHandler {
            acceptedButtons: Qt.LeftButton
            onTapped: item.clicked()
        }
        TapHandler {
            acceptedButtons: Qt.MiddleButton
            onTapped: item.middleClicked()
        }
        TapHandler {
            acceptedButtons: Qt.RightButton
            onTapped: eventPoint => item.menuRequested(eventPoint.position.x, eventPoint.position.y)
        }
        DragHandler {
            target: null
            yAxis.enabled: false
            onActiveChanged: active ? item.dragStarted() : item.dragEnded()
            onCentroidChanged: {
                if (active) {
                    item.dragMoved(item.mapToItem(scene, centroid.position.x, 0).x);
                }
            }
        }
    }
}
