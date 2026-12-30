#include "iosbackend.h"

#include <QDateTime>
#include <QDir>
#include <QInputDialog>
#include <QLineEdit>
#include <QMessageBox>
#include <QProcess>
#include <QTcpSocket>
#include <QWidget>
#include <cstdlib>

#ifdef HAVE_IOS_TRANSFER_DEPS
#include <libssh2.h>
#include <libssh2_sftp.h>
#include <plist/plist.h>
#endif

namespace {
constexpr int IProxyPort = 2222;
constexpr const char *BundleIdentifier = "com.ninjakiwi.bloonstd5";
constexpr const char *ContainerRoot = "/var/mobile/Containers/Data/Application";

#ifdef HAVE_IOS_TRANSFER_DEPS
class IOSConnection
{
public:
    explicit IOSConnection(QWidget *parent) : m_parent(parent) {}
    ~IOSConnection() { close(); }

    bool open(QString *error)
    {
        if (libssh2_init(0) != 0) {
            *error = QStringLiteral("Could not initialize the SSH library.");
            return false;
        }
        m_sshInitialized = true;

        // The environment override is useful for testing against iDroid's SSH
        // service through `adb forward`; normal iPhone use starts iproxy itself.
        const QString overrideHost = qEnvironmentVariable("BTD5_IOS_SSH_HOST");
        const int overridePort = qEnvironmentVariableIntValue("BTD5_IOS_SSH_PORT");
        const QString host = overrideHost.isEmpty() ? QStringLiteral("127.0.0.1") : overrideHost;
        const int port = overrideHost.isEmpty() || overridePort <= 0 ? IProxyPort : overridePort;
        if (overrideHost.isEmpty()) {
            m_proxy.start(QStringLiteral("iproxy"), {QStringLiteral("2222:22")});
            if (!m_proxy.waitForStarted(5000)) {
                *error = QStringLiteral("Could not start iproxy. Install libusbmuxd and ensure iproxy is in PATH.\n\n")
                         + m_proxy.errorString();
                return false;
            }
        }

        m_socket.connectToHost(host, static_cast<quint16>(port));
        if (!m_socket.waitForConnected(10000)) {
            *error = QStringLiteral("Could not connect to the iPhone over USB. Check that it is connected, trusted, and has an SSH server running.\n\n")
                     + m_socket.errorString();
            return false;
        }

        m_session = libssh2_session_init();

        if (!m_session) {
            *error = QStringLiteral("Could not initialize SSH session.");
            return false;
        }

        libssh2_session_set_blocking(m_session, 1);

        const int rc = libssh2_session_handshake(
            m_session,
            static_cast<libssh2_socket_t>(m_socket.socketDescriptor())
            );

        if (rc != 0) {
            char *message = nullptr;
            int messageLength = 0;

            libssh2_session_last_error(
                m_session, &message, &messageLength, 0
                );

            *error = QStringLiteral("SSH handshake failed (%1): %2")
                         .arg(rc)
                         .arg(message ? QString::fromUtf8(message, messageLength)
                                      : QStringLiteral("Unknown error"));
            return false;
        }

        const char *fingerprint = libssh2_hostkey_hash(m_session, LIBSSH2_HOSTKEY_HASH_SHA256);
        if (!fingerprint) {
            *error = QStringLiteral("Could not obtain the SSH host-key fingerprint.");
            return false;
        }
        QByteArray fingerprintHex = QByteArray(fingerprint, 32).toHex(':').toUpper();
        if (QMessageBox::question(m_parent, QStringLiteral("Verify iPhone SSH host key"),
                                  QStringLiteral("Confirm that this is your device's SSH host key.\n\nSHA-256: %1\n\nOnly continue if you trust this device.").arg(QString::fromLatin1(fingerprintHex)),
                                  QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) {
            *error = QStringLiteral("SSH host key was not accepted.");
            return false;
        }

        bool accepted = false;
        const QString username = QInputDialog::getText(m_parent, QStringLiteral("iPhone SSH login"),
                                                         QStringLiteral("SSH username:"), QLineEdit::Normal,
                                                         QStringLiteral("mobile"), &accepted).trimmed();
        if (!accepted || username.isEmpty()) {
            *error = QStringLiteral("SSH login cancelled.");
            return false;
        }
        const QString password = QInputDialog::getText(m_parent, QStringLiteral("iPhone SSH login"),
                                                        QStringLiteral("SSH password:"), QLineEdit::Password,
                                                        QString(), &accepted);
        if (!accepted) {
            *error = QStringLiteral("SSH login cancelled.");
            return false;
        }
        if (libssh2_userauth_password(m_session, username.toUtf8().constData(), password.toUtf8().constData()) != 0) {
            *error = QStringLiteral("SSH authentication failed. Check the username and password.");
            return false;
        }

        m_sftp = libssh2_sftp_init(m_session);
        if (!m_sftp) {
            *error = QStringLiteral("Could not initialize SFTP. Ensure the device's SSH server supports SFTP.");
            return false;
        }
        return true;
    }

    QString findSavePath(QString *error)
    {
        LIBSSH2_SFTP_HANDLE *directory = libssh2_sftp_opendir(m_sftp, ContainerRoot);
        if (!directory) {
            *error = QStringLiteral("Cannot list iOS application containers. The SSH account may not have permission to access them.");
            return {};
        }

        char name[512];
        char longEntry[1024];
        QString result;
        while (true) {
            const int count = libssh2_sftp_readdir_ex(directory, name, sizeof(name) - 1,
                                                       longEntry, sizeof(longEntry) - 1, nullptr);
            if (count <= 0)
                break;
            name[count] = '\0';
            const QString entryName = QString::fromUtf8(name);
            if (entryName == QStringLiteral(".") || entryName == QStringLiteral(".."))
                continue;
            const QString metadataPath = QStringLiteral("%1/%2/.com.apple.mobile_container_manager.metadata.plist")
                                             .arg(QString::fromLatin1(ContainerRoot), entryName);
            QByteArray metadata;
            if (!readRemoteFile(metadataPath, &metadata, nullptr))
                continue;

            plist_t plist = nullptr;
            plist_format_t plistFormat = PLIST_FORMAT_NONE;
            const plist_err_t plistError = plist_from_memory(metadata.constData(),
                                                              static_cast<uint32_t>(metadata.size()),
                                                              &plist, &plistFormat);
            if (plistError != PLIST_ERR_SUCCESS || !plist) {
                if (plist)
                    plist_free(plist);
                continue;
            }
            plist_t identifierNode = plist_dict_get_item(plist, "MCMMetadataIdentifier");
            char *identifier = nullptr;
            if (identifierNode)
                plist_get_string_val(identifierNode, &identifier);
            const bool match = identifier && QByteArray(identifier) == BundleIdentifier;
            if (identifier)
                free(identifier);
            plist_free(plist);
            if (match) {
                result = QStringLiteral("%1/%2/Documents/Profile.save").arg(QString::fromLatin1(ContainerRoot), entryName);
                break;
            }
        }
        libssh2_sftp_closedir(directory);
        if (result.isEmpty())
            *error = QStringLiteral("Could not find the Bloons TD 5 application container (com.ninjakiwi.bloonstd5).");
        return result;
    }

    bool readRemoteFile(const QString &path, QByteArray *data, QString *error)
    {
        LIBSSH2_SFTP_HANDLE *file = libssh2_sftp_open(m_sftp, path.toUtf8().constData(), LIBSSH2_FXF_READ, 0);
        if (!file) {
            if (error) *error = QStringLiteral("Could not open remote file: %1").arg(path);
            return false;
        }
        data->clear();
        char buffer[32768];
        while (true) {
            const ssize_t count = libssh2_sftp_read(file, buffer, sizeof(buffer));
            if (count == 0)
                break;
            if (count < 0) {
                libssh2_sftp_close(file);
                if (error) *error = QStringLiteral("Error while reading remote file: %1").arg(path);
                return false;
            }
            data->append(buffer, static_cast<int>(count));
        }
        libssh2_sftp_close(file);
        return true;
    }

    bool download(QByteArray *save, QString *error)
    {
        const QString path = findSavePath(error);
        return !path.isEmpty() && readRemoteFile(path, save, error);
    }

    bool upload(const QByteArray &save, QString *error)
    {
        const QString path = findSavePath(error);
        if (path.isEmpty())
            return false;
        const QString temporaryPath = path + QStringLiteral(".btd5-transfer-tmp");
        LIBSSH2_SFTP_HANDLE *file = libssh2_sftp_open(m_sftp, temporaryPath.toUtf8().constData(),
                                                       LIBSSH2_FXF_WRITE | LIBSSH2_FXF_CREAT | LIBSSH2_FXF_TRUNC,
                                                       LIBSSH2_SFTP_S_IRUSR | LIBSSH2_SFTP_S_IWUSR);
        if (!file) {
            *error = QStringLiteral("Could not create a temporary save in the BTD5 container. Check write permissions.");
            return false;
        }
        int offset = 0;
        while (offset < save.size()) {
            const ssize_t written = libssh2_sftp_write(file, save.constData() + offset,
                                                        static_cast<size_t>(save.size() - offset));
            if (written <= 0) {
                libssh2_sftp_close(file);
                libssh2_sftp_unlink(m_sftp, temporaryPath.toUtf8().constData());
                *error = QStringLiteral("Failed while uploading the save file.");
                return false;
            }
            offset += static_cast<int>(written);
        }
        libssh2_sftp_close(file);

        QByteArray verification;
        if (!readRemoteFile(temporaryPath, &verification, error) || verification != save) {
            libssh2_sftp_unlink(m_sftp, temporaryPath.toUtf8().constData());
            if (error && error->isEmpty()) *error = QStringLiteral("Uploaded save verification failed.");
            return false;
        }

        const QString backupPath = path + QStringLiteral(".backup-%1").arg(QDateTime::currentDateTimeUtc().toString(QStringLiteral("yyyyMMdd-HHmmss")));
        const QByteArray encodedPath = path.toUtf8();
        const QByteArray encodedBackup = backupPath.toUtf8();
        const QByteArray encodedTemporary = temporaryPath.toUtf8();
        LIBSSH2_SFTP_ATTRIBUTES existingAttributes;
        const bool originalExists = libssh2_sftp_stat_ex(m_sftp, encodedPath.constData(),
                                                          static_cast<unsigned int>(encodedPath.size()),
                                                          LIBSSH2_SFTP_STAT, &existingAttributes) == 0;
        if (originalExists && libssh2_sftp_rename_ex(m_sftp, encodedPath.constData(), static_cast<unsigned int>(encodedPath.size()),
                                                     encodedBackup.constData(), static_cast<unsigned int>(encodedBackup.size()),
                                                     LIBSSH2_SFTP_RENAME_ATOMIC | LIBSSH2_SFTP_RENAME_NATIVE) != 0) {
            libssh2_sftp_unlink(m_sftp, encodedTemporary.constData());
            *error = QStringLiteral("Could not back up the existing Profile.save. No replacement was made.");
            return false;
        }
        if (libssh2_sftp_rename_ex(m_sftp, encodedTemporary.constData(), static_cast<unsigned int>(encodedTemporary.size()),
                                   encodedPath.constData(), static_cast<unsigned int>(encodedPath.size()),
                                   LIBSSH2_SFTP_RENAME_ATOMIC | LIBSSH2_SFTP_RENAME_NATIVE) != 0) {
            if (originalExists)
                libssh2_sftp_rename_ex(m_sftp, encodedBackup.constData(), static_cast<unsigned int>(encodedBackup.size()),
                                       encodedPath.constData(), static_cast<unsigned int>(encodedPath.size()),
                                       LIBSSH2_SFTP_RENAME_NATIVE);
            libssh2_sftp_unlink(m_sftp, encodedTemporary.constData());
            *error = QStringLiteral("Could not install the new save. The original save backup was restored where possible.");
            return false;
        }
        return true;
    }

private:
    void close()
    {
        if (m_sftp) { libssh2_sftp_shutdown(m_sftp); m_sftp = nullptr; }
        if (m_session) { libssh2_session_disconnect(m_session, "Transfer complete"); libssh2_session_free(m_session); m_session = nullptr; }
        if (m_socket.isOpen()) m_socket.close();
        if (m_proxy.state() != QProcess::NotRunning) { m_proxy.terminate(); if (!m_proxy.waitForFinished(1500)) { m_proxy.kill(); m_proxy.waitForFinished(); } }
        if (m_sshInitialized) { libssh2_exit(); m_sshInitialized = false; }
    }

    QWidget *m_parent = nullptr;
    QProcess m_proxy;
    QTcpSocket m_socket;
    LIBSSH2_SESSION *m_session = nullptr;
    LIBSSH2_SFTP *m_sftp = nullptr;
    bool m_sshInitialized = false;
};
#endif
}

bool IOSBackend::readSave(QWidget *parent, QByteArray *save, QString *error)
{
#ifndef HAVE_IOS_TRANSFER_DEPS
    Q_UNUSED(parent); Q_UNUSED(save);
    if (error) *error = QStringLiteral("iOS transfer support was not built. Install libssh2, libplist, and iproxy, then rebuild.");
    return false;
#else
    IOSConnection connection(parent);
    return connection.open(error) && connection.download(save, error);
#endif
}

bool IOSBackend::writeSave(QWidget *parent, const QByteArray &save, QString *error)
{
#ifndef HAVE_IOS_TRANSFER_DEPS
    Q_UNUSED(parent); Q_UNUSED(save);
    if (error) *error = QStringLiteral("iOS transfer support was not built. Install libssh2, libplist, and iproxy, then rebuild.");
    return false;
#else
    IOSConnection connection(parent);
    return connection.open(error) && connection.upload(save, error);
#endif
}
