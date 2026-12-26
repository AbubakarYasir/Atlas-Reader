#include "app/document/QpdfJson.h"

#include <QDir>
#include <QElapsedTimer>
#include <QProcess>
#include <QRegularExpression>
#include <QThread>

#include <algorithm>

namespace atlas::app::qpdfjson {
namespace {

constexpr qint64 kQpdfTimeoutMs = 120000;

} // namespace

QByteArray validUtf8(QByteArray json) {
    return QUtf8StringView{json}.isValidUtf8() ? json : QString::fromUtf8(json).toUtf8();
}

QString pathForQpdf(const QString& path) {
    const QString native = QDir::toNativeSeparators(path);
#ifdef Q_OS_WIN
    constexpr qsizetype longest = 247; // what every Windows call takes as it is
    if (native.size() <= longest) return native;
    const QString whole = QDir::toNativeSeparators(QDir::cleanPath(path));
    return whole.startsWith(QLatin1String("\\\\")) ? QStringLiteral("\\\\?\\UNC") + whole.mid(1) : QStringLiteral("\\\\?\\") + whole;
#else
    return native;
#endif
}

bool startQpdf(QProcess& process, const QString& qpdf, QStringList arguments, const QStringList& files, const QString& password) {
    QStringList paths;
    for (const auto& file : files) paths << pathForQpdf(file);
    // On the command line qpdf would take the "?" of a long path for a wildcard.
    const auto isLong = [](const QString& text) { return text.contains(QLatin1String("\\\\?\\")); };
    const bool throughInput = std::any_of(paths.begin(), paths.end(), isLong) || std::any_of(arguments.begin(), arguments.end(), isLong);
    if (!password.isEmpty()) arguments << (throughInput ? QStringLiteral("--password=") + password : QStringLiteral("--password-file=-"));
    arguments << QStringLiteral("--") << paths;
    // There each line is an argument, and some hold text from the PDF.
    const auto breaks = [](const QString& text) { return text.contains(u'\n') || text.contains(u'\r'); };
    if (std::any_of(arguments.begin(), arguments.end(), breaks)) return false;
    process.start(qpdf, throughInput ? QStringList{QStringLiteral("@-")} : arguments, QIODevice::ReadWrite);
    if (!process.waitForStarted(5000)) return false;
    if (throughInput) process.write(arguments.join(u'\n').toUtf8() + '\n');
    else if (!password.isEmpty()) process.write(password.toUtf8() + '\n');
    process.closeWriteChannel();
    return true;
}

Run runQpdf(const QString& qpdf, QStringList arguments, const QStringList& files, const QString& password) {
    Run result = runQpdfForBytes(qpdf, std::move(arguments), files, password);
    result.output = validUtf8(std::move(result.output));
    return result;
}

Run runQpdfForBytes(const QString& qpdf, QStringList arguments, const QStringList& files, const QString& password,
                    const std::function<bool(const QByteArray&)>& take, qsizetype mostOutput) {
    Run result;
    QProcess process;
    if (!startQpdf(process, qpdf, std::move(arguments), files, password)) return result;
    QElapsedTimer timer;
    timer.start();
    QByteArray output;
    bool running = true, goOn = true;
    while (running) {
        running = !process.waitForFinished(25) && process.state() != QProcess::NotRunning;
        if (const QByteArray piece = process.readAllStandardOutput(); take) goOn = goOn && take(piece);
        else output += piece;
        if (output.size() > mostOutput) goOn = false;
        if (!running && !goOn) return result;
        if (running && (!goOn || timer.elapsed() > kQpdfTimeoutMs || QThread::currentThread()->isInterruptionRequested())) {
            process.kill();
            process.waitForFinished(2000);
            return result;
        }
    }
    result.exitCode = process.exitStatus() == QProcess::NormalExit ? process.exitCode() : -1;
    result.output = std::move(output);
    result.errors = process.readAllStandardError();
    return result;
}

bool isRef(const QJsonValue& value) {
    static const QRegularExpression pattern{QStringLiteral("\\A\\d{1,10} \\d{1,10} R\\z")};
    return value.isString() && pattern.match(value.toString()).hasMatch();
}

QString textString(const QJsonValue& value) {
    const QString raw = value.toString();
    if (raw.startsWith(QStringLiteral("u:"))) return raw.mid(2);
    if (raw.startsWith(QStringLiteral("b:"))) return QString::fromLatin1(QByteArray::fromHex(raw.mid(2).toLatin1()));
    return {};
}

QJsonObject Objects::dict(const QString& ref) const {
    const QJsonObject wrapper = map.value(QStringLiteral("obj:") + ref).toObject();
    if (wrapper.contains(QStringLiteral("value"))) return wrapper.value(QStringLiteral("value")).toObject();
    return wrapper.value(QStringLiteral("stream")).toObject().value(QStringLiteral("dict")).toObject();
}

QJsonValue Objects::resolve(const QJsonValue& value) const {
    if (!isRef(value)) return value;
    const QJsonObject wrapper = map.value(QStringLiteral("obj:") + value.toString()).toObject();
    if (wrapper.contains(QStringLiteral("value"))) return wrapper.value(QStringLiteral("value"));
    return wrapper.value(QStringLiteral("stream")).toObject().value(QStringLiteral("dict"));
}

QJsonValue inherited(const Objects& objects, QJsonObject node, const QString& key) {
    for (int depth = 0; depth < 64; ++depth) {
        if (node.contains(key)) return objects.resolve(node.value(key));
        const QJsonValue parent = node.value(QStringLiteral("/Parent"));
        if (!isRef(parent)) break;
        node = objects.dict(parent.toString());
    }
    return {};
}

QJsonArray pageBox(const Objects& objects, const QJsonObject& page) {
    const auto box = [&](const QString& key) -> QJsonArray {
        const QJsonArray raw = inherited(objects, page, key).toArray();
        if (raw.size() != 4) return {};
        double side[4];
        for (int i = 0; i < 4; ++i) {
            const QJsonValue value = objects.resolve(raw.at(i));
            if (!value.isDouble()) return {};
            side[i] = value.toDouble();
        }
        const QJsonArray sorted{std::min(side[0], side[2]), std::min(side[1], side[3]), std::max(side[0], side[2]), std::max(side[1], side[3])};
        return side[0] == side[2] || side[1] == side[3] ? QJsonArray{} : sorted;
    };
    const QJsonArray given = box(QStringLiteral("/MediaBox"));
    const QJsonArray media = given.isEmpty() ? QJsonArray{0.0, 0.0, 612.0, 792.0} : given;
    const QJsonArray crop = box(QStringLiteral("/CropBox"));
    if (crop.isEmpty()) return media;
    const QJsonArray both{std::max(crop.at(0).toDouble(), media.at(0).toDouble()), std::max(crop.at(1).toDouble(), media.at(1).toDouble()),
                          std::min(crop.at(2).toDouble(), media.at(2).toDouble()), std::min(crop.at(3).toDouble(), media.at(3).toDouble())};
    return both.at(2).toDouble() > both.at(0).toDouble() && both.at(3).toDouble() > both.at(1).toDouble() ? both : media;
}

} // namespace atlas::app::qpdfjson
