#ifndef ACCESSFILES_H
#define ACCESSFILES_H

#include <QByteArray>
#include <QHash>
#include <QJsonObject>
#include <QStringList>
#include <optional>

#include "sshSession.h"

namespace SelfHostedAccess
{
    struct Files
    {
        std::optional<QByteArray> config;
        std::optional<QByteArray> disabled;
        std::optional<QByteArray> clients;
        std::optional<QByteArray> xrayDefaultIdentity;
        QByteArray awgRuntime;
        bool operator==(const Files &other) const
        {
            return config == other.config && disabled == other.disabled && clients == other.clients
                    && xrayDefaultIdentity == other.xrayDefaultIdentity;
        }
    };

    inline constexpr auto disabledProtocolEntry = "protocolEntry";
    inline constexpr auto disabledClientRecord = "clientRecord";
    inline constexpr auto serverIdRole = "accessServerId";
    inline constexpr auto containerRole = "accessContainer";
    inline constexpr auto disabledRole = "accessDisabled";
    inline constexpr auto canExportRole = "accessCanExport";

    QString configPath(DockerContainer container);
    QString disabledPath(DockerContainer container);
    QString clientsPath(DockerContainer container);
    ErrorCode read(SshSession &session, const ServerCredentials &credentials, DockerContainer container, Files &files);
    ErrorCode apply(SshSession &session, const ServerCredentials &credentials, DockerContainer container,
                    const Files &before, const Files &after);

    QHash<QString, QString> awgRuntimeAllowedIps(const Files &files);
    QString nextAwgAddress(const Files &files);
    QByteArray appendAwgPeer(QByteArray config, const QString &publicKey, const QString &presharedKey, const QString &ip);
    QString peerValue(const QString &section, const QString &key);
    QStringList awgSections(const QString &config);
    bool allowedIpsOverlap(const QString &first, const QString &second);
    std::optional<QJsonObject> disabledEntries(const std::optional<QByteArray> &data, DockerContainer container);
}

#endif
