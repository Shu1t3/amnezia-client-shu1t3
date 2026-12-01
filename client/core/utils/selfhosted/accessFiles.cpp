#include "accessFiles.h"

#include <QCryptographicHash>
#include <QFile>
#include <QHostAddress>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSet>
#include <QUuid>
#include <algorithm>
#include <array>

#include "core/utils/constants/configKeys.h"
#include "core/utils/constants/protocolConstants.h"

namespace SelfHostedAccess
{
    namespace
    {
        using File = std::optional<QByteArray>;

        QString fingerprint(const File &file)
        {
            return file.has_value()
                    ? QString::fromLatin1(QCryptographicHash::hash(*file, QCryptographicHash::Sha256).toHex())
                    : QStringLiteral("missing");
        }

        QStringList paths(DockerContainer container)
        {
            QStringList result { configPath(container), disabledPath(container), clientsPath(container) };
            if (container == DockerContainer::Xray) {
                result.append(QString::fromLatin1(protocols::xray::uuidPath));
            }
            return result;
        }

        ErrorCode run(SshSession &session, const ServerCredentials &credentials, const QString &command, QString &output)
        {
            return session.runScript(credentials, command, [&output](const QString &chunk, libssh::Client &) {
                output += chunk;
                return ErrorCode::NoError;
            });
        }
    }

    QString configPath(DockerContainer container)
    {
        return container == DockerContainer::Awg2 ? QString::fromLatin1(protocols::awg::serverConfigPath)
                                                  : QString::fromLatin1(protocols::xray::serverConfigPath);
    }

    QString disabledPath(DockerContainer container)
    {
        return configPath(container) + QStringLiteral(".disabled-access.json");
    }

    QString clientsPath(DockerContainer container)
    {
        return QStringLiteral("/opt/amnezia/%1/clientsTable").arg(ContainerUtils::containerTypeToString(container));
    }

    ErrorCode read(SshSession &session, const ServerCredentials &credentials, DockerContainer container, Files &files)
    {
        const QString name = ContainerUtils::containerToString(container);
        auto remotePaths = paths(container);
        if (container == DockerContainer::Awg2) {
            remotePaths.append(QStringLiteral("awg-runtime"));
        }
        std::optional<QByteArray> awgRuntime;
        const QString command =
                QStringLiteral(
                        "sudo sh -c 'lock=$1; shift; if [ -e \"$lock\" ]; then exec flock -s -w 15 \"$lock\" \"$@\"; "
                        "fi; exec \"$@\"' "
                        "sh /run/lock/amnezia-access-%1.lock sh -c "
                        "'test ! -e \"$1\" || exit 1; shift; exec \"$@\"' sh /run/lock/amnezia-access-%1.pending "
                        "docker exec -i %1 sh -c '"
                        "for file do if [ \"$file\" = awg-runtime ]; then data=$(awg show awg0 allowed-ips) || exit 1; "
                        "printf \"file=\"; printf \"%s\\n\" \"$data\" | LC_ALL=C sort | od -An -v -tx1 || exit 1; "
                        "elif [ -f \"$file\" ]; then printf \"file=\"; od -An -v -tx1 \"$file\" || exit 1; "
                        "elif [ ! -e \"$file\" ]; then printf \"missing\"; else exit 1; fi; printf \"!\"; done; printf "
                        "done' sh %2")
                        .arg(name, remotePaths.join(' '));
        QString output;
        const auto error = run(session, credentials, command, output);
        if (error != ErrorCode::NoError) {
            return error;
        }
        const auto parts = output.split('!');
        if (parts.size() != remotePaths.size() + 1 || parts.last() != QStringLiteral("done")) {
            return ErrorCode::AccessStateUnconfirmed;
        }
        const std::array<File *, 4> fields = { &files.config, &files.disabled, &files.clients,
                                               container == DockerContainer::Awg2 ? &awgRuntime
                                                                                  : &files.xrayDefaultIdentity };
        static const QRegularExpression hex(QStringLiteral(R"(\A[\da-f\s]*\z)"));
        for (qsizetype i = 0; i < remotePaths.size(); ++i) {
            const QString &part = parts.at(i);
            if (part == QStringLiteral("missing")) {
                fields[i]->reset();
            } else if (part.startsWith(QStringLiteral("file=")) && hex.match(part.mid(5)).hasMatch()) {
                *fields[i] = QByteArray::fromHex(part.mid(5).toLatin1());
            } else {
                return ErrorCode::AccessStateUnconfirmed;
            }
        }
        files.awgRuntime = awgRuntime.value_or(QByteArray());
        return files.config.has_value() ? ErrorCode::NoError : ErrorCode::AccessStateUnconfirmed;
    }

    ErrorCode apply(SshSession &session, const ServerCredentials &credentials, DockerContainer container,
                    const Files &before, const Files &after)
    {
        if (before == after) {
            return ErrorCode::NoError;
        }
        if (container == DockerContainer::Awg2 && before.config != after.config) {
            QSet<QString> configured;
            for (const auto &section : awgSections(QString::fromUtf8(before.config.value_or(QByteArray()))).mid(1)) {
                configured.insert(peerValue(section, QStringLiteral("PublicKey")));
            }
            const auto runtime = awgRuntimeAllowedIps(before);
            for (const auto &peer : runtime.keys()) {
                if (!configured.contains(peer)) {
                    return ErrorCode::AccessChanged;
                }
            }
        }
        const QString name = ContainerUtils::containerToString(container);
        const QString work = QStringLiteral("/tmp/amnezia-access-") + QUuid::createUuid().toString(QUuid::WithoutBraces);
        QString output;
        const auto createError =
                run(session, credentials, QStringLiteral("(umask 077; mkdir %1) && printf ready").arg(work), output);
        if (createError != ErrorCode::NoError || output != QStringLiteral("ready")) {
            return ErrorCode::AccessStateUnconfirmed;
        }

        QFile script(QStringLiteral(":/server_scripts/apply_access.sh"));
        if (!script.open(QIODevice::ReadOnly)) {
            session.runScript(credentials, QStringLiteral("rmdir %1").arg(work));
            return ErrorCode::InternalError;
        }
        QByteArray payload = script.readAll();
        payload += "\npaths=(" + paths(container).join(' ').toLatin1() + ")\n";
        const std::array<File, 4> original = { before.config, before.disabled, before.clients,
                                               before.xrayDefaultIdentity };
        const std::array<File, 4> updated = { after.config, after.disabled, after.clients, after.xrayDefaultIdentity };
        QStringList oldHashes;
        QStringList newHashes;
        for (size_t i = 0; i < original.size(); ++i) {
            oldHashes << fingerprint(original[i]);
            newHashes << fingerprint(updated[i]);
        }
        payload += "old=(" + oldHashes.join(' ').toLatin1() + ")\nnew=(" + newHashes.join(' ').toLatin1() + ")\n";
        payload += "expected_awg_runtime=" + fingerprint(before.awgRuntime).toLatin1() + '\n';
        payload += "mkdir \"$work/files\" || finish failed\n";
        for (size_t i = 0; i < original.size(); ++i) {
            if (original[i] == updated[i]) {
                continue;
            }
            const auto append = [&](const File &value, const QByteArray &suffix) {
                if (value.has_value()) {
                    payload += "base64 -d > \"$work/files/" + QByteArray::number(static_cast<int>(i)) + suffix
                            + "\" <<'AMNEZIA_DATA' || finish failed\n";
                    const QByteArray data = value->toBase64();
                    for (qsizetype offset = 0; offset < data.size(); offset += 76) {
                        payload += data.mid(offset, 76) + '\n';
                    }
                    payload += "AMNEZIA_DATA\n";
                }
            };
            append(original[i], ".old");
            append(updated[i], ".new");
        }
        payload += "apply_access\n";
        const auto uploadError = session.uploadFileToHost(credentials, payload, work + QStringLiteral("/apply"));
        if (uploadError != ErrorCode::NoError) {
            session.runScript(credentials, QStringLiteral("rm -rf %1").arg(work));
            return uploadError;
        }

        const QString protocol = container == DockerContainer::Awg2 ? QStringLiteral("awg") : QStringLiteral("xray");
        session.runScript(credentials,
                          QStringLiteral("sudo -n bash -c 'nohup bash \"$1/apply\" \"$@\" </dev/null >/dev/null 2>&1 & "
                                         "wait \"$!\"' bash %1 %2 %3")
                                  .arg(work, name, protocol));

        output.clear();
        const QString status =
                QStringLiteral("sudo -n sh -c 'test -f \"$1/result\" && cat \"$1/result\" && rm -rf \"$1\"' sh %1").arg(work);
        if (run(session, credentials, status, output) != ErrorCode::NoError) {
            return ErrorCode::AccessStateUnconfirmed;
        }
        const QString result = output.trimmed();
        if (result == QStringLiteral("ok"))
            return ErrorCode::NoError;
        if (result == QStringLiteral("changed"))
            return ErrorCode::AccessChanged;
        if (result == QStringLiteral("invalid"))
            return ErrorCode::XrayServerConfigRejected;
        if (result == QStringLiteral("rolled_back"))
            return ErrorCode::AccessRolledBack;
        if (result == QStringLiteral("failed"))
            return ErrorCode::AccessApplyFailed;
        return ErrorCode::AccessStateUnconfirmed;
    }

    QHash<QString, QString> awgRuntimeAllowedIps(const Files &files)
    {
        QHash<QString, QString> peers;
        static const QRegularExpression separators(QStringLiteral(R"([,\s]+)"));
        for (const auto &line : QString::fromUtf8(files.awgRuntime).split('\n', Qt::SkipEmptyParts)) {
            const auto fields = line.split(separators, Qt::SkipEmptyParts);
            if (!fields.isEmpty()) {
                peers.insert(fields.first(), fields.mid(1).join(','));
            }
        }
        return peers;
    }

    QString nextAwgAddress(const Files &files)
    {
        const auto disabled = disabledEntries(files.disabled, DockerContainer::Awg2);
        if (!disabled || !files.config) {
            return { };
        }
        const auto sections = awgSections(QString::fromUtf8(*files.config));
        const auto interfaceAddress = peerValue(sections.first(), QStringLiteral("Address")).section(',', 0, 0).trimmed();
        const auto subnet = QHostAddress::parseSubnet(interfaceAddress);
        const QHostAddress serverIp(interfaceAddress.section('/', 0, 0).trimmed());
        if (subnet.first.protocol() != QAbstractSocket::IPv4Protocol || subnet.second < 1 || subnet.second > 30
            || serverIp.protocol() != QAbstractSocket::IPv4Protocol) {
            return { };
        }
        auto occupied = awgRuntimeAllowedIps(files).values();
        for (const auto &peer : sections.mid(1)) {
            occupied.append(peerValue(peer, QStringLiteral("AllowedIPs")));
        }
        for (const auto &entry : *disabled) {
            occupied.append(
                    peerValue(entry.toObject().value(disabledProtocolEntry).toString(), QStringLiteral("AllowedIPs")));
        }
        QList<std::pair<quint64, quint64>> ranges;
        for (const auto &allowedIps : occupied) {
            for (const auto &ip : allowedIps.split(',', Qt::SkipEmptyParts)) {
                const auto used = QHostAddress::parseSubnet(ip.trimmed());
                if (used.second >= 0 && used.first.protocol() == QAbstractSocket::IPv4Protocol) {
                    const quint64 first = used.first.toIPv4Address();
                    ranges.append({ first, first + (quint64(1) << (32 - used.second)) - 1 });
                }
            }
        }
        std::sort(ranges.begin(), ranges.end());
        quint64 candidate = quint64(serverIp.toIPv4Address()) + 1;
        const quint64 broadcast = quint64(subnet.first.toIPv4Address()) + (quint64(1) << (32 - subnet.second)) - 1;
        for (const auto &[first, last] : std::as_const(ranges)) {
            if (candidate < first) {
                break;
            }
            if (candidate <= last) {
                candidate = last + 1;
            }
        }
        return candidate < broadcast ? QHostAddress(static_cast<quint32>(candidate)).toString() : QString();
    }

    QByteArray appendAwgPeer(QByteArray config, const QString &publicKey, const QString &presharedKey, const QString &ip)
    {
        if (!config.endsWith('\n')) {
            config += '\n';
        }
        return config
                + QStringLiteral("\n[Peer]\nPublicKey = %1\nPresharedKey = %2\nAllowedIPs = %3/32\n")
                          .arg(publicKey, presharedKey, ip)
                          .toUtf8();
    }

    QString peerValue(const QString &section, const QString &key)
    {
        for (const QString &line : section.split('\n')) {
            const auto content = line.left(line.indexOf('#')).trimmed();
            const auto separator = content.indexOf('=');
            if (separator > 0 && content.left(separator).trimmed() == key) {
                return content.mid(separator + 1).trimmed();
            }
        }
        return { };
    }

    QStringList awgSections(const QString &config)
    {
        static const QRegularExpression peer(QStringLiteral(R"(^[ \t]*\[Peer\][ \t]*(?:#[^\n]*)?\r?$)"),
                                             QRegularExpression::MultilineOption);
        QStringList sections;
        auto matches = peer.globalMatch(config);
        qsizetype start = 0;
        while (matches.hasNext()) {
            const auto end = matches.next().capturedStart();
            sections.append(config.mid(start, end - start));
            start = end;
        }
        sections.append(config.mid(start));
        return sections;
    }

    bool allowedIpsOverlap(const QString &first, const QString &second)
    {
        for (const QString &firstIp : first.split(',', Qt::SkipEmptyParts)) {
            const auto a = QHostAddress::parseSubnet(firstIp.trimmed());
            for (const QString &secondIp : second.split(',', Qt::SkipEmptyParts)) {
                const auto b = QHostAddress::parseSubnet(secondIp.trimmed());
                if (a.second >= 0 && b.second >= 0 && a.first.protocol() == b.first.protocol()
                    && (a.first.isInSubnet(b) || b.first.isInSubnet(a))) {
                    return true;
                }
            }
        }
        return false;
    }

    std::optional<QJsonObject> disabledEntries(const std::optional<QByteArray> &data, DockerContainer container)
    {
        if (!data.has_value()) {
            return QJsonObject();
        }
        const auto document = QJsonDocument::fromJson(*data);
        if (!document.isObject()) {
            return std::nullopt;
        }
        const auto entries = document.object();
        for (auto entry = entries.constBegin(); entry != entries.constEnd(); ++entry) {
            const auto disabled = entry.value().toObject();
            const auto record = disabled.value(disabledClientRecord).toObject();
            const auto protocol = disabled.value(disabledProtocolEntry);
            if (entry.key().isEmpty() || record.value(amnezia::configKey::clientId).toString() != entry.key()) {
                return std::nullopt;
            }
            if (container == DockerContainer::Awg2) {
                if (peerValue(protocol.toString(), QStringLiteral("PublicKey")) != entry.key()
                    || peerValue(protocol.toString(), QStringLiteral("AllowedIPs")).isEmpty()) {
                    return std::nullopt;
                }
            } else if (protocol.toObject().value(protocols::xray::id).toString() != entry.key()) {
                return std::nullopt;
            }
        }
        return entries;
    }
}
