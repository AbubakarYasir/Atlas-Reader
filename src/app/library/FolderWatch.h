#pragma once

// Tells when PDFs in the library's folders come, go or change, and when a folder can be
// reached again. Every folder has a thread of its own that nothing waits for: a network
// drive that is switched off can take half a minute to answer. On USB drives and memory
// cards no folder is held open, because Windows would then refuse to eject them; there
// Atlas only notices that the drive came back.

#include <QObject>
#include <QString>

#include <filesystem>
#include <map>
#include <memory>
#include <string>

namespace atlas::app {

class FolderWatch final : public QObject {
    Q_OBJECT

public:
    explicit FolderWatch(QObject* parent = nullptr);
    ~FolderWatch() override;

    // The folders by ID, in place of those watched before.
    void watch(const std::map<std::string, std::filesystem::path>& folders);

signals:
    void changed(const QString& folderId); // also when the folder is reached, the first time or again
    void unreachable(const QString& folderId);

private:
    struct Watched;
    static void run(const std::shared_ptr<Watched>& folder);
    static void stop(Watched& folder);

    std::map<std::string, std::shared_ptr<Watched>> folders_;
};

} // namespace atlas::app
