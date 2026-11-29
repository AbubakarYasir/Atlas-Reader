// One window per user and profile (ADR-0011): a second start hands its files
// to the running Atlas; different profiles never share a window.
#include "app/platform/SingleInstance.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QTemporaryDir>
#include <QThread>

#include <atomic>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {

void require(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

} // namespace

int main(int argc, char** argv) {
    QCoreApplication app{argc, argv};
    try {
        QTemporaryDir profile;
        QTemporaryDir otherProfile;
        require(profile.isValid() && otherProfile.isValid(), "temporary profiles");

        atlas::app::SingleInstance first{profile.path()};
        require(!first.forward({}), "With nothing running, a start keeps its own window.");
        require(first.listen(), "The first start receives later ones.");

        QStringList received;
        int deliveries = 0;
        QObject::connect(&first, &atlas::app::SingleInstance::filesReceived, &app, [&](const QStringList& files) {
            received = files;
            ++deliveries;
        });

        // The second start runs in its own thread, as a second process would.
        const QStringList files{QStringLiteral("C:/Books/كتاب.pdf"), QStringLiteral("D:/書/a b.pdf")};
        std::atomic<int> result{-1};
        QThread* second = QThread::create([&] {
            const atlas::app::SingleInstance again{profile.path()};
            result = again.forward(files) ? 1 : 0;
        });
        second->start();
        QElapsedTimer timer;
        timer.start();
        while (!second->isFinished() && timer.elapsed() < 10'000) QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
        second->wait();
        delete second;
        QCoreApplication::processEvents();
        require(result == 1, "The second start is told the running window took its files.");
        require(deliveries == 1 && received == files, "The running window receives the files unchanged.");

        atlas::app::SingleInstance other{otherProfile.path()};
        require(other.serverName() != first.serverName(), "Another profile is another window.");
        require(!other.forward(files), "Nothing is handed to a window of another profile.");
    } catch (const std::exception& error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        return 1;
    }
    std::cout << "single instance: all checks passed\n";
    return 0;
}
