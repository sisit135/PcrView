import QtQuick
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import org.kde.plasma.components as PC3
import org.kde.plasma.core as PlasmaCore
import org.kde.plasma.plasmoid

PlasmoidItem {
    id: root
    readonly property bool darkBackground: Kirigami.Theme.backgroundColor.hslLightness < 0.5
    readonly property color errorColor: darkBackground ? "#ff7770" : "#bc2825"
    readonly property color warningColor: darkBackground ? "#ff9c43" : "#a95100"
    Plasmoid.icon: Plasmoid.configuration.iconName
    preferredRepresentation: fullRepresentation
    Layout.minimumWidth: Kirigami.Units.gridUnit * 16
    Layout.preferredWidth: Kirigami.Units.gridUnit * 24
    Layout.preferredHeight: fullRepresentationItem?.implicitHeight ?? Kirigami.Units.gridUnit
    toolTipMainText: "PcrView"
    toolTipSubText: {
        if (Plasmoid.pcrError.length > 0) return Plasmoid.pcrError
        let lines = []
        for (const record of Plasmoid.pcrRows)
            lines.push("PCR " + record.index + " (" + record.bank + "): " + record.value)
        if (Plasmoid.pcrUpdated.length > 0)
            lines.push(i18n("Updated: %1", Plasmoid.pcrUpdated))
        return lines.join("\n")
    }
    Plasmoid.contextualActions: [
        PlasmaCore.Action {
            text: i18n("Refresh")
            icon.name: "view-refresh"
            enabled: !Plasmoid.pcrBusy
            onTriggered: Plasmoid.refreshPcrs()
        }
    ]
    Binding {
        target: Plasmoid
        property: "pcrSettings"
        value: ({
            selection: Plasmoid.configuration.selection,
            bank: Plasmoid.configuration.bank,
            backend: Plasmoid.configuration.backend,
            refreshSeconds: Plasmoid.configuration.refreshSeconds,
            sysfsRoot: Plasmoid.configuration.sysfsRoot,
            tcti: Plasmoid.configuration.tcti,
            executable: Plasmoid.configuration.executable
        })
    }
    function shorten(input) {
        const value = String(input)
        const count = Math.max(0, Plasmoid.configuration.valueLength)
        if (count === 0 || value.length <= count) return value
        switch (Plasmoid.configuration.truncateMode) {
        case "suffix": return "…" + value.slice(-count)
        case "middle": {
            const left = Math.ceil(count / 2)
            const right = Math.floor(count / 2)
            return value.slice(0, left) + "…" + (right > 0 ? value.slice(-right) : "")
        }
        default: return value.slice(0, count) + "…"
        }
    }
    fullRepresentation: ColumnLayout {
        spacing: Kirigami.Units.smallSpacing
        Repeater {
            model: Plasmoid.pcrRows
            delegate: ColumnLayout {
                required property var modelData
                Layout.fillWidth: true
                spacing: Kirigami.Units.smallSpacing

                RowLayout {
                    Layout.fillWidth: true
                    spacing: Kirigami.Units.smallSpacing
                    Kirigami.Icon {
                        source: Plasmoid.configuration.iconName
                        Layout.preferredWidth: Kirigami.Units.iconSizes.small
                        Layout.preferredHeight: Kirigami.Units.iconSizes.small
                    }
                    PC3.Label {
                        text: (Plasmoid.configuration.label.length > 0
                               ? Plasmoid.configuration.label + " " : "") + modelData.index
                        textFormat: Text.PlainText
                    }
                    PC3.Label {
                        Layout.fillWidth: true
                        objectName: "pcrDigest"
                        text: root.shorten(modelData.value)
                        color: modelData.allZero ? root.warningColor : Kirigami.Theme.textColor
                        textFormat: Text.PlainText
                        font.family: "monospace"
                        elide: Text.ElideRight
                    }
                }

                PC3.Label {
                    objectName: "emptyPcrWarning"
                    Layout.fillWidth: true
                    visible: modelData.allZero
                    color: root.warningColor
                    linkColor: color
                    textFormat: Text.StyledText
                    wrapMode: Text.WordWrap
                    text: (modelData.index <= 7 ? i18n("Security warning: A boot measurement may be missing.")
                                                : i18n("Security note: An all-zero digest can be normal for an unused PCR."))
                          + ' <a href="https://fwupd.github.io/libfwupdplugin/hsi.html#empty-pcr-in-tpm"><u>'
                          + i18n("Read fwupd’s guidance on empty PCRs") + '</u></a>'
                    onLinkActivated: link => Qt.openUrlExternally(link)
                }
            }
        }
        PC3.Label {
            Layout.fillWidth: true
            objectName: "pcrErrorMessage"
            visible: Plasmoid.pcrError.length > 0
            text: Plasmoid.pcrError
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            color: root.errorColor
        }
        PC3.Label {
            Layout.fillWidth: true
            visible: Plasmoid.pcrError.length === 0 && (Plasmoid.pcrBusy || Plasmoid.pcrSource.length > 0)
            text: Plasmoid.pcrBusy ? i18n("Reading PCRs…") : Plasmoid.pcrSource
            textFormat: Text.PlainText
            font.pointSize: Kirigami.Theme.smallFont.pointSize
            elide: Text.ElideRight
        }
    }
}
