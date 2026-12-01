import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Dialogs

import SortFilterProxyModel 0.2

import PageEnum 1.0
import ContainerProps 1.0
import Style 1.0

import "./"
import "../Controls2"
import "../Controls2/TextTypes"
import "../Components"
import "../Config"


PageType {
    id: root

    enum ConfigType {
        AmneziaConnection,
        OpenVpn,
        WireGuard,
        Awg,
        Xray
    }

    Connections {
        target: ExportController

        function onRevokeConfigFinished() {
            PageController.showBusyIndicator(false)
            PageController.showNotificationMessage(qsTr("Config revoked"))
        }

        function onGenerateConfig(type) {
            PageController.showBusyIndicator(true)
            const containerIndex = ServersUiController.processedContainerIndex
            const serverId = ServersUiController.processedServerId
            const name = clientNameTextField.textField.text
            switch (type) {
            case PageShare.ConfigType.AmneziaConnection:
                ExportController.generateConnectionConfig(serverId, containerIndex, name)
                break
            case PageShare.ConfigType.OpenVpn:
                ExportController.generateOpenVpnConfig(serverId, name)
                break
            case PageShare.ConfigType.WireGuard:
                ExportController.generateWireGuardConfig(serverId, name)
                break
            case PageShare.ConfigType.Awg:
                ExportController.generateAwgConfig(serverId, containerIndex, name)
                break
            case PageShare.ConfigType.Xray:
                ExportController.generateXrayConfig(serverId, name)
                break
            }
            PageController.showBusyIndicator(false)
            if (ExportController.config.length > 0) {
                root.openShareResult(type)
            }
        }

        function onExportErrorOccurred(error) {
            PageController.showBusyIndicator(false)
            PageController.showErrorMessage(error)
        }
    }

    function openShareResult(type) {
        let caption, extension, fileName
        switch (type) {
        case PageShare.ConfigType.AmneziaConnection:
            caption = qsTr("Save AmneziaVPN config")
            extension = ".vpn"
            fileName = "amnezia_config"
            break
        case PageShare.ConfigType.OpenVpn:
            caption = qsTr("Save OpenVPN config")
            extension = ".ovpn"
            fileName = "amnezia_for_openvpn"
            break
        case PageShare.ConfigType.WireGuard:
            caption = qsTr("Save WireGuard config")
            extension = ".conf"
            fileName = "amnezia_for_wireguard"
            break
        case PageShare.ConfigType.Awg:
            caption = qsTr("Save AmneziaWG config")
            extension = ".conf"
            fileName = "amnezia_for_awg"
            break
        case PageShare.ConfigType.Xray:
            caption = qsTr("Save XRay config")
            extension = ".json"
            fileName = "amnezia_for_xray"
            break
        }
        const heading = qsTr("Connection to ") + serverSelector.text
        const description = qsTr("File with connection settings to ") + serverSelector.text
        PageController.goToShareConnectionPage(heading, description, caption, extension, fileName)
    }

    property bool isSearchBarVisible: false
    property bool showContent: false
    property bool shareButtonEnabled: true
    readonly property var amneziaConnectionFormat: ({ name: qsTr("For the AmneziaVPN app"), type: PageShare.ConfigType.AmneziaConnection })
    readonly property var openVpnConnectionFormat: ({ name: qsTr("OpenVPN native format"), type: PageShare.ConfigType.OpenVpn })
    readonly property var wireGuardConnectionFormat: ({ name: qsTr("WireGuard native format"), type: PageShare.ConfigType.WireGuard })
    readonly property var awgConnectionFormat: ({ name: qsTr("AmneziaWG native format"), type: PageShare.ConfigType.Awg })
    readonly property var xrayConnectionFormat: ({ name: qsTr("XRay native format"), type: PageShare.ConfigType.Xray })

    property var connectionTypesModel: [root.amneziaConnectionFormat]

    ShareClientInfoSheet {
        id: clientInfoDrawer
        objectName: "shareClientInfoSheet"

        property int clientIndex: -1
        property string clientId
        property string clientServerId
        property int clientContainerIndex
        readonly property bool xray: clientContainerIndex === ContainerProps.containerFromString("amnezia-xray")

        parent: root

        Connections {
            target: ServersUiController

            function onProcessedServerIdChanged() { clientInfoDrawer.close() }
            function onProcessedContainerIndexChanged() { clientInfoDrawer.close() }
        }

        function matchesSelection() {
            return clientServerId === ServersUiController.processedServerId
                    && clientContainerIndex === ServersUiController.processedContainerIndex
        }

        function show(index, data) {
            const serverId = ServersUiController.processedServerId
            const container = ServersUiController.processedContainerIndex
            const managed = ExportController.canManageAccess(serverId, container)
            if (managed ? (data.accessServerId !== serverId || data.accessContainer !== container) : !!data.accessServerId) {
                return
            }
            clientIndex = index
            clientId = data.clientId || ""
            clientName = data.clientName || ""
            creationDate = data.creationDate || ""
            latestHandshake = data.latestHandshake || ""
            dataReceived = data.dataReceived || ""
            dataSent = data.dataSent || ""
            allowedIps = data.allowedIps || ""
            clientServerId = serverId
            clientContainerIndex = container
            managesAccess = managed
            accessDisabled = data.accessDisabled || false
            canExport = data.accessCanExport || false
            accessFormats = [root.amneziaConnectionFormat, xray ? root.xrayConnectionFormat : root.awgConnectionFormat]
            accessFormatIndex = 0
            open()
        }

        function blocksCurrentConnection() {
            if (!ConnectionController.isRevokeBlockedDuringActiveConnection(clientServerId, clientContainerIndex, clientId)) {
                return false
            }
            PageController.showNotificationMessage(qsTr("Unable to change the config during an active connection"))
            return true
        }

        function askAccessQuestion(title, description, restartsXray, accepted) {
            if (restartsXray) {
                description += "\n\n" + qsTr("XRay will restart. Other XRay clients may be disconnected briefly.")
            }
            const serverId = clientServerId
            const container = clientContainerIndex
            const id = clientId
            const disabled = accessDisabled
            Dialogs.askQuestion(title, description, qsTr("Continue"), qsTr("Cancel"), function() {
                if (matchesSelection() && clientServerId === serverId && clientContainerIndex === container && clientId === id
                        && accessDisabled === disabled) {
                    accepted()
                }
            }, function() {})
        }

        function exportAccess(replace, formatIndex) {
            if (!matchesSelection()) {
                return
            }
            const format = accessFormats[formatIndex].type
            close()
            PageController.showBusyIndicator(true)
            const exported = ExportController.exportClientAccess(clientServerId, clientContainerIndex, clientId, replace, accessDisabled,
                                                                 format !== PageShare.ConfigType.AmneziaConnection)
            PageController.showBusyIndicator(false)
            if (exported && matchesSelection()) {
                root.openShareResult(format)
            }
        }

        onAccessEnabledRequested: function(enabled) {
            if (!matchesSelection() || (!enabled && blocksCurrentConnection())) {
                return
            }
            const title = enabled ? qsTr("Activate VPN access?") : qsTr("Deactivate VPN access?")
            const description = enabled ? qsTr("The user can connect again with the same config.")
                                        : qsTr("The user cannot connect until you activate access again.")
            askAccessQuestion(title, description, xray, function() {
                if (!enabled && blocksCurrentConnection()) {
                    return
                }
                close()
                PageController.showBusyIndicator(true)
                const changed = ExportController.setClientAccessEnabled(clientServerId, clientContainerIndex, clientId, enabled)
                PageController.showBusyIndicator(false)
                if (changed) {
                    PageController.showNotificationMessage(enabled ? qsTr("VPN access activated") : qsTr("VPN access deactivated"))
                }
            })
        }

        onAccessExportRequested: function(replace, formatIndex) {
            if (!matchesSelection() || (replace && blocksCurrentConnection())) {
                return
            }
            if (!replace) {
                exportAccess(false, formatIndex)
                return
            }
            let description = qsTr("The old config will stop working. Share the replacement config with the user.")
            if (accessDisabled) {
                description += "\n\n" + qsTr("The replacement access will stay disabled.")
            }
            askAccessQuestion(qsTr("Replace VPN access?"), description, xray && !accessDisabled, function() {
                if (!blocksCurrentConnection()) {
                    exportAccess(true, formatIndex)
                }
            })
        }

        onRenameRequested: function(newName) {
            if (!matchesSelection()) {
                return
            }
            clientsListView.freezeFilter = true
            PageController.showBusyIndicator(true)
            if (managesAccess) {
                if (ExportController.renameManagedClient(clientServerId, clientContainerIndex, clientId, accessDisabled, newName)) {
                    clientName = newName
                } else {
                    close()
                }
            } else {
                ExportController.renameClient(proxyClientManagementModel.mapToSource(clientIndex), newName, clientServerId,
                                              clientContainerIndex)
                clientName = newName
            }
            PageController.showBusyIndicator(false)
            Qt.callLater(function() { clientsListView.freezeFilter = false })
        }

        onRevokeRequested: {
            if (!matchesSelection() || blocksCurrentConnection()) {
                return
            }
            const header = qsTr("Revoke the config for a user - %1?").arg(clientName)
            const description = qsTr("The user will no longer be able to connect to your server.")
            askAccessQuestion(header, description, managesAccess && xray && !accessDisabled, function() {
                if (blocksCurrentConnection()) {
                    return
                }
                close()
                PageController.showBusyIndicator(true)
                if (managesAccess) {
                    ExportController.revokeManagedClient(clientServerId, clientContainerIndex, clientId, accessDisabled)
                    PageController.showBusyIndicator(false)
                } else {
                    ExportController.revokeConfig(proxyClientManagementModel.mapToSource(clientIndex), clientServerId, clientContainerIndex)
                }
            })
        }
    }

    SheetType {
        id: shareFullAccessDrawer

        parent: root

        expandedHeight: shareFullAccessDrawerContent.implicitHeight + 16 + PageController.safeAreaBottomMargin

        ColumnLayout {
            id: shareFullAccessDrawerContent

            anchors.top: parent.top
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.topMargin: 16

            spacing: 0

            SectionHeaderType {
                Layout.fillWidth: true
                Layout.bottomMargin: 32
                Layout.leftMargin: 16
                Layout.rightMargin: 16

                headerText: qsTr("Share full access to the server and VPN")
                descriptionText: qsTr("Use for your own devices, or share with those you trust to manage the server.")
            }

            ListItemType {
                id: shareFullAccessButton

                Layout.fillWidth: true
                Layout.leftMargin: 16
                Layout.rightMargin: 16

                text: qsTr("Share")
                trailingIconSource: "qrc:/images/controls/chevron-right.svg"

                onClicked: {
                    shareFullAccessDrawer.close()
                    PageController.goToPage(PageEnum.PageShareFullAccess)
                }
            }
        }
    }

    FlickableType {
        id: flickable

        anchors.top: parent.top
        anchors.bottom: parent.bottom

        contentHeight: content.implicitHeight

        ColumnLayout {
            id: content

            anchors.top: parent.top
            anchors.left: parent.left
            anchors.right: parent.right

            spacing: 0

            NavigationBarType {
                id: header

                Layout.fillWidth: true

                title: qsTr("Share VPN Access")

                IconButtonType {
                    icon.source: "qrc:/images/controls/more-vertical.svg"

                    onClicked: shareFullAccessDrawer.open()
                }
            }

            SegmentedControlType {
                id: accessTypeSelector

                Layout.fillWidth: true
                Layout.leftMargin: 16
                Layout.rightMargin: 16

                model: [qsTr("Connection"), qsTr("Users")]

                onActivated: function(index) {
                    if (index === 1) {
                        PageController.showBusyIndicator(true)
                        ExportController.updateClientManagementModel(ServersUiController.processedServerId,
                                                                     ServersUiController.processedContainerIndex)
                        PageController.showBusyIndicator(false)
                    }
                }
            }

            BodyTextType {
                Layout.fillWidth: true
                Layout.topMargin: 24
                Layout.leftMargin: 16
                Layout.rightMargin: 16

                visible: accessTypeSelector.currentIndex === 0

                text: qsTr("Share VPN access without the ability to manage the server")
                color: AmneziaStyle.color.textTertiary
            }

            TextFieldType {
                id: clientNameTextField

                Layout.fillWidth: true
                Layout.topMargin: 24
                Layout.leftMargin: 16
                Layout.rightMargin: 16

                visible: accessTypeSelector.currentIndex === 0

                headerText: qsTr("User name")
                textField.text: "New client"
                textField.maximumLength: 20

                checkEmptyText: true
            }

            DropDownType {
                id: serverSelector

                signal serverSelectorIndexChanged
                property int currentIndex: -1

                Layout.fillWidth: true
                Layout.topMargin: 12
                Layout.leftMargin: 16
                Layout.rightMargin: 16

                drawerHeight: 0.4375

                descriptionText: qsTr("Server")
                headerText: qsTr("Server")

                listView: RadioListType {
                    id: serverSelectorListView

                    model: SortFilterProxyModel {
                        id: proxyServersModel
                        sourceModel: ServersModel
                        filters: [
                            ValueFilter {
                                roleName: "hasWriteAccess"
                                value: true
                            },
                            ValueFilter {
                                roleName: "hasInstalledContainers"
                                value: true
                            }
                        ]
                    }

                    onActivated: {
                        handler()

                        if (serverSelector.currentIndex !== serverSelectorListView.selectedIndex) {
                            serverSelector.currentIndex = serverSelectorListView.selectedIndex
                            serverSelector.serverSelectorIndexChanged()
                        }

                        serverSelector.close()
                    }

                    Component.onCompleted: {
                        if (ServersUiController.isServerHasWriteAccess(ServersUiController.defaultServerId)
                            && ServersUiController.serverHasInstalledContainers(ServersUiController.defaultServerId)) {
                            serverSelectorListView.selectedIndex =
                                proxyServersModel.mapFromSource(ServersUiController.getServerIndexById(ServersUiController.defaultServerId))
                        } else {
                            serverSelectorListView.selectedIndex = 0
                        }

                        serverSelectorListView.positionViewAtIndex(selectedIndex, ListView.Beginning)
                        serverSelectorListView.select(serverSelectorListView.selectedIndex)
                    }

                    function handler() {
                        serverSelector.text = selectedText
                        ServersUiController.setProcessedServerId(ServersUiController.getServerId(proxyServersModel.mapToSource(selectedIndex)))
                    }
                }
            }

            DropDownType {
                id: containerSelector

                Layout.fillWidth: true
                Layout.topMargin: 12
                Layout.leftMargin: 16
                Layout.rightMargin: 16

                drawerHeight: 0.5

                descriptionText: qsTr("Protocol")
                headerText: qsTr("Protocol")

                listView: RadioListType {
                    id: containerSelectorListView

                    model: SortFilterProxyModel {
                        id: proxyContainersModel
                        sourceModel: ContainersModel
                        filters: [
                            ValueFilter {
                                roleName: "isInstalled"
                                value: true
                            },
                            ValueFilter {
                                roleName: "isShareable"
                                value: true
                            },
                            ValueFilter {
                                roleName: "isUnsupportedContainer"
                                value: false
                            }
                        ]
                    }

                    onActivated: {
                        handler()

                        containerSelector.close()
                    }

                    Connections {
                        target: serverSelector

                        function onServerSelectorIndexChanged() {
                            if (!proxyContainersModel.count) {
                                root.shareButtonEnabled = false
                                return
                            }

                            var defaultContainer = proxyContainersModel.mapFromSource(
                                        ServersUiController.serverDefaultContainer(ServersUiController.processedServerId))
                            if (defaultContainer < 0) {
                                defaultContainer = 0
                            }

                            containerSelectorListView.selectedIndex = defaultContainer
                            containerSelectorListView.positionViewAtIndex(defaultContainer, ListView.Beginning)
                            containerSelectorListView.select(defaultContainer)
                        }
                    }

                    function handler() {
                        if (!proxyContainersModel.count) {
                            root.shareButtonEnabled = false
                            return
                        } else {
                            root.shareButtonEnabled = true
                        }

                        containerSelector.text = selectedText

                        ServersUiController.processedContainerIndex = proxyContainersModel.mapToSource(selectedIndex)

                        fillConnectionTypeModel()

                        if (accessTypeSelector.currentIndex === 1) {
                            PageController.showBusyIndicator(true)
                            ExportController.updateClientManagementModel(ServersUiController.processedServerId,
                                                                         ServersUiController.processedContainerIndex)
                            PageController.showBusyIndicator(false)
                        }

                    }

                    function fillConnectionTypeModel() {
                        const formats = [root.amneziaConnectionFormat]

                        var index = proxyContainersModel.mapToSource(selectedIndex)

                        if (!ContainerProps.liteBuild && index === ContainerProps.containerFromString("amnezia-openvpn")) {
                            formats.push(root.openVpnConnectionFormat)
                        } else if (!ContainerProps.liteBuild && index === ContainerProps.containerFromString("amnezia-wireguard")) {
                            formats.push(root.wireGuardConnectionFormat)
                        } else if (index === ContainerProps.containerFromString("amnezia-awg")
                                   || index === ContainerProps.containerFromString("amnezia-awg2")) {
                            formats.push(root.awgConnectionFormat)
                        } else if (index === ContainerProps.containerFromString("amnezia-xray")) {
                            formats.push(root.xrayConnectionFormat)
                        }

                        if (exportTypeSelector.currentIndex >= formats.length) {
                            exportTypeSelector.currentIndex = 0
                        }
                        root.connectionTypesModel = formats
                    }
                }
            }

            DropDownType {
                id: exportTypeSelector

                property int currentIndex: 0

                Layout.fillWidth: true
                Layout.topMargin: 12
                Layout.leftMargin: 16
                Layout.rightMargin: 16

                drawerHeight: 0.4375

                text: root.connectionTypesModel[currentIndex] ? root.connectionTypesModel[currentIndex].name : ""

                visible: accessTypeSelector.currentIndex === 0
                enabled: root.connectionTypesModel.length > 1

                descriptionText: qsTr("Connection format")
                headerText: qsTr("Connection format")

                listView: RadioListType {
                    id: exportTypeSelectorListView

                    model: root.connectionTypesModel
                    currentValue: exportTypeSelector.text

                    onActivated: function(index) {
                        exportTypeSelector.currentIndex = index
                        exportTypeSelector.close()
                    }
                }
            }

            ButtonType {
                id: shareButton

                Layout.fillWidth: true
                Layout.topMargin: 24
                Layout.leftMargin: 16
                Layout.rightMargin: 16
                Layout.bottomMargin: 16

                enabled: shareButtonEnabled
                visible: accessTypeSelector.currentIndex === 0

                text: qsTr("Share")
                leftImageSource: "qrc:/images/controls/share-2.svg"

                onClicked: {
                    if (clientNameTextField.textField.text !== "") {
                        ExportController.generateConfig(root.connectionTypesModel[exportTypeSelector.currentIndex].type)
                    }
                }
            }

            SectionHeaderType {
                id: usersHeader

                Layout.fillWidth: true
                Layout.topMargin: 24
                Layout.leftMargin: 16
                Layout.rightMargin: 16
                Layout.bottomMargin: 12

                visible: accessTypeSelector.currentIndex === 1 && !root.isSearchBarVisible

                headerText: qsTr("Users")
                actionButtonImage: "qrc:/images/controls/search.svg"

                onActionClicked: {
                    root.isSearchBarVisible = true
                }
            }

            RowLayout {
                Layout.fillWidth: true
                Layout.topMargin: 24
                Layout.leftMargin: 16
                Layout.rightMargin: 16
                Layout.bottomMargin: 12

                visible: accessTypeSelector.currentIndex === 1 && root.isSearchBarVisible

                spacing: 16

                SearchFieldType {
                    id: searchTextField

                    Layout.fillWidth: true

                    Keys.onEscapePressed: {
                        searchTextField.text = ""
                        root.isSearchBarVisible = false
                    }

                    function navigateTo() {
                        if (searchTextField.text === "") {
                            root.isSearchBarVisible = false
                        }
                    }

                    onActiveFocusChanged: {
                        if (!searchTextField.activeFocus) {
                            searchTextField.navigateTo()
                        }
                    }

                    onAccepted: navigateTo()
                }

                IconButtonType {
                    id: closeSearchButton

                    icon.source: "qrc:/images/controls/close.svg"

                    function clickedFunc() {
                        searchTextField.text = ""
                        root.isSearchBarVisible = false
                    }

                    onClicked: clickedFunc()
                }
            }

            ListView {
                id: clientsListView

                Layout.fillWidth: true
                Layout.preferredHeight: contentHeight
                Layout.bottomMargin: 16

                visible: accessTypeSelector.currentIndex === 1

                function escapeRe(s) { return s.replace(/[.*+?^${}()|[\]\\]/g, '\\$&') }

                property bool freezeFilter: false

                model: SortFilterProxyModel {
                    id: proxyClientManagementModel
                    sourceModel: ClientManagementModel
                    filters: RegExpFilter {
                        roleName: "clientName"
                        enabled: !clientsListView.freezeFilter
                        pattern: ".*" + clientsListView.escapeRe(searchTextField.text) + ".*"
                        caseSensitivity: Qt.CaseInsensitive
                    }
                }

                clip: true
                interactive: false
                reuseItems: true

                delegate: Item {
                    id: clientDelegate

                    required property int index
                    required property var model

                    implicitWidth: clientsListView.width
                    implicitHeight: clientFocusItem.implicitHeight

                    ListItemType {
                        id: clientFocusItem

                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.leftMargin: 16
                        anchors.rightMargin: 16

                        text: clientDelegate.model.clientName
                        trailingIconSource: "qrc:/images/controls/chevron-right.svg"

                        onClicked: clientInfoDrawer.show(clientDelegate.index, clientDelegate.model)
                    }
                }
            }
        }
    }
}
