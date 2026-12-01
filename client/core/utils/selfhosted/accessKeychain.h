#ifndef ACCESSKEYCHAIN_H
#define ACCESSKEYCHAIN_H

#include <QString>

#include "core/models/protocols/awgProtocolConfig.h"
#include "core/utils/errorCodes.h"

namespace SelfHostedAccess
{
    bool hasAwgCopy(const QString &serverId, const QString &clientId);
    amnezia::ErrorCode readAwgCopy(const QString &serverId, const QString &clientId, amnezia::AwgProtocolConfig &config);
    amnezia::ErrorCode saveAwgCopy(const QString &serverId, const QString &clientId,
                                   const amnezia::AwgProtocolConfig &config);
    void removeAwgCopy(const QString &serverId, const QString &clientId);
}

#endif
