#include "exportUiController.h"

#include <QDebug>

#include "../systemController.h"
#include "core/utils/qrCodeUtils.h"

ExportUiController::ExportUiController(ExportController* exportController, QObject *parent)
    : QObject(parent),
      m_exportController(exportController)
{
    connect(m_exportController, &ExportController::revokeFinished, this, [this](ErrorCode errorCode) {
        if (errorCode == ErrorCode::NoError) {
            emit revokeConfigFinished();
        } else {
            emit exportErrorOccurred(errorCode);
        }
    });
}

void ExportUiController::generateFullAccessConfig(const QString &serverId)
{
    clearPreviousConfig();
    auto result = m_exportController->generateFullAccessConfig(serverId);
    applyExportResult(result);
}

void ExportUiController::generateConnectionConfig(const QString &serverId, int containerIndex, const QString &clientName)
{
    clearPreviousConfig();
    auto result = m_exportController->generateConnectionConfig(serverId, containerIndex, clientName);
    applyExportResult(result);
}

void ExportUiController::generateOpenVpnConfig(const QString &serverId, const QString &clientName)
{
    clearPreviousConfig();
    auto result = m_exportController->generateOpenVpnConfig(serverId, clientName);
    applyExportResult(result);
}

void ExportUiController::generateWireGuardConfig(const QString &serverId, const QString &clientName)
{
    clearPreviousConfig();
    auto result = m_exportController->generateWireGuardConfig(serverId, clientName);
    applyExportResult(result);
}

void ExportUiController::generateAwgConfig(const QString &serverId, int containerIndex, const QString &clientName)
{
    clearPreviousConfig();
    auto result = m_exportController->generateAwgConfig(serverId, containerIndex, clientName);
    applyExportResult(result);
}


void ExportUiController::generateXrayConfig(const QString &serverId, const QString &clientName)
{
    clearPreviousConfig();
    auto result = m_exportController->generateXrayConfig(serverId, clientName);
    applyExportResult(result);
}

void ExportUiController::generateQrFromString(const QString &text)
{
    clearPreviousConfig();
    m_config = text;
    m_qrCodes = qrCodeUtils::generateQrCodeImageSeries(text.toUtf8());
    emit exportConfigChanged();
}

void ExportUiController::generateQrFromStringRaw(const QString &text)
{
    clearPreviousConfig();
    m_config = text;
    m_qrCodes = { qrCodeUtils::generatePlainQrCodeImage(text.toUtf8()) };
    emit exportConfigChanged();
}

QString ExportUiController::getConfig()
{
    return m_config;
}

QString ExportUiController::getNativeConfigString()
{
    return m_nativeConfigString;
}

QList<QString> ExportUiController::getQrCodes()
{
    return m_qrCodes;
}

void ExportUiController::exportConfig(const QString &fileName)
{
    if (!SystemController::saveFile(fileName, m_config)) {
        qInfo() << "ExportUiController::exportConfig: save or share was cancelled or failed";
    }
}

bool ExportUiController::canManageAccess(const QString &serverId, int containerIndex) const
{
    return m_exportController->canManageAccess(serverId, containerIndex);
}

bool ExportUiController::setClientAccessEnabled(const QString &serverId, int containerIndex, const QString &clientId,
                                                bool enabled)
{
    const auto action = enabled ? UsersController::AccessAction::Activate : UsersController::AccessAction::Deactivate;
    return reportAccessResult(m_exportController->modifyClientAccess(serverId, containerIndex, clientId, action, enabled));
}

bool ExportUiController::exportClientAccess(const QString &serverId, int containerIndex, const QString &clientId,
                                            bool replace, bool disabled, bool nativeFormat)
{
    clearPreviousConfig();
    const auto result =
            m_exportController->exportClientAccess(serverId, containerIndex, clientId, replace, disabled, nativeFormat);
    applyExportResult(result);
    return result.errorCode == ErrorCode::NoError && !result.config.isEmpty();
}

bool ExportUiController::renameManagedClient(const QString &serverId, int containerIndex, const QString &clientId,
                                             bool disabled, const QString &name)
{
    return reportAccessResult(m_exportController->modifyClientAccess(
            serverId, containerIndex, clientId, UsersController::AccessAction::Rename, disabled, name));
}

bool ExportUiController::revokeManagedClient(const QString &serverId, int containerIndex, const QString &clientId,
                                             bool disabled)
{
    const auto error = m_exportController->modifyClientAccess(serverId, containerIndex, clientId,
                                                              UsersController::AccessAction::Revoke, disabled);
    if (!reportAccessResult(error)) {
        return false;
    }
    emit revokeConfigFinished();
    return true;
}

bool ExportUiController::reportAccessResult(ErrorCode error)
{
    if (error == ErrorCode::NoError) {
        return true;
    }
    emit exportErrorOccurred(error);
    return false;
}

void ExportUiController::updateClientManagementModel(const QString &serverId, int containerIndex)
{
    m_exportController->updateClientManagementModel(serverId, containerIndex);
}

void ExportUiController::revokeConfig(int row, const QString &serverId, int containerIndex)
{
    m_exportController->revokeConfig(row, serverId, containerIndex);
}

void ExportUiController::renameClient(int row, const QString &clientName, const QString &serverId, int containerIndex)
{
    m_exportController->renameClient(row, clientName, serverId, containerIndex);
}

int ExportUiController::getQrCodesCount()
{
    return m_qrCodes.size();
}

void ExportUiController::clearPreviousConfig()
{
    m_config.clear();
    m_nativeConfigString.clear();
    m_qrCodes.clear();

    emit exportConfigChanged();
}

void ExportUiController::applyExportResult(const ExportController::ExportResult &result)
{
    if (result.errorCode != ErrorCode::NoError) {
        emit exportErrorOccurred(result.errorCode);
        return;
    }

    m_config = result.config;
    m_nativeConfigString = result.nativeConfigString;
    m_qrCodes = result.qrCodes;

    emit exportConfigChanged();
}

void ExportUiController::setConfigFromString(const QString &config, const QString &fileName)
{
    clearPreviousConfig();
    m_config = config;
    emit exportConfigChanged();
    if (!fileName.isEmpty()) {
        SystemController::saveFile(fileName, m_config);
    }
}
