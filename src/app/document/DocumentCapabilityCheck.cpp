#include "app/document/DocumentCapabilityCheck.h"
#include "app/document/QpdfAnnotationReader.h"
#include "app/document/QpdfJson.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QProcessEnvironment>
#include <QStandardPaths>

#include <algorithm>

#ifdef Q_OS_WIN
#include <qt_windows.h>
#endif

namespace atlas::app {
namespace {

constexpr int kQpdfTimeoutMs = 20000;

struct ProcessResult {
    int exitCode{-1};
    QByteArray output;
    QByteArray errors;
    bool finished{false};
};

ProcessResult runQpdf(const QString& qpdf, QStringList arguments, const QString& path, const QString& password) {
    ProcessResult result;
    QProcess process;
    if (!qpdfjson::startQpdf(process, qpdf, std::move(arguments), {path}, password)) return result;
    result.finished = process.waitForFinished(kQpdfTimeoutMs);
    if (!result.finished) {
        process.kill();
        process.waitForFinished(2000);
        return result;
    }
    result.exitCode = process.exitStatus() == QProcess::NormalExit ? process.exitCode() : -1;
    result.output = process.readAllStandardOutput();
    result.errors = process.readAllStandardError();
    return result;
}

QString objectNumber(const QString& reference) { // "12 0 R" → "12 0"
    const auto parts = reference.split(QLatin1Char(' '), Qt::SkipEmptyParts);
    return parts.size() >= 2 ? parts.at(0) + QLatin1Char(',') + parts.at(1) : QString{};
}

qpdfjson::Objects objectsOf(const QByteArray& json) {
    return {QJsonDocument::fromJson(json).object().value(QStringLiteral("qpdf")).toArray().at(1).toObject()};
}

QJsonObject catalogOf(const qpdfjson::Objects& objects) {
    for (const auto& entry : objects.map) {
        const QJsonObject found = entry.toObject().value(QStringLiteral("value")).toObject();
        if (found.value(QStringLiteral("/Type")) == QStringLiteral("/Catalog") || found.contains(QStringLiteral("/Pages"))) return found;
    }
    return {};
}

document::OpeningView openingView(const qpdfjson::Objects& objects) {
    using document::OpeningView;
    const QJsonObject catalog = catalogOf(objects);
    OpeningView view;
    const QString layout = catalog.value(QStringLiteral("/PageLayout")).toString();
    using Layout = OpeningView::Layout;
    if (layout == QStringLiteral("/SinglePage")) view.layout = Layout::single;
    else if (layout == QStringLiteral("/OneColumn")) view.layout = Layout::continuous;
    else if (layout.startsWith(QStringLiteral("/TwoPage"))) view.layout = Layout::facing;
    else if (layout.startsWith(QStringLiteral("/TwoColumn"))) view.layout = Layout::continuousFacing;
    view.coverPage = view.layout >= Layout::facing && layout.endsWith(QStringLiteral("Right"));
    const QString direction = objects.resolve(catalog.value(QStringLiteral("/ViewerPreferences"))).toObject()
                                  .value(QStringLiteral("/Direction")).toString();
    if (direction == QStringLiteral("/R2L")) view.direction = OpeningView::Direction::rightToLeft;
    else if (direction == QStringLiteral("/L2R")) view.direction = OpeningView::Direction::leftToRight;
    const QString mode = catalog.value(QStringLiteral("/PageMode")).toString();
    if (mode == QStringLiteral("/UseOutlines")) view.panel = OpeningView::Panel::bookmarks;
    else if (mode == QStringLiteral("/UseThumbs")) view.panel = OpeningView::Panel::pages;
    return view;
}

} // namespace

QString QpdfInspector::locate() {
    const QString overridden = QProcessEnvironment::systemEnvironment().value(QStringLiteral("ATLAS_QPDF"));
    if (!overridden.isEmpty() && QFileInfo::exists(overridden)) return overridden;
    const QDir appDir{QCoreApplication::applicationDirPath()};
#ifdef Q_OS_WIN
    const QString bundled = appDir.filePath(QStringLiteral("qpdf/qpdf.exe"));
#else
    const QString bundled = appDir.filePath(QStringLiteral("qpdf/qpdf"));
#endif
    if (QFileInfo::exists(bundled)) return bundled;
    return QStandardPaths::findExecutable(QStringLiteral("qpdf"));
}

QString QpdfInspector::rootReference(const QByteArray& trailerJson) {
    const QJsonArray objects = QJsonDocument::fromJson(trailerJson).object().value(QStringLiteral("qpdf")).toArray();
    for (const auto& entry : objects) {
        const QJsonObject trailer = entry.toObject().value(QStringLiteral("trailer")).toObject();
        const QString root = trailer.value(QStringLiteral("value")).toObject().value(QStringLiteral("/Root")).toString();
        if (!root.isEmpty()) return root;
    }
    return {};
}

bool QpdfInspector::hasCatalog(const QByteArray& rootObject, const QString& rootRef) {
    const QJsonArray objects = QJsonDocument::fromJson(rootObject).object().value(QStringLiteral("qpdf")).toArray();
    for (const auto& entry : objects) {
        const QJsonObject catalog =
            entry.toObject().value(QStringLiteral("obj:") + rootRef).toObject().value(QStringLiteral("value")).toObject();
        if (catalog.contains(QStringLiteral("/Pages"))) return true;
    }
    return false;
}

document::PdfFacts QpdfInspector::parse(const QByteArray& encryptAcroform, const QByteArray& rootObject, int exitCode,
                                        const QByteArray& errorOutput) {
    using document::Encryption;
    document::PdfFacts facts;
    const QString errors = QString::fromUtf8(errorOutput).toLower();
    // qpdf: 0 ok, 3 ok with warnings (repaired), 2 error.
    if (exitCode != 0 && exitCode != 3) {
        facts.inspected = true;
        if (errors.contains(QStringLiteral("invalid password"))) {
            facts.encryption = Encryption::openPasswordRequired;
        } else if (errors.contains(QStringLiteral("unsupported")) || errors.contains(QStringLiteral("not supported"))) {
            facts.encryption = Encryption::unsupportedHandler;
        } else {
            facts.readable = false;
        }
        return facts;
    }
    const QJsonObject json = QJsonDocument::fromJson(encryptAcroform).object();
    if (json.isEmpty()) return facts; // not inspected
    facts.inspected = true;
    facts.malformed = exitCode == 3;

    const QJsonObject encrypt = json.value(QStringLiteral("encrypt")).toObject();
    if (encrypt.value(QStringLiteral("encrypted")).toBool()) {
        facts.encryption = encrypt.value(QStringLiteral("ownerpasswordmatched")).toBool()
                               ? Encryption::openedWithOwnerPassword
                               : Encryption::openedWithUserPassword;
        const QJsonObject caps = encrypt.value(QStringLiteral("capabilities")).toObject();
        auto flag = [&caps](const char* name) { return caps.value(QLatin1String(name)).toBool(true); };
        facts.permissions.modifyContents = flag("modify") || flag("modifyother");
        facts.permissions.modifyAnnotations = flag("modifyannotations");
        facts.permissions.fillForms = flag("modifyforms");
        facts.permissions.assemble = flag("modifyassembly");
        facts.permissions.extract = flag("extract");
        facts.permissions.print = flag("printlow") || flag("printhigh");
    }

    const qpdfjson::Objects objects = objectsOf(rootObject);
    facts.opening = openingView(objects);
    const QJsonArray fields = json.value(QStringLiteral("acroform")).toObject().value(QStringLiteral("fields")).toArray();
    for (const auto& field : fields) {
        const QJsonObject f = field.toObject();
        if (f.value(QStringLiteral("fieldtype")).toString() != QStringLiteral("/Sig")) continue;
        const bool isSigned = !f.value(QStringLiteral("value")).isNull();
        if (isSigned) facts.hasSignatures = true;
        if (facts.signatureFields.size() >= 1000) continue; // a hostile file cannot flood the panel
        // Field names are PDF text strings; qpdf gives them as UTF-8. Keep them as given.
        const QByteArray name = f.value(QStringLiteral("fullname")).toString().left(512).toUtf8();
        facts.signatureFields.push_back({std::string{name.constData(), static_cast<std::size_t>(name.size())},
                                         isSigned, std::max(0, f.value(QStringLiteral("pageposfrom1")).toInt()), {}, {}, {}, {}});
        if (!isSigned) continue;
        const QJsonObject signature = objects.resolve(f.value(QStringLiteral("value"))).toObject();
        const auto text = [&](const char* key) {
            return qpdfjson::textString(objects.resolve(signature.value(QLatin1String(key)))).simplified().left(512).toStdString();
        };
        auto& added = facts.signatureFields.back();
        added.by = text("/Name");
        added.date = QpdfAnnotationReader::isoDate(qpdfjson::textString(objects.resolve(signature.value(QStringLiteral("/M")))));
        added.reason = text("/Reason");
        added.location = text("/Location");
    }

    // Certification: /Perms /DocMDP in the document catalog.
    for (const auto& entry : objects.map) {
        const QJsonValue perms = entry.toObject().value(QStringLiteral("value")).toObject().value(QStringLiteral("/Perms"));
        if (perms.isObject() && perms.toObject().contains(QStringLiteral("/DocMDP"))) facts.certified = true;
        if (perms.isString()) facts.certified = true; // indirect /Perms: treat as certified (safe side)
    }
    return facts;
}

QStringList QpdfInspector::alsoNeeded(const QByteArray& encryptAcroform, const QByteArray& rootObject) {
    QStringList needed;
    const QJsonValue settings = catalogOf(objectsOf(rootObject)).value(QStringLiteral("/ViewerPreferences"));
    if (qpdfjson::isRef(settings)) needed.append(objectNumber(settings.toString()));
    const QJsonArray fields = QJsonDocument::fromJson(encryptAcroform).object().value(QStringLiteral("acroform")).toObject()
                                  .value(QStringLiteral("fields")).toArray();
    for (const auto& field : fields) {
        const QJsonObject f = field.toObject();
        if (f.value(QStringLiteral("fieldtype")).toString() != QStringLiteral("/Sig")) continue;
        if (const auto value = f.value(QStringLiteral("value")); qpdfjson::isRef(value)) needed.append(objectNumber(value.toString()));
        if (needed.size() >= 100) break; // the rest are listed without their details
    }
    return needed;
}

document::PdfFacts QpdfInspector::inspect(const QString& qpdf, const QString& path, const QString& password) {
    if (qpdf.isEmpty()) return {}; // not inspected: never claims writability
    const auto main = runQpdf(qpdf, {QStringLiteral("--json=2"), QStringLiteral("--json-key=encrypt"),
                                     QStringLiteral("--json-key=acroform")},
                              path, password);
    if (!main.finished) return {};
    QByteArray rootJson;
    bool catalogRead = true; // only asked for when qpdf could open the file
    if (main.exitCode == 0 || main.exitCode == 3) {
        catalogRead = false;
        const auto trailer = runQpdf(qpdf, {QStringLiteral("--json=2"), QStringLiteral("--json-key=qpdf"),
                                            QStringLiteral("--json-object=trailer")},
                                     path, password);
        const QString rootRef = rootReference(trailer.output);
        const QString root = objectNumber(rootRef);
        if (trailer.finished && !root.isEmpty()) {
            const auto catalog = runQpdf(qpdf, {QStringLiteral("--json=2"), QStringLiteral("--json-key=qpdf"),
                                                QStringLiteral("--json-object=") + root},
                                         path, password);
            rootJson = catalog.output;
            catalogRead = catalog.finished && (catalog.exitCode == 0 || catalog.exitCode == 3) &&
                          hasCatalog(rootJson, rootRef);
            if (const QStringList also = alsoNeeded(main.output, rootJson); catalogRead && !also.isEmpty()) {
                QStringList arguments{QStringLiteral("--json=2"), QStringLiteral("--json-key=qpdf"), QStringLiteral("--json-object=") + root};
                for (const QString& object : also) arguments.append(QStringLiteral("--json-object=") + object);
                // Without the details the check itself still stands.
                if (const auto more = runQpdf(qpdf, arguments, path, password); more.finished && hasCatalog(more.output, rootRef))
                    rootJson = more.output;
            }
        }
    }
    document::PdfFacts facts = parse(main.output, rootJson, main.exitCode, main.errors);
    // A certification Atlas could not look for may be there: never claim the file was checked.
    if (!catalogRead) facts.inspected = false;
    return facts;
}

document::FileFacts FileFactsProbe::probe(const QString& path) {
    document::FileFacts facts;
    const QFileInfo info{path};
    facts.exists = info.exists() && info.isFile();
    if (!facts.exists) return facts;
#ifdef Q_OS_WIN
    const std::wstring native = QDir::toNativeSeparators(info.absoluteFilePath()).toStdWString();
    const DWORD attributes = GetFileAttributesW(native.c_str());
    if (attributes != INVALID_FILE_ATTRIBUTES) {
        facts.readOnlyAttribute = (attributes & FILE_ATTRIBUTE_READONLY) != 0;
        // Files Explorer shows with a cloud icon: contents are fetched on access.
        facts.cloudPlaceholder = (attributes & (FILE_ATTRIBUTE_OFFLINE | 0x00400000 /*RECALL_ON_DATA_ACCESS*/)) != 0;
    }
    // Another program holds the file open for writing if we cannot deny write sharing.
    const HANDLE handle = CreateFileW(native.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                                      FILE_ATTRIBUTE_NORMAL, nullptr);
    if (handle == INVALID_HANDLE_VALUE) {
        facts.sharingLocked = GetLastError() == ERROR_SHARING_VIOLATION;
    } else {
        CloseHandle(handle);
    }
    // Safe save writes a temporary file in the folder; check the folder's ACL without creating anything.
    {
#if QT_VERSION >= QT_VERSION_CHECK(6, 6, 0)
        QNtfsPermissionCheckGuard permissionGuard;
#endif
        facts.folderWritable = QFileInfo{info.absolutePath()}.isWritable();
        if (!facts.readOnlyAttribute) facts.readOnlyAttribute = !info.isWritable();
    }
#else
    facts.readOnlyAttribute = !info.isWritable();
    facts.folderWritable = QFileInfo{info.absolutePath()}.isWritable();
#endif
    return facts;
}

RevisionStamp FileFactsProbe::stamp(const QString& path) {
    const QFileInfo info{path};
    if (!info.exists()) return {};
    return {info.size(), info.lastModified().toUTC()};
}

namespace {
// A PDF that never names /Encrypt has no permissions to respect.
bool mentionsEncryption(const QString& path) {
    QFile file{path};
    if (!file.open(QIODevice::ReadOnly)) return true;
    const QByteArray name = "/Encrypt";
    QByteArray tail;
    while (!file.atEnd()) {
        const QByteArray part = tail + file.read(1 << 20);
        if (part.contains(name) || file.error() != QFileDevice::NoError) return true;
        tail = part.right(name.size() - 1);
    }
    return false;
}
} // namespace

CapabilityCheckResult checkDocumentCapabilities(const QString& path, const QString& password,
                                                const RevisionStamp& baseline) {
    CapabilityCheckResult result;
    result.stamp = FileFactsProbe::stamp(path);
    const document::FileFacts file = FileFactsProbe::probe(path);
    document::PdfFacts pdf;
    if (file.exists && !file.cloudPlaceholder && !file.offline) {
        pdf = QpdfInspector::inspect(QpdfInspector::locate(), path, password);
        if (!pdf.inspected || !pdf.readable) pdf.encryptionUnknown = mentionsEncryption(path);
    }
    document::RevisionFacts revision;
    revision.changedExternally = baseline.valid() && result.stamp.valid() && !(baseline == result.stamp);
    result.assessment = document::assessCapabilities(file, pdf, revision);
    result.pdf = std::move(pdf);
    return result;
}

QVariantMap capabilityMap(const document::CapabilityAssessment& assessment, const document::PdfFacts& pdf) {
    using document::MutationSafety;
    QString state;
    switch (assessment.capabilities.mutation) {
    case MutationSafety::writable: state = QStringLiteral("writable"); break;
    case MutationSafety::permissionRestricted: state = QStringLiteral("restricted"); break;
    case MutationSafety::filesystemReadOnly: state = QStringLiteral("readOnly"); break;
    case MutationSafety::sharingLocked: state = QStringLiteral("locked"); break;
    case MutationSafety::signedOrCertified: state = QStringLiteral("signed"); break;
    case MutationSafety::externalConflict: state = QStringLiteral("changed"); break;
    case MutationSafety::unsupported: state = QStringLiteral("unknown"); break;
    }
    QStringList reasons;
    for (const auto reason : assessment.reasons) reasons.append(QString::fromStdString(document::reasonName(reason)));
    // "Not checked" is wrong for a PDF Atlas did check and found damaged.
    if (state == QStringLiteral("unknown") &&
        (reasons.contains(QStringLiteral("malformed")) || reasons.contains(QStringLiteral("unreadable"))))
        state = QStringLiteral("damaged");
    QVariantList signatures;
    for (const auto& field : pdf.signatureFields) {
        signatures.append(QVariantMap{
            {QStringLiteral("name"), QString::fromUtf8(field.name.data(), static_cast<qsizetype>(field.name.size()))},
            {QStringLiteral("signed"), field.signedField},
            {QStringLiteral("page"), field.page},
            {QStringLiteral("by"), QString::fromStdString(field.by)},
            {QStringLiteral("date"), QString::fromStdString(field.date)},
            {QStringLiteral("reason"), QString::fromStdString(field.reason)},
            {QStringLiteral("location"), QString::fromStdString(field.location)}});
    }
    QVariantMap opening;
    if (pdf.opening.layout != document::OpeningView::Layout::unset) {
        opening.insert(QStringLiteral("display"), static_cast<int>(pdf.opening.layout) - 1);
        opening.insert(QStringLiteral("coverPage"), pdf.opening.coverPage);
    }
    if (pdf.opening.direction != document::OpeningView::Direction::unset)
        opening.insert(QStringLiteral("rightToLeft"), pdf.opening.direction == document::OpeningView::Direction::rightToLeft);
    if (pdf.opening.panel != document::OpeningView::Panel::unset)
        opening.insert(QStringLiteral("panel"), pdf.opening.panel == document::OpeningView::Panel::pages ? QStringLiteral("pages") : QStringLiteral("bookmarks"));
    return {{QStringLiteral("checked"), true},
            {QStringLiteral("state"), state},
            {QStringLiteral("canEmbedOutline"), assessment.capabilities.canEmbedOutline},
            {QStringLiteral("canEmbedAnnotations"), assessment.capabilities.canEmbedAnnotations},
            {QStringLiteral("canKeepLocalResearch"), assessment.canKeepLocalResearch},
            {QStringLiteral("canCopyText"), assessment.capabilities.canCopyText},
            {QStringLiteral("reasons"), reasons},
            {QStringLiteral("inspected"), pdf.inspected},
            {QStringLiteral("certified"), pdf.certified},
            {QStringLiteral("signatures"), signatures},
            {QStringLiteral("opening"), opening}};
}

} // namespace atlas::app
