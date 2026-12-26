#pragma once

// Running the qpdf CLI and walking its JSON (version 2) output. Shared by the
// outline and annotation code in app/document; nothing outside it uses qpdf.

#include <QByteArray>
#include <QJsonArray>
#include <QJsonObject>
#include <QJsonValue>
#include <QString>
#include <QStringList>

#include <functional>

class QProcess;

namespace atlas::app::qpdfjson {

struct Run final {
    int exitCode{-1}; // -1: did not start, did not finish or crashed
    QByteArray output;
    QByteArray errors;
    // qpdf exits with 3 when it read the file but had to warn about it.
    [[nodiscard]] bool readable() const noexcept { return exitCode == 0 || exitCode == 3; }
};

// qpdf prints the names of images as they are, and a PDF made on an Arabic Windows
// can name one after a folder in the old code page. Qt reads no JSON with such
// bytes in it. The objects themselves are not affected: qpdf escapes names there.
[[nodiscard]] QByteArray validUtf8(QByteArray json);

// A path as qpdf can open it: past 260 characters it needs the long form Windows has.
[[nodiscard]] QString pathForQpdf(const QString& path);

// The password goes through standard input, never the command line.
[[nodiscard]] bool startQpdf(QProcess& process, const QString& qpdf, QStringList arguments, const QStringList& files,
                             const QString& password);
[[nodiscard]] Run runQpdf(const QString& qpdf, QStringList arguments, const QStringList& files, const QString& password);
// The same for a PDF on standard output: its bytes as they are.
// `take` gets them as they come, and nothing is kept. It says whether to go on.
[[nodiscard]] Run runQpdfForBytes(const QString& qpdf, QStringList arguments, const QStringList& files, const QString& password,
                                  const std::function<bool(const QByteArray&)>& take = {}, qsizetype mostOutput = 1024LL * 1024 * 1024); // a PDF made to fill the memory

// "12 0 R"
[[nodiscard]] bool isRef(const QJsonValue& value);

// A PDF text string; empty for anything else.
[[nodiscard]] QString textString(const QJsonValue& value);

struct Objects final {
    QJsonObject map; // the second element of the "qpdf" array
    // An object's dictionary (a stream's dictionary for a stream).
    [[nodiscard]] QJsonObject dict(const QString& ref) const;
    [[nodiscard]] QJsonValue resolve(const QJsonValue& value) const;
};

// A page attribute, inherited through /Parent when the page does not set it.
[[nodiscard]] QJsonValue inherited(const Objects& objects, QJsonObject node, const QString& key);

// What of a page is shown: [left, bottom, right, top] of its crop box, no larger than its
// media box, as it is drawn. Empty when the page has neither.
// Never empty: a page without a usable size is shown as a Letter page, as the engine shows it.
[[nodiscard]] QJsonArray pageBox(const Objects& objects, const QJsonObject& page);

} // namespace atlas::app::qpdfjson
