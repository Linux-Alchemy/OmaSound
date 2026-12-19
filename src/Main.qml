import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

ApplicationWindow {
    id: win
    width: 1200
    height: 800
    minimumWidth: 1200
    minimumHeight: 800
    maximumWidth: 1200
    maximumHeight: 800
    visible: true
    title: "OmaSound"
    color: theme.background

    Material.theme: theme.light ? Material.Light : Material.Dark
    Material.accent: theme.accent
    Material.background: theme.background
    Material.foreground: theme.foreground

    readonly property bool rightToLeft: Qt.application.layoutDirection === Qt.RightToLeft
    readonly property color surfaceColor: theme.colors.lighter_background
        ? theme.colors.lighter_background
        : (theme.light ? Qt.darker(theme.background, 1.04) : Qt.lighter(theme.background, 1.28))
    readonly property color borderColor: Qt.rgba(theme.colors.selection.r, theme.colors.selection.g, theme.colors.selection.b, 0.55)
    readonly property color mutedColor: theme.colors.muted || theme.foreground

    property bool allowClose: false
    property bool saveStartBlank: false
    readonly property bool typing: saveDialog.opened || unsavedDialog.opened || help.opened

    onClosing: function (close) {
        if (!win.allowClose && backend.dirty) {
            close.accepted = false;
            backend.requestQuit();
        }
    }

    Connections {
        target: backend
        function onOpenSaveDialog(suggestedName, startBlank) {
            win.saveStartBlank = startBlank;
            nameField.text = suggestedName;
            Qt.callLater(saveDialog.open);
        }
        function onQuitApproved() {
            win.allowClose = true;
            Qt.quit();
        }
        function onPendingChanged() {
            if (backend.hasPendingAction && !saveDialog.opened)
                unsavedDialog.open();
            else if (!backend.hasPendingAction && unsavedDialog.opened)
                unsavedDialog.close();
        }
    }

    // Single-key shortcuts pause while a dialog or popup has focus.
    Shortcut { sequence: "?"; enabled: !saveDialog.opened && !unsavedDialog.opened; onActivated: help.opened ? help.close() : help.open() }
    Shortcut { sequence: "Space"; enabled: !win.typing; onActivated: backend.toggleEq() }
    Shortcut { sequence: "P"; enabled: !win.typing; onActivated: backend.toggleSignal() }
    Shortcut { sequence: "M"; enabled: !win.typing; onActivated: backend.toggleMute() }
    Shortcut { sequence: "F"; enabled: !win.typing; onActivated: backend.flattenEq() }
    Shortcut { sequence: "N"; enabled: !win.typing; onActivated: backend.requestNewProfile() }
    Shortcut { sequence: "S"; enabled: !win.typing && backend.dirty; onActivated: backend.requestSave() }
    Shortcut { sequence: "Up"; enabled: !win.typing; onActivated: backend.requestPreviousProfile() }
    Shortcut { sequence: "Down"; enabled: !win.typing; onActivated: backend.requestNextProfile() }
    Shortcut { sequence: "Escape"; enabled: !win.typing && backend.dirty; onActivated: backend.revertChanges() }
    Shortcut { sequence: "Q"; enabled: !win.typing; onActivated: backend.requestQuit() }

    function formatDb(value) {
        var lang = translator.language;
        void lang;
        var text = Math.abs(value) < 0.05 ? "0.0" : value.toLocaleString(Qt.locale(), "f", 1);
        return value > 0.05 ? "+" + text : text;
    }

    Item {
        anchors.fill: parent
        LayoutMirroring.enabled: win.rightToLeft
        LayoutMirroring.childrenInherit: true

        RowLayout {
            anchors.fill: parent
            spacing: 0

            // Left rail: saved output profiles.
            Rectangle {
                Layout.preferredWidth: 232
                Layout.fillHeight: true
                color: win.surfaceColor

                ColumnLayout {
                    anchors.fill: parent
                    anchors.topMargin: 20
                    anchors.bottomMargin: 16
                    anchors.leftMargin: 14
                    anchors.rightMargin: 14
                    spacing: 12

                    RowLayout {
                        Layout.fillWidth: true
                        Layout.leftMargin: 6
                        Layout.rightMargin: 2

                        Label {
                            Layout.fillWidth: true
                            text: qsTr("Profiles")
                            textFormat: Text.PlainText
                            font.pixelSize: 12
                            font.weight: Font.DemiBold
                            color: win.mutedColor
                        }

                        ToolButton {
                            id: newProfileButton
                            objectName: "newProfileButton"
                            text: "+"
                            implicitWidth: 30
                            implicitHeight: 30
                            Material.roundedScale: theme.radius
                            focusPolicy: Qt.NoFocus
                            Accessible.name: qsTr("New profile")
                            onClicked: backend.requestNewProfile()
                        }
                    }

                    ListView {
                        id: profileList
                        objectName: "profileList"
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        clip: true
                        spacing: 2
                        model: backend.profiles
                        currentIndex: backend.activeProfileIndex

                        delegate: Rectangle {
                            id: row
                            required property int index
                            required property var modelData
                            readonly property bool selected: index === backend.activeProfileIndex
                            width: ListView.view.width
                            height: 38
                            radius: Math.min(4, theme.radius)
                            color: row.selected ? theme.colors.selection : (rowHover.hovered ? Qt.rgba(theme.colors.selection.r, theme.colors.selection.g, theme.colors.selection.b, 0.35) : "transparent")

                            HoverHandler { id: rowHover }

                            // Crisp Omarchy accent bar marks the active profile.
                            Rectangle {
                                width: 3
                                height: 18
                                radius: Math.min(2, theme.radius)
                                anchors.left: parent.left
                                anchors.leftMargin: 4
                                anchors.verticalCenter: parent.verticalCenter
                                color: theme.accent
                                visible: row.selected
                            }

                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 14
                                anchors.rightMargin: 10
                                spacing: 8

                                Label {
                                    Layout.fillWidth: true
                                    text: row.modelData.name
                                    textFormat: Text.PlainText
                                    elide: Text.ElideRight
                                    font.weight: row.selected ? Font.Medium : Font.Normal
                                    color: theme.foreground
                                }

                                Rectangle {
                                    Layout.preferredWidth: 6
                                    Layout.preferredHeight: 6
                                    radius: 3
                                    color: theme.accent
                                    visible: row.selected && backend.dirty
                                }
                            }

                            MouseArea {
                                anchors.fill: parent
                                onClicked: backend.requestSelectProfile(row.index)
                            }
                        }
                    }

                    // Quiet footer: keyboard legend trigger and synthetic indicator.
                    RowLayout {
                        Layout.fillWidth: true
                        Layout.leftMargin: 6
                        Layout.rightMargin: 6
                        spacing: 8

                        Label {
                            text: qsTr("? Shortcuts")
                            textFormat: Text.PlainText
                            font.pixelSize: 12
                            color: win.mutedColor

                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: help.open()
                            }
                        }

                        Item { Layout.fillWidth: true }

                        Label {
                            text: qsTr("Fixture")
                            textFormat: Text.PlainText
                            font.pixelSize: 11
                            color: win.mutedColor
                        }
                    }
                }

                // Hairline separator between the rail and main canvas.
                Rectangle {
                    width: 1
                    anchors.top: parent.top
                    anchors.bottom: parent.bottom
                    anchors.right: parent.right
                    color: win.borderColor
                }
            }

            // Right workspace: output device/volume and 10-band equalizer.
            Item {
                Layout.fillWidth: true
                Layout.fillHeight: true

                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 28
                    spacing: 20

                    // Storage error banner — completely absent when persistence is healthy.
                    Rectangle {
                        id: storageBanner
                        objectName: "storageBanner"
                        Layout.fillWidth: true
                        visible: backend.storageError !== ""
                        implicitHeight: bannerRow.implicitHeight + 16
                        radius: theme.radius
                        color: win.surfaceColor
                        border.color: theme.colors.red || theme.accent
                        border.width: 1

                        Rectangle {
                            width: 3
                            anchors.top: parent.top
                            anchors.bottom: parent.bottom
                            anchors.left: parent.left
                            anchors.topMargin: 6
                            anchors.bottomMargin: 6
                            anchors.leftMargin: 4
                            radius: Math.min(2, theme.radius)
                            color: theme.colors.red || theme.accent
                        }

                        RowLayout {
                            id: bannerRow
                            anchors.left: parent.left
                            anchors.right: parent.right
                            anchors.verticalCenter: parent.verticalCenter
                            anchors.leftMargin: 16
                            anchors.rightMargin: 12
                            spacing: 12

                            Label {
                                objectName: "storageErrorLabel"
                                Layout.fillWidth: true
                                text: backend.storageError
                                textFormat: Text.PlainText
                                wrapMode: Text.Wrap
                                font.pixelSize: 12
                                color: theme.foreground
                            }

                            Button {
                                objectName: "storageActionButton"
                                text: backend.storageBlocked ? qsTr("Retry") : qsTr("Dismiss")
                                flat: true
                                Material.roundedScale: theme.radius
                                focusPolicy: Qt.NoFocus
                                onClicked: backend.storageBlocked ? backend.retryLoad() : backend.clearStorageError()
                            }
                        }
                    }

                    // Output device & volume strip — always independent of EQ profiles.
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 14

                        ComboBox {
                            id: deviceBox
                            objectName: "deviceBox"
                            Layout.preferredWidth: 265
                            model: backend.devices
                            currentIndex: backend.deviceIndex
                            Material.roundedScale: theme.radius
                            focusPolicy: Qt.NoFocus
                            Accessible.name: qsTr("Output device")
                            onActivated: function (idx) { backend.selectDevice(idx) }
                            contentItem: Label {
                                leftPadding: 12
                                rightPadding: deviceBox.indicator.width + 8
                                text: deviceBox.displayText
                                textFormat: Text.PlainText
                                verticalAlignment: Text.AlignVCenter
                                elide: Text.ElideRight
                                color: theme.foreground
                            }
                        }

                        Button {
                            id: muteButton
                            objectName: "muteButton"
                            text: backend.muted ? qsTr("Muted") : qsTr("Mute")
                            flat: !backend.muted
                            highlighted: backend.muted
                            Material.roundedScale: theme.radius
                            focusPolicy: Qt.NoFocus
                            onClicked: backend.toggleMute()
                            background: Rectangle {
                                implicitWidth: 68
                                implicitHeight: 36
                                radius: theme.radius
                                color: backend.muted
                                    ? (muteButton.down ? Qt.darker(theme.accent, 1.15) : theme.accent)
                                    : (muteButton.hovered ? Qt.rgba(theme.colors.selection.r, theme.colors.selection.g, theme.colors.selection.b, 0.4) : "transparent")
                            }
                            contentItem: Label {
                                text: muteButton.text
                                textFormat: Text.PlainText
                                font: muteButton.font
                                color: backend.muted ? theme.accentForeground : theme.foreground
                                horizontalAlignment: Text.AlignHCenter
                                verticalAlignment: Text.AlignVCenter
                            }
                        }

                        Slider {
                            id: volumeSlider
                            objectName: "volumeSlider"
                            Layout.fillWidth: true
                            from: 0
                            to: 100
                            stepSize: 1
                            value: backend.volume
                            opacity: backend.muted ? 0.45 : 1.0
                            Accessible.name: qsTr("Output volume")
                            onMoved: backend.setVolume(Math.round(value))

                            Behavior on opacity {
                                NumberAnimation { duration: 140; easing.type: Easing.OutCubic }
                            }
                        }

                        Label {
                            id: volumeLabel
                            objectName: "volumeLabel"
                            Layout.preferredWidth: 42
                            horizontalAlignment: Text.AlignRight
                            text: {
                                var lang = translator.language;
                                void lang;
                                return backend.volume.toLocaleString(Qt.locale(), "f", 0) + "%";
                            }
                            textFormat: Text.PlainText
                            color: backend.muted ? win.mutedColor : theme.foreground
                        }
                    }

                    Rectangle {
                        Layout.fillWidth: true
                        Layout.preferredHeight: 1
                        color: win.borderColor
                    }

                    // Active profile header and EQ controls.
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 10

                        Label {
                            objectName: "profileHeading"
                            text: backend.activeProfileName !== "" ? backend.activeProfileName : qsTr("Output EQ")
                            textFormat: Text.PlainText
                            font.pixelSize: 22
                            font.weight: Font.Medium
                            elide: Text.ElideRight
                            Layout.maximumWidth: 260
                        }

                        Label {
                            objectName: "modifiedBadge"
                            visible: backend.dirty
                            text: qsTr("Modified")
                            textFormat: Text.PlainText
                            font.pixelSize: 12
                            color: theme.accent
                            Layout.leftMargin: 4
                        }

                        Item { Layout.fillWidth: true }

                        Button {
                            objectName: "revertButton"
                            visible: backend.dirty
                            text: qsTr("Revert")
                            flat: true
                            Material.roundedScale: theme.radius
                            focusPolicy: Qt.NoFocus
                            onClicked: backend.revertChanges()
                        }

                        Button {
                            id: saveButton
                            objectName: "saveButton"
                            visible: backend.dirty
                            text: backend.activeProfileIndex >= 0 && !backend.activeProfileFactory ? qsTr("Save") : qsTr("Save as…")
                            highlighted: true
                            leftPadding: 14
                            rightPadding: 14
                            Material.roundedScale: theme.radius
                            focusPolicy: Qt.NoFocus
                            onClicked: backend.requestSave()
                            background: Rectangle {
                                implicitHeight: 34
                                radius: theme.radius
                                color: saveButton.down ? Qt.darker(theme.accent, 1.15) : theme.accent
                            }
                            contentItem: Label {
                                text: saveButton.text
                                textFormat: Text.PlainText
                                font: saveButton.font
                                color: theme.accentForeground
                                horizontalAlignment: Text.AlignHCenter
                                verticalAlignment: Text.AlignVCenter
                            }
                        }

                        Button {
                            objectName: "flatButton"
                            text: qsTr("Flat")
                            flat: true
                            Material.roundedScale: theme.radius
                            focusPolicy: Qt.NoFocus
                            onClicked: backend.flattenEq()
                        }

                        Switch {
                            id: eqSwitch
                            objectName: "eqSwitch"
                            text: qsTr("EQ")
                            checked: backend.eqEnabled
                            focusPolicy: Qt.NoFocus
                            onToggled: backend.setEqEnabled(checked)
                        }
                    }

                    // Live segmented spectrum analyzer bay (80s hi-fi / cliamp style).
                    Rectangle {
                        objectName: "spectrumBay"
                        Layout.fillWidth: true
                        Layout.preferredHeight: 124
                        color: win.surfaceColor
                        border.color: win.borderColor
                        border.width: 1
                        radius: theme.radius

                        ColumnLayout {
                            anchors.fill: parent
                            anchors.topMargin: 10
                            anchors.bottomMargin: 12
                            anchors.leftMargin: 16
                            anchors.rightMargin: 16
                            spacing: 6

                            RowLayout {
                                Layout.fillWidth: true

                                Label {
                                    text: qsTr("Output spectrum")
                                    textFormat: Text.PlainText
                                    font.pixelSize: 11
                                    font.weight: Font.DemiBold
                                    color: win.mutedColor
                                }

                                Item { Layout.fillWidth: true }

                                Label {
                                    objectName: "signalToggle"
                                    text: backend.signalActive ? qsTr("Stop demo") : qsTr("Demo signal")
                                    textFormat: Text.PlainText
                                    font.pixelSize: 11
                                    color: backend.signalActive ? theme.accent : win.mutedColor

                                    MouseArea {
                                        anchors.fill: parent
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: backend.toggleSignal()
                                    }
                                }
                            }

                            Item {
                                Layout.fillWidth: true
                                Layout.fillHeight: true
                                LayoutMirroring.enabled: false
                                LayoutMirroring.childrenInherit: true

                                RowLayout {
                                    anchors.fill: parent
                                    spacing: 4
                                    uniformCellSizes: true

                                    Repeater {
                                        model: 30
                                        delegate: Item {
                                            id: barColumn
                                            required property int index
                                            readonly property real level: backend.spectrum[barColumn.index]
                                            readonly property real peak: backend.spectrumPeaks[barColumn.index]
                                            readonly property int segments: 12
                                            readonly property int litCount: Math.round(level * segments)
                                            readonly property int peakSegment: peak > 0.04 ? Math.min(segments - 1, Math.floor(peak * segments)) : -1
                                            Layout.fillWidth: true
                                            Layout.fillHeight: true

                                            Column {
                                                anchors.fill: parent
                                                spacing: 2

                                                Repeater {
                                                    model: barColumn.segments
                                                    delegate: Rectangle {
                                                        required property int index
                                                        // Top-to-bottom layout: invert index so segment 0 is the floor.
                                                        readonly property int segFromBottom: barColumn.segments - 1 - index
                                                        readonly property bool lit: segFromBottom < barColumn.litCount
                                                        readonly property bool isPeak: segFromBottom === barColumn.peakSegment
                                                        readonly property color segColor: segFromBottom >= 10
                                                            ? (theme.colors.red || theme.accent)
                                                            : (segFromBottom >= 8 ? (theme.colors.orange || theme.accent) : theme.accent)
                                                        width: barColumn.width
                                                        height: Math.max(2, (barColumn.height - (barColumn.segments - 1) * 2) / barColumn.segments)
                                                        radius: Math.min(1, theme.radius)
                                                        color: isPeak || lit
                                                            ? segColor
                                                            : Qt.rgba(theme.colors.selection.r, theme.colors.selection.g, theme.colors.selection.b, 0.22)
                                                        opacity: isPeak ? 1.0 : (lit ? 0.88 : 1.0)
                                                    }
                                                }
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }

                    // 10-band output equalizer deck (always left-to-right low to high Hz).
                    Rectangle {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        color: win.surfaceColor
                        border.color: win.borderColor
                        border.width: 1
                        radius: theme.radius

                        Item {
                            anchors.fill: parent
                            anchors.margins: 20
                            LayoutMirroring.enabled: false
                            LayoutMirroring.childrenInherit: true

                            RowLayout {
                                anchors.fill: parent
                                spacing: 12

                                // Left dB scale aligned to slider track.
                                ColumnLayout {
                                    Layout.fillHeight: true
                                    Layout.preferredWidth: 34
                                    Layout.topMargin: 24
                                    Layout.bottomMargin: 22

                                    Label {
                                        text: "+12"
                                        textFormat: Text.PlainText
                                        font.pixelSize: 11
                                        color: win.mutedColor
                                        Layout.alignment: Qt.AlignRight
                                    }
                                    Item { Layout.fillHeight: true }
                                    Label {
                                        text: "0 dB"
                                        textFormat: Text.PlainText
                                        font.pixelSize: 11
                                        color: win.mutedColor
                                        Layout.alignment: Qt.AlignRight
                                    }
                                    Item { Layout.fillHeight: true }
                                    Label {
                                        text: "-12"
                                        textFormat: Text.PlainText
                                        font.pixelSize: 11
                                        color: win.mutedColor
                                        Layout.alignment: Qt.AlignRight
                                    }
                                }

                                // Bands container with 0 dB center hairline.
                                Item {
                                    Layout.fillWidth: true
                                    Layout.fillHeight: true

                                    Rectangle {
                                        anchors.left: parent.left
                                        anchors.right: parent.right
                                        y: Math.round(24 + (parent.height - 46) / 2)
                                        height: 1
                                        color: win.borderColor
                                    }

                                    RowLayout {
                                        anchors.fill: parent
                                        uniformCellSizes: true
                                        spacing: 4
                                        opacity: backend.eqEnabled ? 1.0 : 0.42

                                        Behavior on opacity {
                                            NumberAnimation { duration: 160; easing.type: Easing.OutCubic }
                                        }

                                        Repeater {
                                            model: 10
                                            delegate: ColumnLayout {
                                                id: band
                                                required property int index
                                                readonly property real gain: backend.gains[band.index]
                                                Layout.fillWidth: true
                                                Layout.fillHeight: true
                                                spacing: 6

                                                Label {
                                                    Layout.alignment: Qt.AlignHCenter
                                                    Layout.preferredHeight: 18
                                                    text: win.formatDb(band.gain)
                                                    textFormat: Text.PlainText
                                                    font.pixelSize: 11
                                                    color: backend.eqEnabled && Math.abs(band.gain) > 0.05 ? theme.accent : win.mutedColor
                                                }

                                                Slider {
                                                    id: bandSlider
                                                    objectName: "bandSlider_" + band.index
                                                    Layout.alignment: Qt.AlignHCenter
                                                    Layout.fillHeight: true
                                                    orientation: Qt.Vertical
                                                    from: -12
                                                    to: 12
                                                    stepSize: 0.5
                                                    value: band.gain
                                                    focusPolicy: Qt.NoFocus
                                                    Accessible.name: backend.frequencyLabels[band.index] + " Hz"
                                                    onMoved: backend.setBandGain(band.index, value)
                                                }

                                                Label {
                                                    Layout.alignment: Qt.AlignHCenter
                                                    Layout.preferredHeight: 16
                                                    text: backend.frequencyLabels[band.index]
                                                    textFormat: Text.PlainText
                                                    font.pixelSize: 11
                                                    color: win.mutedColor
                                                }
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    // Modal dialog for naming a new or copied output profile.
    Dialog {
        id: saveDialog
        objectName: "saveDialog"
        anchors.centerIn: Overlay.overlay
        modal: true
        title: win.saveStartBlank ? qsTr("New profile") : qsTr("Save profile")
        Material.roundedScale: theme.radius
        background: Rectangle {
            color: theme.background
            border.color: theme.colors.selection
            radius: theme.radius
        }
        footer: DialogButtonBox {
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true
            background: Item {}

            Button {
                text: qsTr("Cancel")
                flat: true
                Material.roundedScale: theme.radius
                DialogButtonBox.buttonRole: DialogButtonBox.RejectRole
            }
            Button {
                id: confirmSaveButton
                objectName: "confirmSaveButton"
                text: qsTr("Save")
                highlighted: true
                leftPadding: 14
                rightPadding: 14
                Material.roundedScale: theme.radius
                DialogButtonBox.buttonRole: DialogButtonBox.AcceptRole
                background: Rectangle {
                    implicitHeight: 34
                    radius: theme.radius
                    color: confirmSaveButton.down ? Qt.darker(theme.accent, 1.15) : theme.accent
                }
                contentItem: Label {
                    text: confirmSaveButton.text
                    textFormat: Text.PlainText
                    font: confirmSaveButton.font
                    color: theme.accentForeground
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                }
            }
        }
        onOpened: {
            nameField.forceActiveFocus();
            nameField.selectAll();
        }
        onRejected: {
            backend.clearSaveError();
            if (backend.hasPendingAction)
                backend.resolvePending("keep");
        }
        onAccepted: {
            if (!backend.saveProfileAs(nameField.text, win.saveStartBlank))
                Qt.callLater(saveDialog.open);
        }

        ColumnLayout {
            implicitWidth: 340
            spacing: 10
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true

            TextField {
                id: nameField
                objectName: "nameField"
                Layout.preferredWidth: 320
                Layout.minimumWidth: 320
                Layout.fillWidth: true
                maximumLength: 128
                placeholderText: qsTr("Profile name")
                Material.roundedScale: theme.radius
                onTextEdited: backend.clearSaveError()
                onAccepted: saveDialog.accept()
            }

            Label {
                objectName: "saveErrorLabel"
                Layout.fillWidth: true
                visible: backend.saveError !== ""
                text: backend.saveError
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                font.pixelSize: 12
                color: theme.colors.red || theme.accent
            }
        }
    }

    // Modal dialog when switching profiles or closing with unsaved EQ edits.
    Dialog {
        id: unsavedDialog
        objectName: "unsavedDialog"
        anchors.centerIn: Overlay.overlay
        modal: true
        title: qsTr("Unsaved changes")
        Material.roundedScale: theme.radius
        background: Rectangle {
            color: theme.background
            border.color: theme.colors.selection
            radius: theme.radius
        }
        onRejected: backend.resolvePending("keep")

        ColumnLayout {
            implicitWidth: 360
            spacing: 18
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true

            Label {
                Layout.preferredWidth: 340
                Layout.minimumWidth: 340
                Layout.fillWidth: true
                text: qsTr("Save your equalizer changes before continuing?")
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                color: theme.foreground
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 8

                Button {
                    objectName: "discardButton"
                    text: qsTr("Discard")
                    flat: true
                    Material.roundedScale: theme.radius
                    onClicked: {
                        unsavedDialog.close();
                        backend.resolvePending("discard");
                    }
                }

                Item { Layout.fillWidth: true }

                Button {
                    objectName: "keepEditingButton"
                    text: qsTr("Keep editing")
                    flat: true
                    Material.roundedScale: theme.radius
                    onClicked: {
                        unsavedDialog.close();
                        backend.resolvePending("keep");
                    }
                }

                Button {
                    id: resolveSaveButton
                    objectName: "resolveSaveButton"
                    text: qsTr("Save")
                    highlighted: true
                    leftPadding: 14
                    rightPadding: 14
                    Material.roundedScale: theme.radius
                    onClicked: {
                        unsavedDialog.close();
                        backend.resolvePending("save");
                    }
                    background: Rectangle {
                        implicitHeight: 34
                        radius: theme.radius
                        color: resolveSaveButton.down ? Qt.darker(theme.accent, 1.15) : theme.accent
                    }
                    contentItem: Label {
                        text: resolveSaveButton.text
                        textFormat: Text.PlainText
                        font: resolveSaveButton.font
                        color: theme.accentForeground
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                    }
                }
            }
        }
    }

    // Keyboard shortcuts overlay (Omarchy standard `?`).
    Popup {
        id: help
        objectName: "help"
        anchors.centerIn: Overlay.overlay
        modal: true
        focus: true
        padding: 24
        background: Rectangle {
            color: theme.background
            border.color: theme.colors.selection
            radius: theme.radius
        }

        ColumnLayout {
            spacing: 8
            LayoutMirroring.enabled: win.rightToLeft
            LayoutMirroring.childrenInherit: true

            Repeater {
                model: [
                    { keys: "Space", action: qsTr("Toggle equalizer") },
                    { keys: "P", action: qsTr("Toggle demo signal") },
                    { keys: "M", action: qsTr("Mute or unmute output") },
                    { keys: "F", action: qsTr("Flatten all bands") },
                    { keys: "Up / Down", action: qsTr("Switch profile") },
                    { keys: "N", action: qsTr("New profile") },
                    { keys: "S", action: qsTr("Save changes") },
                    { keys: "Esc", action: qsTr("Revert unsaved changes") },
                    { keys: "?", action: qsTr("Show or hide the shortcuts") },
                    { keys: "Q", action: qsTr("Quit") }
                ]
                delegate: RowLayout {
                    required property var modelData
                    spacing: 24

                    Label {
                        Layout.preferredWidth: 88
                        text: modelData.keys
                        textFormat: Text.PlainText
                        color: theme.accent
                        font.bold: true
                    }
                    Label {
                        text: modelData.action
                        textFormat: Text.PlainText
                    }
                }
            }
        }
    }
}
