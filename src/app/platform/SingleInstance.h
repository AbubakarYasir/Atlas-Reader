#pragma once

// One Atlas window per user and profile (ADR-0011). When Atlas is the default
// PDF reader, double-clicking another PDF starts a second process; it hands
// its files to the running window, which opens them as tabs, and quits.

#include <QObject>
#include <QStringList>

class QLocalServer;

namespace atlas::app {

class SingleInstance final : public QObject {
    Q_OBJECT

public:
    // key: what separates instances (the profile folder).
    explicit SingleInstance(const QString& key, QObject* parent = nullptr);

    // Gives the files (absolute paths, may be empty) to a running Atlas.
    // True only when it confirmed; then this process should quit.
    [[nodiscard]] bool forward(const QStringList& files) const;
    // Starts receiving files from later starts. False when not possible.
    bool listen();

    [[nodiscard]] QString serverName() const { return name_; }

signals:
    void filesReceived(const QStringList& files);

private:
    QString name_;
    QLocalServer* server_{};
};

} // namespace atlas::app
