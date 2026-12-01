#include "accessKeychain.h"

#if defined(Q_OS_MACOS) && !defined(MACOS_NE)
    #include <QCoreApplication>
    #include <QCryptographicHash>
    #include <QDir>
    #include <QJsonDocument>
    #include <QSaveFile>
    #include <QStandardPaths>
    #include <Security/Security.h>
    #include <limits>
    #include <memory>
    #include <openssl/evp.h>
    #include <openssl/rand.h>
    #include <type_traits>
#endif

using namespace amnezia;

namespace SelfHostedAccess
{
#if defined(Q_OS_MACOS) && !defined(MACOS_NE)
    namespace
    {
        constexpr qsizetype keySize = 32;
        constexpr qsizetype nonceSize = 12;
        constexpr qsizetype tagSize = 16;

        struct ReleaseCF
        {
            void operator()(CFTypeRef item) const
            {
                CFRelease(item);
            }
        };

        template<typename Ref> using CFHandle = std::unique_ptr<std::remove_pointer_t<Ref>, ReleaseCF>;

        QString recordId(const QString &serverId, const QString &clientId)
        {
            const auto bytes =
                    QCryptographicHash::hash(serverId.toUtf8() + '\0' + clientId.toUtf8(), QCryptographicHash::Sha256);
            return QString::fromLatin1(bytes.toHex());
        }

        QString copyDirectory()
        {
            return QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation)
                    + QStringLiteral("/managed-awg-access");
        }

        bool prepareCopyDirectory(const QString &directory)
        {
            if (!QDir().mkpath(directory)
                || !QFile::setPermissions(directory,
                                          QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner)) {
                return false;
            }
            const auto path = QFile::encodeName(directory);
            const CFHandle<CFURLRef> url(CFURLCreateFromFileSystemRepresentation(
                    nullptr, reinterpret_cast<const UInt8 *>(path.constData()), path.size(), true));
            if (!url
                || !CFURLSetResourcePropertyForKey(url.get(), kCFURLIsExcludedFromBackupKey, kCFBooleanTrue, nullptr)) {
                return false;
            }
            CFTypeRef excluded = nullptr;
            const auto read =
                    CFURLCopyResourcePropertyForKey(url.get(), kCFURLIsExcludedFromBackupKey, &excluded, nullptr);
            const CFHandle<CFTypeRef> result(excluded);
            return read && result.get() == kCFBooleanTrue;
        }

        CFHandle<CFMutableDictionaryRef> query(const QString &record)
        {
            CFHandle<CFMutableDictionaryRef> result(CFDictionaryCreateMutable(nullptr, 0, &kCFTypeDictionaryKeyCallBacks,
                                                                              &kCFTypeDictionaryValueCallBacks));
            const auto service = QCoreApplication::applicationName() + QStringLiteral(".self-hosted.awg-access");
            const CFHandle<CFStringRef> account(record.toCFString());
            const CFHandle<CFStringRef> serviceName(service.toCFString());
            CFDictionarySetValue(result.get(), kSecClass, kSecClassGenericPassword);
            CFDictionarySetValue(result.get(), kSecAttrService, serviceName.get());
            CFDictionarySetValue(result.get(), kSecAttrAccount, account.get());
            return result;
        }

        QByteArray randomBytes(qsizetype size)
        {
            QByteArray bytes(size, Qt::Uninitialized);
            return RAND_priv_bytes(reinterpret_cast<unsigned char *>(bytes.data()), static_cast<int>(size)) == 1
                    ? bytes
                    : QByteArray();
        }

        QByteArray crypt(const QByteArray &input, const QByteArray &key, const QByteArray &nonce, QByteArray &tag,
                         bool encrypt)
        {
            if (input.isEmpty() || input.size() > std::numeric_limits<int>::max() || key.size() != keySize
                || nonce.size() != nonceSize || tag.size() != tagSize) {
                return { };
            }
            const std::unique_ptr<EVP_CIPHER_CTX, decltype(&EVP_CIPHER_CTX_free)> context(EVP_CIPHER_CTX_new(),
                                                                                          EVP_CIPHER_CTX_free);
            const auto bytes = [](const QByteArray &data) {
                return reinterpret_cast<const unsigned char *>(data.constData());
            };
            int produced = 0;
            int final = 0;
            QByteArray output(input.size() + EVP_MAX_BLOCK_LENGTH, Qt::Uninitialized);
            auto *buffer = reinterpret_cast<unsigned char *>(output.data());
            if (!context
                || EVP_CipherInit_ex(context.get(), EVP_aes_256_gcm(), nullptr, bytes(key), bytes(nonce), encrypt) != 1
                || (!encrypt && EVP_CIPHER_CTX_ctrl(context.get(), EVP_CTRL_GCM_SET_TAG, tagSize, tag.data()) != 1)
                || EVP_CipherUpdate(context.get(), buffer, &produced, bytes(input), static_cast<int>(input.size())) != 1
                || EVP_CipherFinal_ex(context.get(), buffer + produced, &final) != 1
                || (encrypt && EVP_CIPHER_CTX_ctrl(context.get(), EVP_CTRL_GCM_GET_TAG, tagSize, tag.data()) != 1)) {
                OPENSSL_cleanse(buffer, output.size());
                return { };
            }
            output.resize(produced + final);
            return output;
        }
    }

    bool hasAwgCopy(const QString &serverId, const QString &clientId)
    {
        const auto record = recordId(serverId, clientId);
        return QFile::exists(copyDirectory() + '/' + record);
    }

    ErrorCode readAwgCopy(const QString &serverId, const QString &clientId, AwgProtocolConfig &config)
    {
        const auto record = recordId(serverId, clientId);
        QFile file(copyDirectory() + '/' + record);
        if (!file.exists()) {
            return ErrorCode::AccessCopyMissing;
        }
        if (!file.open(QIODevice::ReadOnly)) {
            return ErrorCode::AccessLocalStorageError;
        }
        auto item = query(record);
        CFDictionarySetValue(item.get(), kSecReturnData, kCFBooleanTrue);
        CFTypeRef found = nullptr;
        const auto status = SecItemCopyMatching(item.get(), &found);
        const CFHandle<CFTypeRef> result(found);
        if (status == errSecItemNotFound) {
            return ErrorCode::AccessCopyMissing;
        }
        if (status != errSecSuccess || !result || CFGetTypeID(result.get()) != CFDataGetTypeID()) {
            return ErrorCode::AccessLocalStorageError;
        }
        auto key = QByteArray::fromCFData(static_cast<CFDataRef>(result.get()));
        const auto data = file.readAll();
        auto tag = data.mid(nonceSize, tagSize);
        auto plaintext = crypt(data.mid(nonceSize + tagSize), key, data.left(nonceSize), tag, false);
        OPENSSL_cleanse(key.data(), key.size());
        config = AwgProtocolConfig::fromJson(QJsonDocument::fromJson(plaintext).object());
        OPENSSL_cleanse(plaintext.data(), plaintext.size());
        if (!config.clientConfig || config.clientConfig->clientId != clientId
            || config.clientConfig->nativeConfig.isEmpty()) {
            return ErrorCode::AccessLocalStorageError;
        }
        return ErrorCode::NoError;
    }

    ErrorCode saveAwgCopy(const QString &serverId, const QString &clientId, const AwgProtocolConfig &config)
    {
        const auto directory = copyDirectory();
        if (!prepareCopyDirectory(directory)) {
            return ErrorCode::AccessLocalStorageError;
        }
        const auto record = recordId(serverId, clientId);
        auto key = randomBytes(keySize);
        const auto nonce = randomBytes(nonceSize);
        QByteArray tag(tagSize, Qt::Uninitialized);
        auto plaintext = QJsonDocument(config.toJson()).toJson(QJsonDocument::Compact);
        const auto encrypted = crypt(plaintext, key, nonce, tag, true);
        OPENSSL_cleanse(plaintext.data(), plaintext.size());
        if (encrypted.isEmpty()) {
            OPENSSL_cleanse(key.data(), key.size());
            return ErrorCode::AccessLocalStorageError;
        }
        auto item = query(record);
        const CFHandle<CFDataRef> value(key.toCFData());
        OPENSSL_cleanse(key.data(), key.size());
        CFDictionarySetValue(item.get(), kSecValueData, value.get());
        if (SecItemAdd(item.get(), nullptr) != errSecSuccess) {
            return ErrorCode::AccessLocalStorageError;
        }
        QSaveFile file(directory + '/' + record);
        const auto payload = nonce + tag + encrypted;
        if (!file.open(QIODevice::WriteOnly) || !file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner)
            || file.write(payload) != payload.size() || !file.commit()) {
            SecItemDelete(query(record).get());
            return ErrorCode::AccessLocalStorageError;
        }
        return ErrorCode::NoError;
    }

    void removeAwgCopy(const QString &serverId, const QString &clientId)
    {
        const auto record = recordId(serverId, clientId);
        QFile::remove(copyDirectory() + '/' + record);
        SecItemDelete(query(record).get());
    }
#else
    bool hasAwgCopy(const QString &, const QString &)
    {
        return false;
    }

    ErrorCode readAwgCopy(const QString &, const QString &, AwgProtocolConfig &)
    {
        return ErrorCode::NotSupportedOnThisPlatform;
    }

    ErrorCode saveAwgCopy(const QString &, const QString &, const AwgProtocolConfig &)
    {
        return ErrorCode::NotSupportedOnThisPlatform;
    }

    void removeAwgCopy(const QString &, const QString &)
    {
    }
#endif
}
