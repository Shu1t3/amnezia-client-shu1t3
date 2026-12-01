#include "usersController.h"

#include <QDateTime>
#include <QHostAddress>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSet>
#include <QUuid>

#include "core/configurators/awgConfigurator.h"
#include "core/configurators/xrayConfigurator.h"
#include "core/utils/constants/configKeys.h"
#include "core/utils/constants/protocolConstants.h"
#include "core/utils/selfhosted/accessFiles.h"
#include "core/utils/selfhosted/accessKeychain.h"

using namespace amnezia;

namespace
{
    namespace xray = protocols::xray;
    namespace access = SelfHostedAccess;

    struct AccessSnapshot
    {
        access::Files files;
        QJsonObject disabled;
        QJsonObject xrayConfig;
        QJsonArray xrayClients;
        QStringList awgSections;
        QJsonArray clients;
        QHash<QString, qsizetype> active;

        bool load(bool awg)
        {
            const auto records =
                    access::disabledEntries(files.disabled, awg ? DockerContainer::Awg2 : DockerContainer::Xray);
            if (!records || !files.config) {
                return false;
            }
            disabled = *records;
            QStringList identities;
            if (awg) {
                awgSections = access::awgSections(QString::fromUtf8(*files.config));
                if (!awgSections.first().contains(QStringLiteral("[Interface]"))) {
                    return false;
                }
                for (qsizetype i = 1; i < awgSections.size(); ++i) {
                    const auto id = access::peerValue(awgSections.at(i), QStringLiteral("PublicKey"));
                    if (id.isEmpty() || active.contains(id) || disabled.contains(id)) {
                        return false;
                    }
                    active.insert(id, i);
                    identities.append(id);
                }
            } else {
                xrayConfig = QJsonDocument::fromJson(*files.config).object();
                const auto inbounds = xrayConfig.value(xray::inbounds).toArray();
                if (inbounds.isEmpty()) {
                    return false;
                }
                const auto inbound = inbounds.first().toObject();
                const auto values = inbound.value(xray::settings).toObject().value(xray::clients);
                if (inbound.value(xray::protocol).toString() != xray::protocolVless || !values.isArray()) {
                    return false;
                }
                xrayClients = values.toArray();
                for (qsizetype i = 0; i < xrayClients.size(); ++i) {
                    const auto id = xrayClients.at(i).toObject().value(xray::id).toString();
                    if (id.isEmpty() || active.contains(id) || disabled.contains(id)) {
                        return false;
                    }
                    active.insert(id, i);
                    identities.append(id);
                }
            }

            QJsonArray previous;
            if (files.clients && !files.clients->trimmed().isEmpty()) {
                const auto table = QJsonDocument::fromJson(*files.clients);
                if (table.isArray()) {
                    previous = table.array();
                } else if (table.isObject()) {
                    const auto legacy = table.object();
                    for (auto entry = legacy.constBegin(); entry != legacy.constEnd(); ++entry) {
                        previous.append(QJsonObject { { configKey::clientId, entry.key() },
                                                      { configKey::userData, entry.value() } });
                    }
                } else {
                    return false;
                }
            }
            QSet<QString> inTable;
            for (const auto &entry : previous) {
                auto record = entry.toObject();
                const auto id = record.value(configKey::clientId).toString();
                if (active.contains(id) && !inTable.contains(id)) {
                    record.remove(access::disabledRole);
                    record.remove(access::canExportRole);
                    clients.append(record);
                    inTable.insert(id);
                }
            }
            for (const auto &id : identities) {
                if (!inTable.contains(id)) {
                    clients.append(
                            QJsonObject { { configKey::clientId, id },
                                          { configKey::userData,
                                            QJsonObject { { configKey::clientName,
                                                            QStringLiteral("Client %1").arg(clients.size()) } } } });
                }
            }
            for (const auto &entry : disabled) {
                clients.append(entry.toObject().value(access::disabledClientRecord));
            }
            return true;
        }

        bool xrayIdInOtherInbound(const QString &id) const
        {
            const auto inbounds = xrayConfig.value(xray::inbounds).toArray();
            for (qsizetype i = 1; i < inbounds.size(); ++i) {
                const auto clients =
                        inbounds.at(i).toObject().value(xray::settings).toObject().value(xray::clients).toArray();
                for (const auto &client : clients) {
                    if (client.toObject().value(xray::id).toString() == id) {
                        return true;
                    }
                }
            }
            return false;
        }
    };

    bool addressTaken(const AccessSnapshot &snapshot, const QString &peer)
    {
        const auto allowed = access::peerValue(peer, QStringLiteral("AllowedIPs"));
        if (allowed.isEmpty()) {
            return true;
        }
        for (const auto &runtimeIps : access::awgRuntimeAllowedIps(snapshot.files)) {
            if (access::allowedIpsOverlap(allowed, runtimeIps)) {
                return true;
            }
        }
        for (const auto &active : snapshot.awgSections.mid(1)) {
            if (access::allowedIpsOverlap(allowed, access::peerValue(active, QStringLiteral("AllowedIPs")))) {
                return true;
            }
        }
        return false;
    }

    QString replaceAwgPeerKey(QString peer, const QString &key, const QString &psk)
    {
        static const QRegularExpression publicKey(QStringLiteral(R"(^[ \t]*PublicKey[ \t]*=[^\r\n]*)"),
                                                  QRegularExpression::MultilineOption);
        peer.replace(publicKey, QStringLiteral("PublicKey = ") + key);
        if (access::peerValue(peer, QStringLiteral("PresharedKey")).isEmpty()) {
            const auto match = publicKey.match(peer);
            peer.insert(match.capturedEnd(), QStringLiteral("\nPresharedKey = ") + psk);
        }
        return peer;
    }

    QString awgClientAddress(const QString &peer)
    {
        QString address;
        const auto allowed = access::peerValue(peer, QStringLiteral("AllowedIPs"));
        for (const auto &part : allowed.split(',', Qt::SkipEmptyParts)) {
            const auto subnet = QHostAddress::parseSubnet(part.trimmed());
            if (subnet.first.protocol() == QAbstractSocket::IPv4Protocol) {
                if (subnet.second != 32 || !address.isEmpty()) {
                    return { };
                }
                address = subnet.first.toString();
            }
        }
        return address;
    }

    void setClientName(QJsonObject &record, const QString &name, bool withDate)
    {
        auto data = record.value(configKey::userData).toObject();
        data[configKey::clientName] = name;
        if (withDate) {
            data[configKey::creationDate] = QDateTime::currentDateTime().toString();
        }
        record[configKey::userData] = data;
    }

    void appendAwgSection(QStringList &sections, QString peer)
    {
        if (!sections.last().endsWith('\n')) {
            sections.last().append('\n');
        }
        sections.append(std::move(peer));
    }
}

bool UsersController::canManageAccess(const QString &serverId, DockerContainer container) const
{
#if defined(Q_OS_MACOS) && !defined(MACOS_NE)
    const auto admin = m_serversRepository->selfHostedAdminConfig(serverId);
    if (!admin || !admin->credentials().isValid() || !admin->containers.contains(container)) {
        return false;
    }
    if (container == DockerContainer::Xray) {
        const auto config = admin->containerConfig(container).protocolConfig;
        const auto *xray = config.as<XrayProtocolConfig>();
        return xray && !xray->serverConfig.isThirdPartyConfig;
    }
    if (container == DockerContainer::Awg2) {
        const auto config = admin->containerConfig(container);
        const auto *awg = config.getAwgProtocolConfig();
        return awg
                && (awg->serverConfig.protocolVersion == protocols::awg::awgV3
                    || (awg->serverConfig.protocolVersion.isEmpty() && awg->serverConfig.hasAwg3Params()));
    }
#else
    Q_UNUSED(serverId);
    Q_UNUSED(container);
#endif
    return false;
}

ErrorCode UsersController::updateManagedClients(const QString &serverId, DockerContainer container,
                                                const ServerCredentials &credentials, SshSession &session)
{
    const bool awg = container == DockerContainer::Awg2;
    AccessSnapshot snapshot;
    ErrorCode error = access::read(session, credentials, container, snapshot.files);
    QJsonArray model;
    if (error != ErrorCode::NoError || !snapshot.load(awg)) {
        emit clientsUpdated(model);
        return error == ErrorCode::NoError ? ErrorCode::AccessStateUnconfirmed : error;
    }
    const auto defaultId = QString::fromUtf8(snapshot.files.xrayDefaultIdentity.value_or(QByteArray())).trimmed();
    std::vector<WgShowData> stats;
    if (awg) {
        wgShow(container, credentials, &session, stats);
    }
    for (const auto &entry : snapshot.clients) {
        auto record = entry.toObject();
        const auto id = record.value(configKey::clientId).toString();
        if (id == defaultId) {
            continue;
        }
        const bool disabled = snapshot.disabled.contains(id);
        auto data = record.value(configKey::userData).toObject();
        if (awg) {
            data.remove(configKey::latestHandshake);
            data.remove(configKey::dataReceived);
            data.remove(configKey::dataSent);
            data.remove(configKey::allowedIps);
            for (const auto &peer : stats) {
                if (!disabled && peer.clientId == id) {
                    data[configKey::latestHandshake] = peer.latestHandshake;
                    data[configKey::dataReceived] = peer.dataReceived;
                    data[configKey::dataSent] = peer.dataSent;
                    data[configKey::allowedIps] = peer.allowedIps;
                    break;
                }
            }
            if (disabled) {
                data[configKey::allowedIps] = access::peerValue(
                        snapshot.disabled.value(id).toObject().value(access::disabledProtocolEntry).toString(),
                        QStringLiteral("AllowedIPs"));
            }
        }
        record[access::serverIdRole] = serverId;
        record[access::containerRole] = static_cast<int>(container);
        record[access::disabledRole] = disabled;
        record[access::canExportRole] = !awg || access::hasAwgCopy(serverId, id);
        record[configKey::userData] = data;
        model.append(record);
    }
    emit clientsUpdated(model);
    return ErrorCode::NoError;
}

UsersController::AccessResult UsersController::manageAccess(const QString &serverId, DockerContainer container,
                                                            const QString &clientId, AccessAction action,
                                                            std::optional<bool> expectedDisabled,
                                                            const DnsSettings &dns, const QString &name)
{
    AccessResult result;
    if (!canManageAccess(serverId, container)) {
        result.error = ErrorCode::NotSupportedOnThisPlatform;
        return result;
    }
    const auto admin = m_serversRepository->selfHostedAdminConfig(serverId);
    if (!admin) {
        result.error = ErrorCode::AccessChanged;
        return result;
    }
    const auto credentials = admin->credentials();
    const auto containerConfig = admin->containerConfig(container);
    const bool awg = container == DockerContainer::Awg2;
    const bool issue = action == AccessAction::IssueAwg;
    SshSession session;
    AccessSnapshot snapshot;
    const auto refresh = [&] { updateManagedClients(serverId, container, credentials, session); };
    result.error = access::read(session, credentials, container, snapshot.files);
    if (result.error != ErrorCode::NoError || !snapshot.load(awg)) {
        if (result.error == ErrorCode::NoError) {
            result.error = ErrorCode::AccessStateUnconfirmed;
        }
        refresh();
        return result;
    }
    const auto defaultId = QString::fromUtf8(snapshot.files.xrayDefaultIdentity.value_or(QByteArray())).trimmed();
    if (action == AccessAction::Register && clientId == defaultId) {
        return result;
    }
    const auto index = snapshot.active.value(clientId, -1);
    const bool disabled = snapshot.disabled.contains(clientId);
    const auto row = clientIndexById(clientId, snapshot.clients);
    if (action == AccessAction::Revoke && !expectedDisabled && row < 0) {
        return result;
    }
    if ((action == AccessAction::Activate && !disabled) || (action == AccessAction::Deactivate && disabled)
        || (!issue
            && (clientId.isEmpty() || clientId == defaultId || row < 0
                || (expectedDisabled && disabled != *expectedDisabled) || (index < 0 && !disabled)
                || (!awg && snapshot.xrayIdInOtherInbound(clientId))))
        || (issue && !awg)) {
        result.error = ErrorCode::AccessChanged;
        refresh();
        return result;
    }
    const auto protocolEntry = [&]() -> QJsonValue {
        if (disabled)
            return snapshot.disabled.value(clientId).toObject().value(access::disabledProtocolEntry);
        if (index < 0)
            return { };
        if (awg)
            return snapshot.awgSections.at(index);
        return snapshot.xrayClients.at(index);
    };
    auto entry = protocolEntry();
    auto after = snapshot.files;
    QJsonObject record = issue ? QJsonObject() : snapshot.clients.at(row).toObject();
    QString newId;
    bool activeChanged = false;
    bool disabledChanged = false;

    if (action == AccessAction::Export) {
        if (awg) {
            AwgProtocolConfig copy;
            result.error = access::readAwgCopy(serverId, clientId, copy);
            result.config = std::move(copy);
        } else {
            XrayConfigurator configurator(&session);
            result.config = configurator.buildAccessConfig(credentials, container, snapshot.xrayConfig,
                                                           entry.toObject(), result.error);
        }
        if (result.error == ErrorCode::NoError) {
            access::Files confirmed;
            result.error = access::read(session, credentials, container, confirmed);
            if (result.error == ErrorCode::NoError
                && (!(confirmed == snapshot.files) || confirmed.awgRuntime != snapshot.files.awgRuntime)) {
                result.error = ErrorCode::AccessChanged;
            }
            if (result.error != ErrorCode::NoError) {
                result.config = { };
                refresh();
            }
        }
        return result;
    }

    if (action == AccessAction::Replace || issue) {
        if (awg) {
            auto connection = WireguardConfigurator::genClientKeys();
            connection.clientIP = issue ? access::nextAwgAddress(snapshot.files) : awgClientAddress(entry.toString());
            connection.pskKey = issue ? QString() : access::peerValue(entry.toString(), QStringLiteral("PresharedKey"));
            if (connection.clientIP.isEmpty()) {
                result.error = ErrorCode::AddressPoolError;
                return result;
            }
            AwgConfigurator configurator(&session);
            result.config = configurator.buildAccessConfig(credentials, container, containerConfig, dns, connection,
                                                           result.error);
            const auto *config = result.config.as<AwgProtocolConfig>();
            if (result.error != ErrorCode::NoError || !config || !config->clientConfig) {
                if (result.error == ErrorCode::NoError)
                    result.error = ErrorCode::AccessApplyFailed;
                return result;
            }
            newId = config->clientConfig->clientId;
            const auto psk = config->clientConfig->presharedKey;
            if (issue) {
                after.config = access::appendAwgPeer(*after.config, newId, psk, connection.clientIP);
            } else {
                entry = replaceAwgPeerKey(entry.toString(), newId, psk);
            }
            result.error = access::saveAwgCopy(serverId, newId, *config);
            if (result.error != ErrorCode::NoError) {
                result.config = { };
                return result;
            }
        } else {
            newId = QUuid::createUuid().toString(QUuid::WithoutBraces);
            auto replacement = entry.toObject();
            replacement[xray::id] = newId;
            XrayConfigurator configurator(&session);
            result.config = configurator.buildAccessConfig(credentials, container, snapshot.xrayConfig, replacement,
                                                           result.error);
            if (result.error != ErrorCode::NoError) {
                return result;
            }
            entry = replacement;
        }
        record[configKey::clientId] = newId;
    }

    const auto storeDisabledRecord = [&](const QString &id) {
        snapshot.disabled.insert(
                id, QJsonObject { { access::disabledProtocolEntry, entry }, { access::disabledClientRecord, record } });
        disabledChanged = true;
    };
    switch (action) {
    case AccessAction::Deactivate:
    case AccessAction::Revoke:
        if (index >= 0) {
            if (awg)
                snapshot.awgSections.removeAt(index);
            else
                snapshot.xrayClients.removeAt(index);
            activeChanged = true;
        }
        if (action == AccessAction::Deactivate) {
            storeDisabledRecord(clientId);
        } else if (disabled) {
            snapshot.disabled.remove(clientId);
            disabledChanged = true;
        }
        break;
    case AccessAction::Activate:
        if (awg && addressTaken(snapshot, entry.toString())) {
            result.error = ErrorCode::AccessAddressInUse;
            refresh();
            return result;
        }
        if (awg)
            appendAwgSection(snapshot.awgSections, entry.toString());
        else
            snapshot.xrayClients.append(entry);
        snapshot.disabled.remove(clientId);
        activeChanged = disabledChanged = true;
        break;
    case AccessAction::Replace:
        if (disabled) {
            snapshot.disabled.remove(clientId);
            storeDisabledRecord(newId);
        } else {
            if (awg)
                snapshot.awgSections[index] = entry.toString();
            else
                snapshot.xrayClients.replace(index, entry);
            activeChanged = true;
        }
        break;
    case AccessAction::Rename:
    case AccessAction::Register:
    case AccessAction::IssueAwg:
        setClientName(record, name, action != AccessAction::Rename);
        if (disabled) {
            storeDisabledRecord(clientId);
        }
        break;
    case AccessAction::Export: break;
    }

    if (activeChanged) {
        if (awg) {
            after.config = snapshot.awgSections.join(QString()).toUtf8();
        } else {
            XrayServerConfig::setClientsInServerInboundJson(snapshot.xrayConfig, snapshot.xrayClients);
            after.config = QJsonDocument(snapshot.xrayConfig).toJson();
        }
    }
    if (disabledChanged) {
        after.disabled = QJsonDocument(snapshot.disabled).toJson();
    }
    if (issue)
        snapshot.clients.append(record);
    else if (action == AccessAction::Revoke)
        snapshot.clients.removeAt(row);
    else
        snapshot.clients.replace(row, record);
    QJsonArray activeClients;
    for (const auto &value : snapshot.clients) {
        if (!snapshot.disabled.contains(value.toObject().value(configKey::clientId).toString())) {
            activeClients.append(value);
        }
    }
    after.clients = QJsonDocument(activeClients).toJson();

    result.error = access::apply(session, credentials, container, snapshot.files, after);
    if (result.error != ErrorCode::NoError) {
        result.config = { };
        if (awg && !newId.isEmpty() && result.error != ErrorCode::AccessStateUnconfirmed) {
            access::removeAwgCopy(serverId, newId);
        }
    } else if (action == AccessAction::Replace || action == AccessAction::Revoke) {
        if (awg)
            access::removeAwgCopy(serverId, clientId);
        if (containerConfig.protocolConfig.clientId() == clientId) {
            emit adminConfigRevoked(serverId, container);
        }
    }
    if (result.error == ErrorCode::NoError && (action == AccessAction::Replace || issue)) {
        access::Files confirmed;
        result.error = access::read(session, credentials, container, confirmed);
        const auto peers = access::awgRuntimeAllowedIps(confirmed);
        if (result.error == ErrorCode::NoError
            && (!(confirmed == after) || (awg && (peers.contains(newId) == disabled || peers.contains(clientId))))) {
            result.error = ErrorCode::AccessChanged;
        }
        if (result.error != ErrorCode::NoError) {
            result.config = { };
        }
    }
    refresh();
    return result;
}
