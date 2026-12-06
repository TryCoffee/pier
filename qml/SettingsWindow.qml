// SPDX-License-Identifier: GPL-3.0-or-later
// Pier: the settings window. Every control writes straight to SettingsModel; the running dock
// picks the change up from ~/.config/pierrc and applies it live, so there is no Apply button.
import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

QQC2.ApplicationWindow {
    id: win

    required property QtObject settings

    title: "Dock Settings"
    // wide enough for the form's two-column mode (labels beside the controls), so it all fits
    width: Kirigami.Units.gridUnit * 40
    height: Kirigami.Units.gridUnit * 25
    minimumWidth: Kirigami.Units.gridUnit * 30
    minimumHeight: Kirigami.Units.gridUnit * 22
    visible: true

    // a slider with its value written next to it
    component ValueSlider: RowLayout {
        id: vs
        property alias from: slider.from
        property alias to: slider.to
        property alias stepSize: slider.stepSize
        property real value
        property var format: v => String(v)
        signal moved(real value)
        Layout.fillWidth: true
        // Dragging a slider breaks a `value:` binding, so follow the setting explicitly
        // (e.g. after "Reset to Defaults"), except while the user is dragging it.
        onValueChanged: {
            if (!slider.pressed) {
                slider.value = value;
            }
        }
        QQC2.Slider {
            id: slider
            Layout.fillWidth: true
            Layout.minimumWidth: Kirigami.Units.gridUnit * 10
            Component.onCompleted: value = vs.value
            onMoved: vs.moved(value)
        }
        QQC2.Label {
            text: vs.format(slider.value)
            Layout.minimumWidth: Kirigami.Units.gridUnit * 3.5
            horizontalAlignment: Text.AlignRight
            font.features: { "tnum": 1 }
        }
    }

    QQC2.ScrollView {
        anchors.fill: parent
        contentWidth: availableWidth

        ColumnLayout {
            width: parent.width
            spacing: 0

            Kirigami.FormLayout {
                Layout.fillWidth: true
                Layout.margins: Kirigami.Units.largeSpacing

                Kirigami.Separator {
                    Kirigami.FormData.isSection: true
                    Kirigami.FormData.label: "Size and zoom"
                }
                ValueSlider {
                    Kirigami.FormData.label: "Icon size:"
                    from: 32; to: 96; stepSize: 2
                    value: win.settings.iconSize
                    format: v => Math.round(v) + " px"
                    onMoved: v => win.settings.iconSize = v
                }
                ValueSlider {
                    Kirigami.FormData.label: "Magnification:"
                    from: 1.0; to: 2.5; stepSize: 0.05
                    value: win.settings.maxScale
                    format: v => v <= 1.001 ? "Off" : v.toFixed(2) + "×"
                    onMoved: v => win.settings.maxScale = v
                }
                ValueSlider {
                    Kirigami.FormData.label: "Zoom spread:"
                    from: 1.0; to: 4.0; stepSize: 0.1
                    value: win.settings.reach
                    format: v => v.toFixed(1) + " icons"
                    onMoved: v => win.settings.reach = v
                    QQC2.ToolTip.text: "How many neighbours on each side grow with the icon under the pointer"
                    QQC2.ToolTip.visible: hovered
                    property bool hovered: hoverWatch.hovered
                    HoverHandler { id: hoverWatch }
                }
                ValueSlider {
                    Kirigami.FormData.label: "Icon spacing:"
                    from: 0; to: 20; stepSize: 1
                    value: win.settings.spacing
                    format: v => Math.round(v) + " px"
                    onMoved: v => win.settings.spacing = v
                }

                Kirigami.Separator {
                    Kirigami.FormData.isSection: true
                    Kirigami.FormData.label: "Shelf"
                }
                QQC2.ComboBox {
                    Kirigami.FormData.label: "Style:"
                    Layout.fillWidth: true
                    model: ["Frosted", "True Glass"]
                    currentIndex: win.settings.trueGlass ? 1 : 0
                    onActivated: index => win.settings.trueGlass = (index === 1)
                }
                QQC2.Label {
                    Layout.preferredWidth: Kirigami.Units.gridUnit * 24
                    wrapMode: Text.WordWrap
                    font: Kirigami.Theme.smallFont
                    opacity: 0.7
                    text: !win.settings.trueGlass
                        ? "Blurred, tinted with the colour scheme."
                        : win.settings.trueGlassAvailable
                            ? "Liquid glass: the desktop bends at the shelf's edges. Drawn by KWin (the Pier True Glass effect)."
                            : "Needs the Pier True Glass KWin effect, which is not loaded; the shelf stays frosted until it is."
                }
                ValueSlider {
                    Kirigami.FormData.label: "Opacity:"
                    from: 0; to: 1; stepSize: 0.02
                    value: win.settings.shelfOpacity
                    format: v => Math.round(v * 100) + " %"
                    onMoved: v => win.settings.shelfOpacity = v
                }
                ValueSlider {
                    Kirigami.FormData.label: "Padding:"
                    from: 2; to: 16; stepSize: 1
                    value: win.settings.capsulePadding
                    format: v => Math.round(v) + " px"
                    onMoved: v => win.settings.capsulePadding = v
                }
                ValueSlider {
                    Kirigami.FormData.label: "Gap above screen edge:"
                    from: 0; to: 24; stepSize: 1
                    value: win.settings.bottomMargin
                    format: v => Math.round(v) + " px"
                    onMoved: v => win.settings.bottomMargin = v
                }

                Kirigami.Separator {
                    Kirigami.FormData.isSection: true
                    Kirigami.FormData.label: "Behaviour"
                }
                QQC2.ComboBox {
                    Kirigami.FormData.label: "Visibility:"
                    Layout.fillWidth: true
                    model: ["Dodge windows", "Always visible"]
                    currentIndex: win.settings.dodge ? 0 : 1
                    onActivated: index => win.settings.dodge = (index === 0)
                }
                QQC2.Label {
                    // a fixed width, so a shorter hint does not shrink and re-centre the whole form
                    Layout.preferredWidth: Kirigami.Units.gridUnit * 24
                    wrapMode: Text.WordWrap
                    font: Kirigami.Theme.smallFont
                    opacity: 0.7
                    text: win.settings.dodge
                        ? "Slides away while a window covers it; push the pointer against the bottom edge to bring it back."
                        : "Always on screen; maximised windows stop above it."
                }
                QQC2.ComboBox {
                    id: screenBox
                    Kirigami.FormData.label: "Monitor:"
                    Layout.fillWidth: true
                    model: win.settings.screens.map(s => s === "" ? "Primary monitor" : s)
                    currentIndex: Math.max(0, win.settings.screens.indexOf(win.settings.screen))
                    onActivated: index => win.settings.screen = win.settings.screens[index]
                }
            }

            RowLayout {
                Layout.fillWidth: true
                Layout.margins: Kirigami.Units.largeSpacing
                QQC2.Button {
                    text: "Reset to Defaults"
                    icon.name: "edit-undo"
                    onClicked: win.settings.resetToDefaults()
                    QQC2.ToolTip.text: "Size, zoom, shelf and visibility. Your monitor and pinned apps stay."
                    QQC2.ToolTip.visible: hovered
                    QQC2.ToolTip.delay: Kirigami.Units.toolTipDelay
                }
                Item { Layout.fillWidth: true }
                QQC2.Button {
                    text: "Close"
                    icon.name: "dialog-close"
                    onClicked: win.close()
                }
            }
        }
    }
}
