#include "app/accessibility/TreeItemAccessible.h"
#include "app/annotations/AnnotationDocument.h"
#include "app/annotations/AnnotationSample.h"
#include "app/annotations/AnnotationService.h"
#include "app/annotations/CommentsModel.h"
#include "app/annotations/WindowColors.h"
#include "app/bookmarks/BookmarkModel.h"
#include "app/bookmarks/BookmarkService.h"
#include "app/diagnostics/AccessibilityDump.h"
#include "app/diagnostics/FontFallbackTrace.h"
#include "app/diagnostics/ShellMetrics.h"
#include "app/fonts/InterfaceFonts.h"
#include "app/history/DocumentHistory.h"
#include "app/index/ProfileCopies.h"
#include "app/index/SqliteLibraryIndex.h"
#include "app/library/LibraryController.h"
#include "app/logging/Logging.h"
#include "app/platform/SingleInstance.h"
#include "app/platform/SystemIntegration.h"
#include "app/platform/UpdateInProgress.h"
#include "app/platform/WindowFrame.h"
#include "app/reader/PageThumbnailProvider.h"
#include "app/reader/BooksSearch.h"
#include "app/reader/ReaderController.h"
#include "app/reader/ReaderViewport.h"
#include "app/settings/AppPreferences.h"
#include "app/update/UpdateService.h"

#include <QCommandLineOption>
#include <QCommandLineParser>
#include <QGuiApplication>
#include <QFont>
#include <QFontDatabase>
#include <QDir>
#include <QFileInfo>
#include <QImage>
#include <QLockFile>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QtQml/qqml.h>
#include <QQuickWindow>
#include <QStyleHints>
#include <QProcess>
#include <QSessionManager>
#include <QStandardPaths>
#include <QDateTime>
#include <QLocale>
#include <QSvgRenderer>
#include <QThreadPool>
#include <QTimer>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <optional>
#include <thread>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <qt_windows.h>
#endif

namespace {

// Before the window exists, in the three interface languages.
enum class Ask { nothing, retry, yes };
bool say(const QString& language, const QString& english, const QString& arabic, const QString& urdu, Ask ask = Ask::nothing) {
    const QString text = language == QStringLiteral("ar") ? arabic : language == QStringLiteral("ur") ? urdu : english;
#ifdef Q_OS_WIN
    const UINT direction = text == english ? 0U : (MB_RTLREADING | MB_RIGHT);
    const UINT buttons = ask == Ask::retry ? MB_RETRYCANCEL : ask == Ask::yes ? MB_YESNO : MB_OK;
    const int answer = MessageBoxW(nullptr, reinterpret_cast<const wchar_t*>(text.utf16()), L"Atlas Reader",
                                   buttons | MB_ICONWARNING | direction);
    return answer == IDRETRY || answer == IDYES;
#else
    static_cast<void>(ask);
    std::fputs(qPrintable(text + QLatin1Char('\n')), stderr);
    return false;
#endif
}

// The running Atlas owns this profile but does not answer. Opening it a second
// time could mix up two windows' work, so this start says why it stops.
void showNotAnswering(const QString& language) {
    say(language, QStringLiteral("Atlas Reader is already open but isn't responding. Close it and try again."),
        QStringLiteral("أطلس مفتوح بالفعل لكنه لا يستجيب. أغلقه ثم حاول مرة أخرى."),
        QStringLiteral("اٹلس پہلے سے کھلا ہے مگر جواب نہیں دے رہا۔ اسے بند کر کے دوبارہ کوشش کریں۔"));
}

std::filesystem::path filesystemPath(const QString& value) {
#ifdef _WIN32
    return std::filesystem::path{value.toStdWString()};
#else
    return std::filesystem::path{value.toStdString()};
#endif
}

// The library file cannot be opened: says why, and offers what can be done.
// True when it is worth trying again.
bool settleProfile(const std::filesystem::path& database, const atlas::index::ProfileError& error, const QString& language) {
    using atlas::index::ProfileProblem;
    switch (error.problem()) {
    case ProfileProblem::newer:
        return say(language,
            QStringLiteral("Your library was last used with a newer version of Atlas Reader. Install that version or a later one. Nothing was changed."),
            QStringLiteral("استُخدمت مكتبتك آخر مرة بإصدار أحدث من أطلس. ثبّت ذلك الإصدار أو ما بعده. لم يتغيّر شيء."),
            QStringLiteral("آپ کی لائبریری آخری بار اٹلس کے نئے ورژن میں استعمال ہوئی تھی۔ وہی ورژن یا اس کے بعد کا انسٹال کریں۔ کچھ بھی تبدیل نہیں ہوا۔"));
    case ProfileProblem::busy:
        return say(language,
            QStringLiteral("Another program is using the Atlas library file, perhaps a backup or sync program. Close it and try again."),
            QStringLiteral("يستخدم برنامج آخر ملف مكتبة أطلس، ربما برنامج نسخ احتياطي أو مزامنة. أغلقه ثم أعد المحاولة."),
            QStringLiteral("کوئی اور پروگرام اٹلس کی لائبریری فائل استعمال کر رہا ہے، شاید بیک اپ یا سنک کا پروگرام۔ اسے بند کر کے دوبارہ کوشش کریں۔"), Ask::retry);
    case ProfileProblem::unusable: {
        const QString folder = QDir::toNativeSeparators(QString::fromStdU16String(database.parent_path().u16string()));
        return say(language, QStringLiteral("Atlas can't open its library file. Check that you can save files in this folder:\n%1").arg(folder),
            QStringLiteral("تعذّر على أطلس فتح ملف مكتبته. تأكد من إمكان حفظ الملفات في هذا المجلد:\n%1").arg(folder),
            QStringLiteral("اٹلس اپنی لائبریری فائل نہیں کھول سکا۔ دیکھیں کہ اس فولڈر میں فائلیں محفوظ ہو سکتی ہیں:\n%1").arg(folder), Ask::retry);
    }
    case ProfileProblem::damaged: break;
    }
    const auto copy = atlas::index::newestCopy(database);
    const QString day = copy ? QLocale{language == QLatin1String("ar") ? QStringLiteral("ar_AE") : language}.toString(QDate::fromString(QString::fromStdString(copy->day), Qt::ISODate), QLocale::LongFormat) : QString{};
    const bool wanted = copy
        ? say(language,
            QStringLiteral("The Atlas library file is damaged.\n\nStart with the copy from %1? Bookmarks and comments added since then and not saved in the PDFs will be missing. The damaged file is kept.").arg(day),
            QStringLiteral("ملف مكتبة أطلس تالف.\n\nهل تريد البدء بالنسخة المحفوظة في %1؟ ستغيب الإشارات المرجعية والتعليقات التي أُضيفت بعدها ولم تُحفظ في ملفات PDF. يبقى الملف التالف محفوظًا.").arg(day),
            QStringLiteral("اٹلس کی لائبریری فائل خراب ہو گئی ہے۔\n\nکیا %1 کی کاپی سے شروع کریں؟ اس کے بعد کے وہ بُک مارکس اور تبصرے اس میں نہیں ہوں گے جو پی ڈی ایف میں محفوظ نہیں ہوئے۔ خراب فائل بھی رکھی جائے گی۔").arg(day), Ask::yes)
        : say(language,
            QStringLiteral("The Atlas library file is damaged, and there is no copy of it.\n\nStart with an empty library? Your PDFs are not touched. The damaged file is kept."),
            QStringLiteral("ملف مكتبة أطلس تالف، ولا توجد نسخة منه.\n\nهل تريد البدء بمكتبة فارغة؟ لن تُمس ملفات PDF. يبقى الملف التالف محفوظًا."),
            QStringLiteral("اٹلس کی لائبریری فائل خراب ہو گئی ہے اور اس کی کوئی کاپی نہیں ہے۔\n\nکیا خالی لائبریری سے شروع کریں؟ آپ کی پی ڈی ایف فائلوں کو نہیں چھیڑا جائے گا۔ خراب فائل بھی رکھی جائے گی۔"), Ask::yes);
    return wanted && atlas::index::replaceDamaged(database, copy,
        QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd-HHmmss")).toStdString());
}

// The windows are closed. What is still being stored or drawn has this long to finish: a damaged
// PDF can keep the engine busy without end, and Atlas would stay in the memory, unseen.
void endForCertain(int result, std::chrono::seconds after) {
#ifdef Q_OS_WIN
    std::thread{[result, after] {
        std::this_thread::sleep_for(after);
        TerminateProcess(GetCurrentProcess(), static_cast<UINT>(result));
    }}.detach();
#else
    (void)result;
    (void)after;
#endif
}

// `setup` gets the update to install once everything of Atlas has ended.
int run(int argc, char* argv[], std::optional<atlas::app::UpdateService::Setup>& setup) {
    using MetricsClock = atlas::diagnostics::ShellMetrics::Clock;
    const auto processStart = MetricsClock::now();

    QGuiApplication app(argc, argv);
    // Interface icons are SVG. Referencing Qt Svg keeps its image plugin in
    // the deployed package (windeployqt follows real module imports).
    static_cast<void>(QSvgRenderer::staticMetaObject.className());
    const auto applicationReady = MetricsClock::now();
    MetricsClock::time_point metrics_fontsRegistered{};

    // Bundled Arabic/Urdu fonts are registered once, before anything asks for
    // a font. Adding an application font later (QML FontLoader) invalidates
    // Qt's font database, which then enumerates every installed font again:
    // seconds on font-heavy Windows machines (N1-03).
    for (const QString& file : atlas::fonts::registerBundledFonts()) {
        qCWarning(atlas::logging::startup) << "Bundled font not registered:" << file;
    }
    // Weight 600 becomes an exact match for the system interface font; an
    // inexact match makes Qt read every installed font (see InterfaceFonts.h).
    const QString systemFontFamily = QGuiApplication::font().family();
    const bool semiboldAttached = atlas::fonts::attachSystemSemibold(systemFontFamily);
#ifdef Q_OS_WIN
    if (!semiboldAttached) {
        qCInfo(atlas::logging::startup) << "No semibold face for the system font" << systemFontFamily;
    }
#else
    static_cast<void>(semiboldAttached);
#endif

    // User content can need characters from other fonts; see InterfaceFonts.h.
    // ATLAS_FONT_WARMUP: unset = read the other families in idle slices after the
    // first frame; "0" = leave it to Qt; "hold" = never (CI font check).
    const QString fontWarmupSetting = qEnvironmentVariable("ATLAS_FONT_WARMUP");
    atlas::fonts::ContentFonts contentFonts(fontWarmupSetting == QLatin1String("0") ? atlas::fonts::ContentFonts::Mode::Off
                                            : fontWarmupSetting == QLatin1String("hold")
                                                ? atlas::fonts::ContentFonts::Mode::Hold
                                                : atlas::fonts::ContentFonts::Mode::Idle);
    // Arabic and Urdu in the Windows interface font when it has every character,
    // as Foxit draws them; otherwise the bundled Atlas Sans Arabic (ADR-0013).
    const QString arabicScriptFamily = atlas::fonts::arabicScriptFamily(systemFontFamily);
    contentFonts.setInterfaceFamilies({systemFontFamily, arabicScriptFamily});
    atlas::accessibility::installTreeItemAccessibility(); // before any QML exists
    metrics_fontsRegistered = MetricsClock::now();

    QGuiApplication::setApplicationName(QStringLiteral("Atlas Reader Native"));
    QGuiApplication::setOrganizationName(QStringLiteral("Atlas Reader"));
    QGuiApplication::setApplicationVersion(QStringLiteral(ATLAS_VERSION_STRING));

    atlas::logging::configureLogging();
    atlas::diagnostics::installFontFallbackTrace(); // CI font check only

    QCommandLineParser parser;
    parser.setApplicationDescription(
        QStringLiteral("Atlas Reader Native library and index beta"));
    parser.addHelpOption();
    parser.addVersionOption();

    const QCommandLineOption languageOption(
        {QStringLiteral("language"), QStringLiteral("lang")},
        QStringLiteral("Interface language for this session: en (default), ar or ur."),
        QStringLiteral("language"),
        QStringLiteral("en"));
    const QCommandLineOption themeOption(
        QStringLiteral("theme"),
        QStringLiteral("Theme for this session: system, light, or dark."),
        QStringLiteral("theme"),
        QStringLiteral("system"));
    const QCommandLineOption quitAfterOption(
        QStringLiteral("quit-after-ms"),
        QStringLiteral("Quit automatically after N milliseconds; intended for lifecycle tests."),
        QStringLiteral("milliseconds"),
        QStringLiteral("0"));
    const QCommandLineOption metricsFileOption(
        QStringLiteral("metrics-file"),
        QStringLiteral("Write privacy-safe numeric shell metrics as JSON Lines to this path."),
        QStringLiteral("path"));
    const QCommandLineOption benchmarkShellOption(
        QStringLiteral("benchmark-shell"),
        QStringLiteral("Run the deterministic empty-shell resize exercise after first frame."));
    const QCommandLineOption profileDirectoryOption(
        QStringLiteral("profile-directory"),
        QStringLiteral("Use an explicit Atlas profile directory."),
        QStringLiteral("path"));
    const QCommandLineOption screenshotFileOption(
        QStringLiteral("screenshot-file"),
        QStringLiteral("Save a first-frame PNG for visual QA."),
        QStringLiteral("path"));
    const QCommandLineOption screenshotDelayOption(
        QStringLiteral("screenshot-delay-ms"),
        QStringLiteral("Delay first-frame screenshot capture for asynchronous UI QA."),
        QStringLiteral("milliseconds"),
        QStringLiteral("100"));
    const QCommandLineOption addLibraryRootOption(
        QStringLiteral("add-library-root"),
        QStringLiteral("Add and scan one library root for QA."),
        QStringLiteral("path"));
    const QCommandLineOption showOption(
        QStringLiteral("show"),
        QStringLiteral("Open one surface at startup for visual QA: backstage, skins, preferences[:page], about, ribbon-<tab>, display:<0-3>[:rtl]."),
        QStringLiteral("surface"));
    const QCommandLineOption pageOption(
        QStringLiteral("page"), QStringLiteral("Open the file at this page number or page label."), QStringLiteral("page"));
    const QCommandLineOption searchOption(
        QStringLiteral("search"), QStringLiteral("Find these words in the file."), QStringLiteral("words"));
    const QCommandLineOption nativeFrameOption(
        QStringLiteral("native-frame"),
        QStringLiteral("Use the system window frame instead of Atlas's title bar."));
    const QCommandLineOption windowWidthOption(
        QStringLiteral("window-width"),
        QStringLiteral("Set the initial window width for visual QA."),
        QStringLiteral("pixels"));
    const QCommandLineOption windowHeightOption(
        QStringLiteral("window-height"),
        QStringLiteral("Set the initial window height for visual QA."),
        QStringLiteral("pixels"));

    parser.addPositionalArgument(
        QStringLiteral("files"), QStringLiteral("PDF files to open in the reader. A name may end in #page=12 or #search=words."), QStringLiteral("[files...]"));
    parser.addOption(pageOption);
    parser.addOption(searchOption);
    parser.addOption(languageOption);
    parser.addOption(nativeFrameOption);
    parser.addOption(showOption);
    parser.addOption(themeOption);
    parser.addOption(quitAfterOption);
    parser.addOption(metricsFileOption);
    parser.addOption(benchmarkShellOption);
    parser.addOption(profileDirectoryOption);
    parser.addOption(screenshotFileOption);
    parser.addOption(screenshotDelayOption);
    parser.addOption(addLibraryRootOption);
    parser.addOption(windowWidthOption);
    parser.addOption(windowHeightOption);
    parser.process(app);
    const auto argumentsReady = MetricsClock::now();

    bool quitDelayValid = false;
    const int quitAfterMs = parser.value(quitAfterOption).toInt(&quitDelayValid);
    const int effectiveQuitAfterMs = quitDelayValid && quitAfterMs > 0 ? quitAfterMs : 0;

    qCInfo(atlas::logging::startup).noquote()
        << QStringLiteral("Starting %1 with Qt %2")
               .arg(QGuiApplication::applicationVersion(), QString::fromLatin1(qVersion()));

    atlas::diagnostics::ShellMetrics metrics(
        processStart,
        parser.value(metricsFileOption),
        parser.isSet(benchmarkShellOption),
        &app);
    metrics.recordCheckpoint(QStringLiteral("startup.qgui_application_ready_ms"), applicationReady);
    metrics.recordCheckpoint(QStringLiteral("startup.fonts_registered_ms"), metrics_fontsRegistered);
    metrics.recordCheckpoint(QStringLiteral("startup.arguments_ready_ms"), argumentsReady);
    metrics.recordStage(QStringLiteral("startup.metrics_ready_ms"));

    qmlRegisterType<atlas::app::ReaderViewport>("Atlas.Reader", 1, 0, "ReaderViewport");
    qmlRegisterType<atlas::app::BookmarkModel>("Atlas.Reader", 1, 0, "BookmarkModel");
    qmlRegisterType<atlas::app::AnnotationDocument>("Atlas.Reader", 1, 0, "AnnotationDocument");
    qmlRegisterType<atlas::app::AnnotationSample>("Atlas.Reader", 1, 0, "AnnotationSample");
    qmlRegisterType<atlas::app::WindowColors>("Atlas.Reader", 1, 0, "WindowColors");
    qmlRegisterType<atlas::app::CommentsModel>("Atlas.Reader", 1, 0, "CommentsModel");
    qmlRegisterType<atlas::app::DocumentHistory>("Atlas.Reader", 1, 0, "DocumentHistory");
    qmlRegisterUncreatableType<atlas::app::AnnotationService>(
        "Atlas.Reader", 1, 0, "AnnotationService", QStringLiteral("Provided by the application"));
    qmlRegisterUncreatableType<atlas::app::BookmarkService>(
        "Atlas.Reader", 1, 0, "BookmarkService", QStringLiteral("Provided by the application"));
    qmlRegisterUncreatableType<atlas::app::ReaderController>(
        "Atlas.Reader", 1, 0, "ReaderController", QStringLiteral("Provided by the application"));

    const QString profileDirectory = parser.isSet(profileDirectoryOption)
        ? QDir::cleanPath(parser.value(profileDirectoryOption))
        : QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);

    // QA and measurement runs (CI) keep their own window and never show the
    // welcome dialog or check for updates.
    const bool qaRun = effectiveQuitAfterMs > 0 || parser.isSet(screenshotFileOption) || parser.isSet(showOption)
        || parser.isSet(benchmarkShellOption) || parser.isSet(metricsFileOption);
    QStringList startupFiles;
    for (const auto& file : parser.positionalArguments()) {
        startupFiles.append(atlas::app::ReaderController::requestFor(file, parser.value(pageOption), parser.value(searchOption)));
    }
    // One window per user and profile: a second start (double-clicking another
    // PDF) hands its files to the running Atlas and quits (ADR-0011).
    atlas::app::SingleInstance singleInstance(profileDirectory);
    // Two starts at the same moment both find nobody listening; the lock lets
    // one of them own the profile. A lock left by a crash is taken over.
    QDir{}.mkpath(profileDirectory);
    QLockFile profileLock{QDir{profileDirectory}.filePath(QStringLiteral("atlas.lock"))};
    profileLock.setStaleLockTime(0);
    if (qaRun) {
        // A test run never shares a profile with an open Atlas.
        if (!profileLock.tryLock(0) && profileLock.error() == QLockFile::LockFailedError) {
            qCCritical(atlas::logging::startup) << "Another Atlas is using this profile";
            return EXIT_FAILURE;
        }
    } else {
        if (singleInstance.forward(startupFiles)) return EXIT_SUCCESS;
        if (atlas::app::updateInProgress() && atlas::app::leaveForUpdate(profileDirectory, startupFiles)) return EXIT_SUCCESS;
        startupFiles.append(atlas::app::takeLeftForUpdate(profileDirectory));
        if (!profileLock.tryLock(0) && profileLock.error() == QLockFile::LockFailedError) {
            for (int attempt = 0; attempt < 12; ++attempt) {
                if (singleInstance.forward(startupFiles)) return EXIT_SUCCESS;
                if (profileLock.tryLock(250)) break; // the other one has just closed
            }
            if (!profileLock.isLocked()) {
                const atlas::app::AppPreferences saved{
                    QDir{profileDirectory}.filePath(QStringLiteral("preferences.ini"))};
                showNotAnswering(saved.language());
                return EXIT_FAILURE;
            }
        }
        if (!singleInstance.listen()) qCInfo(atlas::logging::startup) << "Another start could not reach this window";
    }
    const auto database = filesystemPath(QDir{profileDirectory}.filePath(QStringLiteral("library.sqlite3")));
    if (!qaRun && atlas::index::foundDamaged(database) && atlas::index::newestCopy(database)) {
        const atlas::app::AppPreferences saved{QDir{profileDirectory}.filePath(QStringLiteral("preferences.ini"))};
        // Without the copy Atlas goes on with what can still be read.
        settleProfile(database, {atlas::index::ProfileProblem::damaged, "A part of the library file is damaged."}, saved.language());
    }
    std::optional<atlas::app::LibraryController> library;
    while (!library) {
        try {
            library.emplace(database);
        } catch (const atlas::index::ProfileError& error) {
            qCCritical(atlas::logging::startup) << "The library file cannot be opened:" << error.what();
            if (qaRun) return EXIT_FAILURE;
            const atlas::app::AppPreferences saved{QDir{profileDirectory}.filePath(QStringLiteral("preferences.ini"))};
            if (!settleProfile(database, error, saved.language())) return EXIT_FAILURE;
        }
    }
    atlas::app::LibraryController& libraryController = *library;
    atlas::app::ReaderController readerController(filesystemPath(profileDirectory));
    atlas::app::BooksSearch booksSearch(&readerController, database);
    // N5.3: bookmark storage on its own worker, in the same profile database.
    atlas::app::BookmarkService bookmarkService(database);
    // Safe save asks the open reader session for a PDF's password (never QML).
    bookmarkService.setPasswordSource([&readerController](const QString& path) {
        return readerController.passwordForPath(path);
    });
    // N6.3: annotation storage, the same way.
    atlas::app::AnnotationService annotationService(database);
    annotationService.setPasswordSource([&readerController](const QString& path) {
        return readerController.passwordForPath(path);
    });
    atlas::app::AppPreferences preferences(QDir{profileDirectory}.filePath(QStringLiteral("preferences.ini")));
    if (parser.isSet(languageOption)) preferences.overrideLanguage(parser.value(languageOption));
    if (parser.isSet(themeOption)) preferences.overrideThemeMode(parser.value(themeOption));
    if (qaRun && (parser.isSet(languageOption) || parser.isSet(themeOption))) preferences.saveNothing();
    // Installed or portable, default PDF reader, updates (ADR-0011).
    atlas::app::SystemIntegration systemIntegration;
    atlas::app::WindowFrame windowFrame;
    atlas::app::UpdateService updates(QGuiApplication::applicationVersion(), preferences, systemIntegration);

    QObject::connect(&app, &QGuiApplication::commitDataRequest, &updates, [&updates, &readerController](QSessionManager&) { readerController.sessionEnds(); updates.sessionEnds(); },
                     Qt::DirectConnection);

    // Declared after the objects it exposes so it is destroyed first: QML
    // bindings never see a destroyed context object during shutdown.
    // Before the engine, so it outlives every QML binding that reads it.
    atlas::accessibility::AccessibilityNotifier accessibilityNotifier;
    QQmlApplicationEngine engine;
    // An empty QML font family selects a legacy Windows bitmap font under GDI.
    // Preserve the actual platform interface font instead of clearing it.
    engine.rootContext()->setContextProperty(QStringLiteral("atlasSystemFontFamily"),
                                            systemFontFamily);
    engine.rootContext()->setContextProperty(QStringLiteral("atlasArabicFontFamily"),
                                            arabicScriptFamily);
    engine.rootContext()->setContextProperty(QStringLiteral("atlasContentFonts"), &contentFonts);
    engine.rootContext()->setContextProperty(QStringLiteral("atlasUrduFontFamily"),
                                            arabicScriptFamily);
    engine.rootContext()->setContextProperty(QStringLiteral("atlasListArabicFontFamily"),
                                            arabicScriptFamily);
    metrics.recordStage(QStringLiteral("startup.qml_engine_ready_ms"));
    QObject::connect(
        &libraryController,
        &atlas::app::LibraryController::openDocumentRequested,
        &readerController,
        &atlas::app::ReaderController::openLocalFile);
    QObject::connect(&preferences, &atlas::app::AppPreferences::recentFilesChanged, &libraryController,
                     [&] { libraryController.setRecentFiles(preferences.recentFiles()); });
    libraryController.setRecentFiles(preferences.recentFiles());
    for (const auto& rootPath : parser.values(addLibraryRootOption)) {
        libraryController.addRoot(QUrl::fromLocalFile(QDir::cleanPath(rootPath)));
    }
    libraryController.watchFolders();

    engine.rootContext()->setContextProperty(
        QStringLiteral("atlasVersion"), QGuiApplication::applicationVersion());
    engine.rootContext()->setContextProperty(QStringLiteral("preferences"), &preferences);
    engine.rootContext()->setContextProperty(QStringLiteral("nativeFrame"), parser.isSet(nativeFrameOption));
    engine.rootContext()->setContextProperty(QStringLiteral("qaShow"), parser.value(showOption));
    atlas::diagnostics::AccessibilityDump accessibilityDump;
    engine.rootContext()->setContextProperty(QStringLiteral("qaAccessibility"), &accessibilityDump);
    engine.rootContext()->setContextProperty(QStringLiteral("atlasAccessibility"), &accessibilityNotifier);
    engine.rootContext()->setContextProperty(QStringLiteral("libraryController"), &libraryController);
    engine.rootContext()->setContextProperty(QStringLiteral("readerController"), &readerController);
    engine.rootContext()->setContextProperty(QStringLiteral("booksSearch"), &booksSearch);
    engine.rootContext()->setContextProperty(QStringLiteral("bookmarkService"), &bookmarkService);
    engine.rootContext()->setContextProperty(QStringLiteral("annotationService"), &annotationService);
    engine.rootContext()->setContextProperty(QStringLiteral("atlasSystem"), &systemIntegration);
    engine.rootContext()->setContextProperty(QStringLiteral("atlasFrame"), &windowFrame);
    engine.rootContext()->setContextProperty(QStringLiteral("updates"), &updates);
    engine.rootContext()->setContextProperty(QStringLiteral("atlasShowWelcome"), !qaRun && (!preferences.welcomeShown() || preferences.welcomeAgain()));
    // Pages panel thumbnails (engine owns the provider).
    auto* thumbnails = new atlas::app::PageThumbnailProvider;
    QObject thumbnailConnections; // destroyed before the engine deletes the provider
    engine.addImageProvider(QStringLiteral("atlasthumb"), thumbnails);
    const auto refreshThumbnails = [thumbnails, &readerController] { thumbnails->refresh(readerController); };
    QObject::connect(&readerController, &QAbstractItemModel::modelReset, &thumbnailConnections, refreshThumbnails);
    QObject::connect(&readerController, &QAbstractItemModel::dataChanged, &thumbnailConnections, refreshThumbnails);
    QObject::connect(&readerController, &QAbstractItemModel::rowsInserted, &thumbnailConnections, refreshThumbnails);
    QObject::connect(&readerController, &QAbstractItemModel::rowsRemoved, &thumbnailConnections, refreshThumbnails);

    QObject::connect(
        &engine,
        &QQmlApplicationEngine::objectCreationFailed,
        &app,
        [] { QCoreApplication::exit(EXIT_FAILURE); },
        Qt::QueuedConnection);

    metrics.recordStage(QStringLiteral("startup.before_qml_load_ms"));
    engine.loadFromModule(QStringLiteral("AtlasReader"), QStringLiteral("Main"));
    metrics.recordQmlLoaded();

    if (engine.rootObjects().isEmpty()) {
        qCCritical(atlas::logging::startup) << "QML root object was not created";
        return EXIT_FAILURE;
    }

    QTimer copyTimer; // a copy of the library file for each day Atlas is used
    if (!qaRun) {
        const auto keepCopy = [database] {
            const std::string today = QDate::currentDate().toString(Qt::ISODate).toStdString();
            QThreadPool::globalInstance()->start([database, today] {
                if (!atlas::index::keepDailyCopy(database, today)) qCWarning(atlas::logging::startup) << "Could not copy the library file";
            });
        };
        QObject::connect(&copyTimer, &QTimer::timeout, &copyTimer, keepCopy);
        copyTimer.start(std::chrono::hours{1});
        QTimer::singleShot(std::chrono::seconds{20}, &copyTimer, keepCopy);
    }

    // Files passed on the command line (Open with…, drag onto the icon).
    for (const QString& file : startupFiles) readerController.openRequest(file);

    if (auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().constFirst())) {
        bool widthValid = false;
        bool heightValid = false;
        const int requestedWidth = parser.value(windowWidthOption).toInt(&widthValid);
        const int requestedHeight = parser.value(windowHeightOption).toInt(&heightValid);
        if (widthValid && heightValid && requestedWidth > 0 && requestedHeight > 0) {
            window->resize(requestedWidth, requestedHeight);
        }
        if (window->flags().testFlag(Qt::FramelessWindowHint)) windowFrame.attach(window, window->property("firstPlace").toRectF().toRect());
        metrics.attach(window);
        // Files from a later start open here as tabs, and the window comes forward.
        QObject::connect(&singleInstance, &atlas::app::SingleInstance::filesReceived, window,
                         [window, &readerController](const QStringList& files) {
            for (const QString& file : files) readerController.openRequest(file);
            window->setWindowStates(window->windowStates() & ~Qt::WindowMinimized); // maximised stays maximised
            window->show();
            window->raise();
            window->requestActivate();
        });
        const QString screenshotPath = parser.value(screenshotFileOption);
        if (!screenshotPath.isEmpty()) {
            bool screenshotDelayValid = false;
            const int requestedDelay = parser.value(screenshotDelayOption).toInt(&screenshotDelayValid);
            const int screenshotDelay = screenshotDelayValid ? std::max(0, requestedDelay) : 100;
            QObject::connect(window, &QQuickWindow::frameSwapped, window, [window, screenshotPath, screenshotDelay] {
                QTimer::singleShot(screenshotDelay, window, [window, screenshotPath] {
                    const bool saved = window->grabWindow().save(screenshotPath, "PNG");
                    if (!saved) qCWarning(atlas::logging::startup) << "Could not save UI screenshot";
                    // Secondary windows (Preferences) are their own OS windows: each is
                    // saved beside the main one as <name>-<objectName>.png.
                    const QString base = screenshotPath.endsWith(QLatin1String(".png"), Qt::CaseInsensitive)
                        ? screenshotPath.chopped(4) : screenshotPath;
                    for (QWindow* other : QGuiApplication::topLevelWindows()) {
                        auto* quick = qobject_cast<QQuickWindow*>(other);
                        if (!quick || quick == window || !quick->isVisible()) continue;
                        const QString name = quick->objectName().isEmpty() ? QStringLiteral("window") : quick->objectName();
                        if (!quick->grabWindow().save(base + QLatin1Char('-') + name + QStringLiteral(".png"), "PNG")) {
                            qCWarning(atlas::logging::startup) << "Could not save a secondary window screenshot";
                        }
                    }
                });
            }, Qt::SingleShotConnection);
        }
    } else {
        qCCritical(atlas::logging::startup) << "QML root object is not a QQuickWindow";
        return EXIT_FAILURE;
    }

    // Font diagnostics: when the idle read finished and (ATLAS_FONT_PROBE=1)
    // what characters from other scripts cost afterwards.
    const auto reportFonts = [&contentFonts, &metrics, &windowFrame, systemFontFamily] {
        windowFrame.nameButtons();
        if (contentFonts.familiesRead() > 0) {
            metrics.recordStage(QStringLiteral("fonts.warmup_finished_ms"));
            metrics.recordValue(QStringLiteral("fonts.warmup_families"), contentFonts.familiesRead(), QStringLiteral("count"));
        }
        if (qEnvironmentVariable("ATLAS_FONT_PROBE") == QLatin1String("1")) {
            metrics.recordValue(QStringLiteral("fonts.fallback_probe_ms"),
                                atlas::fonts::measureFallbackLookupMs(systemFontFamily), QStringLiteral("ms"));
        }
    };
    QObject::connect(&contentFonts, &atlas::fonts::ContentFonts::readyChanged, &app, reportFonts);
    if (auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().constFirst())) {
        QObject::connect(window, &QQuickWindow::frameSwapped, &app, [&contentFonts, reportFonts, &updates, &systemIntegration, qaRun] {
            if (contentFonts.ready()) {
                reportFonts(); // nothing to read (off, or not Windows)
            } else {
                contentFonts.start();
            }
            systemIntegration.refresh();
            // An automatic update check, when turned on, waits until Atlas is idle.
            if (!qaRun) QTimer::singleShot(8000, &updates, &atlas::app::UpdateService::checkIfDue);
        }, Qt::SingleShotConnection);
    }

    QObject::connect(&app, &QCoreApplication::aboutToQuit, &app, [&metrics] {
        metrics.recordShutdown();
        qCInfo(atlas::logging::startup) << "Atlas Reader Native shutdown cleanly";
    });

    if (effectiveQuitAfterMs > 0) {
        // Not quit(): that would ask about unsaved work, and nobody is there to answer.
        QTimer::singleShot(effectiveQuitAfterMs, &app, [] { QCoreApplication::exit(0); });
    }

    const int result = app.exec();
    endForCertain(result, std::chrono::seconds{30});
    if (!qaRun) setup = updates.setupAtExit();
    return result;
}

} // namespace

int main(int argc, char* argv[]) {
    std::optional<atlas::app::UpdateService::Setup> setup;
    const int result = run(argc, argv, setup);
    if (setup) QProcess::startDetached(setup->program, setup->arguments);
    return result;
}
