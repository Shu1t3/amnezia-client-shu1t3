#include "exportController.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QUrl>
#include <QUrlQuery>

#include "core/configurators/configuratorBase.h"
#include "core/utils/selfhosted/sshSession.h"
#include "core/utils/qrCodeUtils.h"
#include "core/utils/serialization/serialization.h"
#include "core/utils/protocolEnum.h"
#include "core/protocols/protocolUtils.h"
#include "core/utils/constants/configKeys.h"
#include "core/utils/constants/protocolConstants.h"
#include "core/models/selfhosted/selfHostedAdminServerConfig.h"
#include "core/models/containerConfig.h"
#include "core/models/protocolConfig.h"
#include "version.h"

using namespace amnezia;

ExportController::ExportController(SecureServersRepository *serversRepository,
                                   SecureAppSettingsRepository *appSettingsRepository, UsersController *usersController,
                                   QObject *parent)
    : QObject(parent),
      m_serversRepository(serversRepository),
      m_appSettingsRepository(appSettingsRepository),
      m_usersController(usersController)
{
}

ExportController::ExportResult ExportController::generateFullAccessConfig(const QString &serverId)
{
    ExportResult result;

    auto adminConfig = m_serversRepository->selfHostedAdminConfig(serverId);
    if (!adminConfig.has_value()) {
        result.errorCode = ErrorCode::InternalError;
        return result;
    }
#ifdef AMNEZIA_LITE
    for (auto it = adminConfig->containers.begin(); it != adminConfig->containers.end();) {
        if (it->unsupportedProtocolError(true) != ErrorCode::NoError) {
            it = adminConfig->containers.erase(it);
        } else {
            ++it;
        }
    }
    if (!adminConfig->containers.contains(adminConfig->defaultContainer)) {
        adminConfig->defaultContainer = DockerContainer::None;
        for (auto it = adminConfig->containers.cbegin(); it != adminConfig->containers.cend(); ++it) {
            if (ContainerUtils::containerService(it.key()) == ServiceType::Vpn) {
                adminConfig->defaultContainer = it.key();
                break;
            }
        }
    }
#endif
    for (auto it = adminConfig->containers.begin(); it != adminConfig->containers.end(); ++it) {
        it.value().protocolConfig.clearClientConfig();
    }

    QJsonObject serverJson = adminConfig->toJson();
    QByteArray compressedConfig = QJsonDocument(serverJson).toJson();
    compressedConfig = qCompress(compressedConfig, 8);
    result.config = generateVpnUrl(compressedConfig);
    result.qrCodes = generateQrCodesFromConfig(compressedConfig);

    return result;
}

ExportController::ExportResult ExportController::generateConnectionConfig(const QString &serverId, int containerIndex, const QString &clientName)
{
    ExportResult result;

    DockerContainer container = static_cast<DockerContainer>(containerIndex);
    if (container == DockerContainer::Awg2 && m_usersController->canManageAccess(serverId, container)) {
        return issueAwgAccess(serverId, container, clientName, false);
    }
    auto adminConfig = m_serversRepository->selfHostedAdminConfig(serverId);
    if (!adminConfig.has_value()) {
        result.errorCode = ErrorCode::InternalError;
        return result;
    }
    const ServerCredentials credentials = adminConfig->credentials();
    if (!credentials.isValid()) {
        result.errorCode = ErrorCode::InternalError;
        return result;
    }
    ContainerConfig containerConfig = adminConfig->containerConfig(container);
#ifdef AMNEZIA_LITE
    containerConfig.container = container;
    result.errorCode = containerConfig.unsupportedProtocolError(true);
    if (result.errorCode != ErrorCode::NoError) {
        return result;
    }
#endif

    if (ContainerUtils::containerService(container) != ServiceType::Other) {
        SshSession sshSession;
        Proto protocol = ContainerUtils::defaultProtocol(container);

        DnsSettings dnsSettings = {
            m_appSettingsRepository->primaryDns(),
            m_appSettingsRepository->secondaryDns()
        };

        auto configurator = ConfiguratorBase::create(protocol, &sshSession);
        ProtocolConfig newProtocolConfig = configurator->createConfig(credentials, container, containerConfig, dnsSettings, result.errorCode);
        if (result.errorCode != ErrorCode::NoError) {
            return result;
        }

        containerConfig.protocolConfig = newProtocolConfig;
        
        QString clientId = newProtocolConfig.clientId();
        if (!clientId.isEmpty()) {
            emit appendClientRequested(serverId, clientId, clientName, container);
        }
    }

    return connectionExport(*adminConfig, container, containerConfig);
}

ExportController::ExportResult ExportController::connectionExport(SelfHostedAdminServerConfig adminConfig,
                                                                  DockerContainer container,
                                                                  const ContainerConfig &containerConfig)
{
    ExportResult result;
    const QPair<QString, QString> dns =
            adminConfig.getDnsPair(m_appSettingsRepository->useAmneziaDns(), m_appSettingsRepository->primaryDns(),
                                   m_appSettingsRepository->secondaryDns());

    adminConfig.containers.clear();
    adminConfig.containers[container] = containerConfig;
    adminConfig.defaultContainer = container;
    adminConfig.userName.clear();
    adminConfig.password.clear();
    adminConfig.port = 0;

    adminConfig.dns1 = dns.first;
    adminConfig.dns2 = dns.second;

    QJsonObject serverJson = adminConfig.toJson();
    QByteArray compressedConfig = QJsonDocument(serverJson).toJson();
    compressedConfig = qCompress(compressedConfig, 8);
    result.config = generateVpnUrl(compressedConfig);
    result.qrCodes = generateQrCodesFromConfig(compressedConfig);

    return result;
}

ExportController::NativeConfigResult ExportController::generateNativeConfig(const QString &serverId, DockerContainer container,
                                                                             const ContainerConfig &containerConfig,
                                                                             const QString &clientName)
{
    NativeConfigResult result;

#ifdef AMNEZIA_LITE
    ContainerConfig profile = containerConfig;
    profile.container = container;
    result.errorCode = profile.unsupportedProtocolError(true);
    if (result.errorCode != ErrorCode::NoError) {
        return result;
    }
#endif

    if (ContainerUtils::containerService(container) == ServiceType::Other) {
        return result;
    }

    Proto protocol = ContainerUtils::defaultProtocol(container);

    auto adminConfig = m_serversRepository->selfHostedAdminConfig(serverId);
    if (!adminConfig.has_value()) {
        result.errorCode = ErrorCode::InternalError;
        return result;
    }
    const ServerCredentials credentials = adminConfig->credentials();
    if (!credentials.isValid()) {
        result.errorCode = ErrorCode::InternalError;
        return result;
    }
    const QPair<QString, QString> dns = adminConfig->getDnsPair(m_appSettingsRepository->useAmneziaDns(),
                                                                m_appSettingsRepository->primaryDns(),
                                                                m_appSettingsRepository->secondaryDns());

    ContainerConfig modifiedContainerConfig = containerConfig;
    modifiedContainerConfig.container = container;

    DnsSettings dnsSettings = {
        m_appSettingsRepository->primaryDns(),
        m_appSettingsRepository->secondaryDns()
    };

    SshSession sshSession;
    auto configurator = ConfiguratorBase::create(protocol, &sshSession);

    ProtocolConfig newProtocolConfig = configurator->createConfig(credentials, container, modifiedContainerConfig, dnsSettings, result.errorCode);
    if (result.errorCode != ErrorCode::NoError) {
        return result;
    }

    ExportSettings exportSettings = { { dns.first, dns.second } };
    ProtocolConfig processedConfig = configurator->processConfigWithExportSettings(exportSettings, newProtocolConfig);

    if (protocol == Proto::OpenVpn || protocol == Proto::WireGuard || protocol == Proto::Awg) {
        result.jsonNativeConfig[configKey::config] = processedConfig.nativeConfig();
    } else {
        result.jsonNativeConfig = QJsonDocument::fromJson(processedConfig.nativeConfig().toUtf8()).object();
    }

    if (protocol == Proto::OpenVpn || protocol == Proto::WireGuard || protocol == Proto::Awg || protocol == Proto::Xray) {
        QString clientId = newProtocolConfig.clientId();
        if (!clientId.isEmpty()) {
            emit appendClientRequested(serverId, clientId, clientName, container);
        }
    }
    return result;
}

ExportController::ExportResult ExportController::generateOpenVpnConfig(const QString &serverId, const QString &clientName)
{
    ExportResult result;
#ifdef AMNEZIA_LITE
    Q_UNUSED(serverId);
    Q_UNUSED(clientName);
    result.errorCode = ErrorCode::OpenVpnNotSupported;
#else

    DockerContainer container = DockerContainer::OpenVpn;
    auto adminConfig = m_serversRepository->selfHostedAdminConfig(serverId);
    if (!adminConfig.has_value()) {
        result.errorCode = ErrorCode::InternalError;
        return result;
    }
    ContainerConfig containerConfig = adminConfig->containerConfig(container);

    auto nativeResult = generateNativeConfig(serverId, container, containerConfig, clientName);
    if (nativeResult.errorCode != ErrorCode::NoError) {
        result.errorCode = nativeResult.errorCode;
        return result;
    }

    QStringList lines = nativeResult.jsonNativeConfig.value(configKey::config).toString().replace("\r", "").split("\n");
    for (const QString &line : std::as_const(lines)) {
        result.config.append(line + "\n");
    }

    result.qrCodes = generateQrCodesFromConfig(result.config.toUtf8());
#endif
    return result;
}

ExportController::ExportResult ExportController::generateWireGuardConfig(const QString &serverId, const QString &clientName)
{
    ExportResult result;
#ifdef AMNEZIA_LITE
    Q_UNUSED(serverId);
    Q_UNUSED(clientName);
    result.errorCode = ErrorCode::WireGuardNotSupported;
#else

    auto adminConfig = m_serversRepository->selfHostedAdminConfig(serverId);
    if (!adminConfig.has_value()) {
        result.errorCode = ErrorCode::InternalError;
        return result;
    }
    ContainerConfig containerConfig = adminConfig->containerConfig(DockerContainer::WireGuard);

    auto nativeResult = generateNativeConfig(serverId, DockerContainer::WireGuard, containerConfig, clientName);
    if (nativeResult.errorCode != ErrorCode::NoError) {
        result.errorCode = nativeResult.errorCode;
        return result;
    }

    QStringList lines = nativeResult.jsonNativeConfig.value(configKey::config).toString().replace("\r", "").split("\n");
    for (const QString &line : std::as_const(lines)) {
        result.config.append(line + "\n");
    }

    const QString qr = qrCodeUtils::generatePlainQrCodeImage(result.config.toUtf8());
    if (!qr.isEmpty()) {
        result.qrCodes << qr;
    }
#endif
    return result;
}

ExportController::ExportResult ExportController::generateAwgConfig(const QString &serverId, int containerIndex, const QString &clientName)
{
    ExportResult result;

    DockerContainer container = static_cast<DockerContainer>(containerIndex);
    if (container != DockerContainer::Awg && container != DockerContainer::Awg2) {
        result.errorCode = ErrorCode::InternalError;
        return result;
    }
    if (m_usersController->canManageAccess(serverId, container)) {
        return issueAwgAccess(serverId, container, clientName, true);
    }
    auto adminConfig = m_serversRepository->selfHostedAdminConfig(serverId);
    if (!adminConfig.has_value()) {
        result.errorCode = ErrorCode::InternalError;
        return result;
    }
    ContainerConfig containerConfig = adminConfig->containerConfig(container);

    auto nativeResult = generateNativeConfig(serverId, container, containerConfig, clientName);
    if (nativeResult.errorCode != ErrorCode::NoError) {
        result.errorCode = nativeResult.errorCode;
        return result;
    }

    return nativeAwgExport(nativeResult.jsonNativeConfig.value(configKey::config).toString());
}

ExportController::ExportResult ExportController::nativeAwgExport(const QString &rawConfig)
{
    ExportResult result;
    QString config = rawConfig;
    const QStringList lines = config.remove('\r').split('\n');
    for (const QString &line : std::as_const(lines)) {
        result.config.append(line + "\n");
    }

    const QString qr = qrCodeUtils::generatePlainQrCodeImage(result.config.toUtf8());
    if (!qr.isEmpty()) {
        result.qrCodes << qr;
    }
    return result;
}

ExportController::ExportResult ExportController::generateXrayConfig(const QString &serverId, const QString &clientName)
{
    ExportResult result;

    auto adminConfig = m_serversRepository->selfHostedAdminConfig(serverId);
    if (!adminConfig.has_value()) {
        result.errorCode = ErrorCode::InternalError;
        return result;
    }
    ContainerConfig containerConfig = adminConfig->containerConfig(DockerContainer::Xray);

    auto nativeResult = generateNativeConfig(serverId, DockerContainer::Xray, containerConfig, clientName);
    if (nativeResult.errorCode != ErrorCode::NoError) {
        result.errorCode = nativeResult.errorCode;
        return result;
    }

    return nativeXrayExport(nativeResult.jsonNativeConfig);
}

ExportController::ExportResult ExportController::nativeXrayExport(const QJsonObject &xrayConfig, bool completeLink)
{
    ExportResult result;
    QStringList lines = QString(QJsonDocument(xrayConfig).toJson()).replace("\r", "").split("\n");
    for (const QString &line : std::as_const(lines)) {
        result.config.append(line + "\n");
    }

    // Parse the Xray data to extract VLESS parameters and generate string
    QJsonArray outbounds = xrayConfig.value(amnezia::protocols::xray::outbounds).toArray();

    if (outbounds.isEmpty()) {
        result.errorCode = ErrorCode::InternalError;
        return result;
    }

    QJsonObject outbound = outbounds[0].toObject();
    QJsonObject settings = outbound.value(amnezia::protocols::xray::settings).toObject();
    QJsonObject streamSettings = outbound.value(amnezia::protocols::xray::streamSettings).toObject();

    QJsonArray vnext = settings.value(amnezia::protocols::xray::vnext).toArray();
    if (vnext.isEmpty()) {
        result.errorCode = ErrorCode::InternalError;
        return result;
    }

    QJsonObject server = vnext[0].toObject();
    QJsonArray users = server.value(amnezia::protocols::xray::users).toArray();
    if (users.isEmpty()) {
        result.errorCode = ErrorCode::InternalError;
        return result;
    }

    QJsonObject user = users[0].toObject();

    amnezia::serialization::VlessServerObject vlessServer;
    vlessServer.address = server.value(amnezia::protocols::xray::address).toString();
    vlessServer.port = server.value(amnezia::protocols::xray::port).toInt();
    vlessServer.id = user.value(amnezia::protocols::xray::id).toString();
    vlessServer.flow = user.value(amnezia::protocols::xray::flow)
                               .toString(completeLink ? QString() : QStringLiteral("xtls-rprx-vision"));
    vlessServer.encryption = user.value(amnezia::protocols::xray::encryption).toString("none");

    vlessServer.network = streamSettings.value(amnezia::protocols::xray::network).toString("tcp");
    vlessServer.security = streamSettings.value(amnezia::protocols::xray::security).toString("reality");

    if (vlessServer.security == "reality") {
        QJsonObject realitySettings = streamSettings.value(amnezia::protocols::xray::realitySettings).toObject();
        vlessServer.serverName = realitySettings.value(amnezia::protocols::xray::serverName).toString();
        vlessServer.publicKey = realitySettings.value(amnezia::protocols::xray::publicKey).toString();
        vlessServer.shortId = realitySettings.value(amnezia::protocols::xray::shortId).toString();
        vlessServer.fingerprint = realitySettings.value(amnezia::protocols::xray::fingerprint).toString(QString::fromLatin1(amnezia::protocols::xray::defaultFingerprint));
        vlessServer.spiderX = realitySettings.value(amnezia::protocols::xray::spiderX).toString("");
    } else if (vlessServer.security == "tls") {
        QJsonObject tlsSettings = streamSettings.value("tlsSettings").toObject();
        vlessServer.serverName = tlsSettings.value(amnezia::protocols::xray::serverName).toString();
        vlessServer.fingerprint = tlsSettings.value(amnezia::protocols::xray::fingerprint).toString();
    }

    result.nativeConfigString = amnezia::serialization::vless::Serialize(vlessServer, APPLICATION_NAME);
    if (completeLink) {
        namespace px = amnezia::protocols::xray;
        QUrl link(result.nativeConfigString);
        QUrlQuery query(link);
        const auto appendParameter = [&query](const QString &key, const QString &value) {
            if (!value.isEmpty()) {
                query.addQueryItem(key, QString::fromLatin1(QUrl::toPercentEncoding(value)));
            }
        };
        if (vlessServer.security == px::securityTls) {
            const auto tls = streamSettings.value(px::tlsSettings).toObject();
            QStringList alpn;
            for (const auto &item : tls.value(px::alpn).toArray()) {
                alpn.append(item.toString());
            }
            appendParameter(QStringLiteral("flow"), vlessServer.flow);
            appendParameter(QStringLiteral("fp"), vlessServer.fingerprint);
            appendParameter(QStringLiteral("alpn"), alpn.join(','));
            appendParameter(QStringLiteral("pcs"), tls.value(px::pinnedPeerCertSha256).toString());
        }
        if (vlessServer.network == px::networkXhttp) {
            auto xhttp = streamSettings.value(px::xhttpSettings).toObject();
            appendParameter(QStringLiteral("host"), xhttp.take(QStringLiteral("host")).toString());
            appendParameter(QStringLiteral("path"), xhttp.take(QStringLiteral("path")).toString());
            appendParameter(QStringLiteral("mode"), xhttp.take(QStringLiteral("mode")).toString());
            if (!xhttp.isEmpty()) {
                appendParameter(QStringLiteral("extra"),
                                QString::fromUtf8(QJsonDocument(xhttp).toJson(QJsonDocument::Compact)));
            }
        }
        link.setQuery(query);
        result.nativeConfigString = link.toString(QUrl::FullyEncoded);
    }

    return result;
}

bool ExportController::canManageAccess(const QString &serverId, int containerIndex) const
{
    return m_usersController->canManageAccess(serverId, static_cast<DockerContainer>(containerIndex));
}

ErrorCode ExportController::modifyClientAccess(const QString &serverId, int containerIndex, const QString &clientId,
                                               UsersController::AccessAction action, bool expectedDisabled,
                                               const QString &name)
{
    const auto container = static_cast<DockerContainer>(containerIndex);
    return m_usersController->manageAccess(serverId, container, clientId, action, expectedDisabled, { }, name).error;
}

ExportController::ExportResult ExportController::exportClientAccess(const QString &serverId, int containerIndex,
                                                                    const QString &clientId, bool replace,
                                                                    bool expectedDisabled, bool nativeFormat)
{
    const auto container = static_cast<DockerContainer>(containerIndex);
    const auto action = replace ? UsersController::AccessAction::Replace : UsersController::AccessAction::Export;
    auto managed = m_usersController->manageAccess(serverId, container, clientId, action, expectedDisabled, accessDns());
    if (managed.error != ErrorCode::NoError) {
        ExportResult result;
        result.errorCode = managed.error;
        return result;
    }
    return formatClientAccess(serverId, container, std::move(managed.config), nativeFormat);
}

ExportController::ExportResult ExportController::issueAwgAccess(const QString &serverId, DockerContainer container,
                                                                const QString &name, bool nativeFormat)
{
    auto managed = m_usersController->manageAccess(serverId, container, { }, UsersController::AccessAction::IssueAwg,
                                                   false, accessDns(), name);
    if (managed.error != ErrorCode::NoError) {
        ExportResult result;
        result.errorCode = managed.error;
        return result;
    }
    return formatClientAccess(serverId, container, std::move(managed.config), nativeFormat);
}

DnsSettings ExportController::accessDns() const
{
    return { m_appSettingsRepository->primaryDns(), m_appSettingsRepository->secondaryDns() };
}

ExportController::ExportResult ExportController::formatClientAccess(const QString &serverId, DockerContainer container,
                                                                    ProtocolConfig protocol, bool nativeFormat)
{
    const auto admin = m_serversRepository->selfHostedAdminConfig(serverId);
    if (!admin || !admin->containers.contains(container)) {
        ExportResult result;
        result.errorCode = ErrorCode::AccessChanged;
        return result;
    }
    auto config = admin->containerConfig(container);
    config.protocolConfig = std::move(protocol);
    if (!nativeFormat) {
        return connectionExport(*admin, container, config);
    }
    SshSession session;
    const auto configurator = ConfiguratorBase::create(ContainerUtils::defaultProtocol(container), &session);
    const auto dns = admin->getDnsPair(m_appSettingsRepository->useAmneziaDns(), m_appSettingsRepository->primaryDns(),
                                       m_appSettingsRepository->secondaryDns());
    const ProtocolConfig processed =
            configurator->processConfigWithExportSettings({ { dns.first, dns.second } }, config.protocolConfig);
    if (container == DockerContainer::Awg2) {
        return nativeAwgExport(processed.nativeConfig());
    }
    auto result = nativeXrayExport(QJsonDocument::fromJson(processed.nativeConfig().toUtf8()).object(), true);
    if (!result.nativeConfigString.isEmpty()) {
        const auto qr = qrCodeUtils::generatePlainQrCodeImage(result.nativeConfigString.toUtf8());
        if (!qr.isEmpty()) {
            result.qrCodes << qr;
        }
    }
    return result;
}

void ExportController::updateClientManagementModel(const QString &serverId, int containerIndex)
{
    DockerContainer container = static_cast<DockerContainer>(containerIndex);
    emit updateClientsRequested(serverId, container);
}

void ExportController::revokeConfig(int row, const QString &serverId, int containerIndex)
{
    DockerContainer container = static_cast<DockerContainer>(containerIndex);
    emit revokeClientRequested(serverId, row, container);
}

void ExportController::renameClient(int row, const QString &clientName, const QString &serverId, int containerIndex)
{
    DockerContainer container = static_cast<DockerContainer>(containerIndex);
    emit renameClientRequested(serverId, row, clientName, container);
}

QString ExportController::generateVpnUrl(const QByteArray &compressedConfig)
{
    return QString("vpn://%1").arg(QString(compressedConfig.toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals)));
}

QList<QString> ExportController::generateQrCodesFromConfig(const QByteArray &data)
{
    return qrCodeUtils::generateQrCodeImageSeries(data);
}
