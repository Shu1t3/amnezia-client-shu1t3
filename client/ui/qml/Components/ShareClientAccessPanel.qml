import QtQuick
import QtQuick.Layouts

import "../Controls2"
import "../Controls2/TextTypes"

ColumnLayout {
    id: root

    property bool accessDisabled
    property bool canExport
    property var formats: []
    property int formatIndex: 0

    signal enabledRequested(bool enabled)
    signal exportRequested(bool replace, int formatIndex)

    spacing: 8

    BodyTextType {
        Layout.fillWidth: true
        text: root.accessDisabled ? qsTr("VPN access disabled") : qsTr("VPN access active")
        wrapMode: Text.Wrap
    }

    DropDownType {
        id: formatSelector

        Layout.fillWidth: true

        drawerHeight: 0.4375
        text: root.formats[root.formatIndex] ? root.formats[root.formatIndex].name : ""
        descriptionText: qsTranslate("PageShare", "Connection format")
        headerText: descriptionText

        listView: RadioListType {
            model: root.formats
            currentValue: formatSelector.text

            onActivated: function(index) {
                root.formatIndex = index
                formatSelector.close()
            }
        }
    }

    ButtonType {
        Layout.fillWidth: true

        variant: ButtonType.Secondary
        text: root.accessDisabled ? qsTr("Activate access") : qsTr("Deactivate access")

        onClicked: root.enabledRequested(root.accessDisabled)
    }

    ButtonType {
        Layout.fillWidth: true

        enabled: root.canExport
        variant: ButtonType.Secondary
        text: qsTr("Export config again")

        onClicked: root.exportRequested(false, root.formatIndex)
    }

    BodyTextType {
        Layout.fillWidth: true

        visible: !root.canExport
        text: qsTr("This Mac has no saved copy of the AmneziaWG config. Replace the access to create a new copy.")
        wrapMode: Text.Wrap
    }

    ButtonType {
        Layout.fillWidth: true

        variant: ButtonType.Secondary
        text: qsTr("Replace access and export")

        onClicked: root.exportRequested(true, root.formatIndex)
    }
}
