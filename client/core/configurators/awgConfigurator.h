#ifndef AWGCONFIGURATOR_H
#define AWGCONFIGURATOR_H

#include <QObject>

#include "wireguardConfigurator.h"

class AwgConfigurator : public WireguardConfigurator
{
    Q_OBJECT
public:
    AwgConfigurator(SshSession* sshSession, QObject *parent = nullptr);

    amnezia::ProtocolConfig createConfig(const amnezia::ServerCredentials &credentials, amnezia::DockerContainer container,
                                const amnezia::ContainerConfig &containerConfig,
                                const amnezia::DnsSettings &dnsSettings,
                                amnezia::ErrorCode &errorCode) override;
    amnezia::ProtocolConfig buildAccessConfig(const amnezia::ServerCredentials &credentials,
                                              amnezia::DockerContainer container,
                                              const amnezia::ContainerConfig &containerConfig,
                                              const amnezia::DnsSettings &dnsSettings, ConnectionData data,
                                              amnezia::ErrorCode &errorCode);

private:
    amnezia::ProtocolConfig toAwgConfig(const amnezia::ContainerConfig &containerConfig,
                                        amnezia::ProtocolConfig wireguardConfig, amnezia::ErrorCode &errorCode);
};

#endif // AWGCONFIGURATOR_H
