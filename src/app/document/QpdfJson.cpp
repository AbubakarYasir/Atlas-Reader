#include "app/document/QpdfJson.h"

#include <QDir>
#include <QProcess>
#include <QRegularExpression>

namespace atlas::app::qpdfjson {
namespace {

constexpr int kQpdfTimeoutMs = 120000;

} // namespace

QByteArray validUtf8(QByteArray json) {
    return QUtf8StringView{json}.isValidUtf8() ? json : QString::fromUtf8(json).toUtf8();
}

Run runQpdf(const QString& qpdf, QStringList arguments, const QStringList& files, const QString& password) {
    Run result;
    if (!password.isEmpty()) arguments << QStringLiteral("--password-file=-");
    arguments << QStringLiteral("--");
    for (const auto& file : files) arguments << QDir::toNativeSeparators(file);
    QProcess process;
    process.start(qpdf, arguments, QIODevice::ReadWrite);
    if (!process.waitForStarted(5000)) return result;
    if (!password.isEmpty()) process.write(password.toUtf8() + '\n');
    process.closeWriteChannel();
    if (!process.waitForFinished(kQpdfTimeoutMs)) {
        process.kill();
        process.waitForFinished(2000);
        return result;
    }
    result.exitCode = process.exitStatus() == QProcess::NormalExit ? process.exitCode() : -1;
    result.output = validUtf8(process.readAllStandardOutput());
    result.errors = process.readAllStandardError();
    return result;
}

bool isRef(const QJsonValue& value) {
    static const QRegularExpression pattern{QStringLiteral("^\\d+ \\d+ R$")};
    return value.isString() && pattern.match(value.toString()).hasMatch();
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

} // namespace atlas::app::qpdfjson
