#include "app/platform/SingleInstance.h"

#include <QCryptographicHash>
#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLocalServer>
#include <QLocalSocket>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace atlas::app {
namespace {

constexpr int kConnectMs = 400;
constexpr int kReplyMs = 2000;
constexpr qsizetype kMaxMessage = 1 << 20; // 1 MiB of paths is far more than any real start

} // namespace

SingleInstance::SingleInstance(const QString& key, QObject* parent) : QObject{parent} {
    // Local socket names are shared by everyone on the computer: the user name
    // and the profile keep instances of different people and profiles apart.
    const QString user = qEnvironmentVariable("USERNAME", qEnvironmentVariable("USER"));
    const QByteArray digest = QCryptographicHash::hash((user + QLatin1Char('|') + QDir::cleanPath(key).toLower()).toUtf8(),
                                                       QCryptographicHash::Sha256);
    name_ = QStringLiteral("atlas-reader-") + QString::fromLatin1(digest.toHex().left(24));
}

bool SingleInstance::forward(const QStringList& files) const {
    QLocalSocket socket;
    socket.connectToServer(name_);
    if (!socket.waitForConnected(kConnectMs)) return false;
#ifdef Q_OS_WIN
    // Windows lets the running window come to the front only with our consent.
    AllowSetForegroundWindow(ASFW_ANY);
#endif
    QJsonArray paths;
    for (const QString& file : files) paths.append(file);
    socket.write(QJsonDocument{paths}.toJson(QJsonDocument::Compact) + '\n');
    if (!socket.waitForBytesWritten(kReplyMs)) return false;
    while (!socket.canReadLine()) {
        if (!socket.waitForReadyRead(kReplyMs)) return false;
    }
    return socket.readLine().trimmed() == "ok";
}

bool SingleInstance::listen() {
    if (server_) return true;
    server_ = new QLocalServer(this);
    server_->setSocketOptions(QLocalServer::UserAccessOption);
    if (!server_->listen(name_)) {
        // A server left behind by a crash (not on Windows, where pipes vanish).
        static_cast<void>(QLocalServer::removeServer(name_));
        if (!server_->listen(name_)) {
            delete server_;
            server_ = nullptr;
            return false;
        }
    }
    connect(server_, &QLocalServer::newConnection, this, [this] {
        while (QLocalSocket* socket = server_->nextPendingConnection()) {
            connect(socket, &QLocalSocket::disconnected, socket, &QObject::deleteLater);
            connect(socket, &QLocalSocket::readyRead, this, [this, socket] {
                if (socket->bytesAvailable() > kMaxMessage) {
                    socket->abort();
                    return;
                }
                if (!socket->canReadLine()) return;
                const QJsonDocument message = QJsonDocument::fromJson(socket->readLine());
                QStringList files;
                for (const QJsonValue& value : message.array()) {
                    if (value.isString() && !value.toString().isEmpty()) files.append(value.toString());
                }
                socket->write("ok\n");
                socket->flush();
                socket->disconnectFromServer();
                emit filesReceived(files);
            });
        }
    });
    return true;
}

} // namespace atlas::app
