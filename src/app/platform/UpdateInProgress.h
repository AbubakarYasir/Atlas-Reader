#pragma once

// Atlas started while setup is replacing its files (ADR-0011): it leaves what it was
// asked to open in the profile folder and ends at once. Setup sees the note and opens
// Atlas when it is done.

#include <QString>
#include <QStringList>

namespace atlas::app {

// True while a silent setup of Atlas runs on this computer.
[[nodiscard]] bool updateInProgress();
// False when a note from a minute ago is still there: setup got stuck, so Atlas starts.
[[nodiscard]] bool leaveForUpdate(const QString& profileFolder, const QStringList& files);
// What a start during the last update was asked to open; the note goes away.
[[nodiscard]] QStringList takeLeftForUpdate(const QString& profileFolder);

} // namespace atlas::app
