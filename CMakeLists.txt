cmake_minimum_required(VERSION 3.28)

project(
    AtlasReaderNative
    VERSION 2.0.0
    DESCRIPTION "Atlas Reader by DerekSol (dereksol.com)"
    LANGUAGES CXX
)

set(ATLAS_PRERELEASE "beta.3.1-n6-review.1" CACHE STRING "Atlas prerelease identifier")
set(ATLAS_VERSION_STRING "${PROJECT_VERSION}-${ATLAS_PRERELEASE}")
option(ATLAS_WARNINGS_AS_ERRORS "Treat Atlas compiler warnings as errors" OFF)
option(ATLAS_ENABLE_PDFIUM_PROBE "Build the N2 PDFium qualification probe" OFF)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

find_package(Qt6 6.10 REQUIRED COMPONENTS Core Concurrent Gui Network Quick QuickPrivate Qml QuickControls2 Pdf Svg Test)
find_package(unofficial-sqlite3 CONFIG REQUIRED)
qt_standard_project_setup(REQUIRES 6.10)

if(ATLAS_ENABLE_PDFIUM_PROBE)
    find_package(PDFium REQUIRED)
endif()

# Sources are UTF-8 (Arabic/Urdu test strings); MSVC otherwise reads the ANSI code page.
if(MSVC)
    add_compile_options(/utf-8)
    # Control Flow Guard: a damaged PDF must not lead the program to other code.
    add_compile_options(/guard:cf)
    add_link_options(/guard:cf)
endif()

function(atlas_enable_warnings target)
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4 /permissive- /Zc:__cplusplus)
        if(ATLAS_WARNINGS_AS_ERRORS)
            target_compile_options(${target} PRIVATE /WX)
        endif()
    else()
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
        if(ATLAS_WARNINGS_AS_ERRORS)
            target_compile_options(${target} PRIVATE -Werror)
        endif()
    endif()
endfunction()

add_library(atlas_core INTERFACE)
target_include_directories(atlas_core INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_compile_features(atlas_core INTERFACE cxx_std_23)

add_library(atlas_document_policy STATIC
    src/core/document/CapabilityPolicy.cpp
    src/core/document/CapabilityPolicy.h
    src/core/document/DocumentCapabilities.h
)
target_include_directories(atlas_document_policy PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(atlas_document_policy PUBLIC atlas_core)
atlas_enable_warnings(atlas_document_policy)

add_library(atlas_reader_session STATIC
    src/core/reader/ReaderSessionModel.cpp
    src/core/reader/ReaderSessionModel.h
)
target_include_directories(atlas_reader_session PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(atlas_reader_session PUBLIC atlas_core)
atlas_enable_warnings(atlas_reader_session)

add_library(atlas_reader_viewport STATIC
    src/core/reader/ViewportLayout.cpp
    src/core/reader/ViewHistory.cpp
    src/core/reader/ViewHistory.h
    src/core/reader/TextSearch.cpp
    src/core/reader/TextSearch.h
    src/core/reader/LatinForms.h
    src/core/reader/JoinLines.cpp
    src/core/reader/JoinLines.h
    src/core/reader/TextCaret.cpp
    src/core/reader/TextCaret.h
    src/core/reader/ViewportLayout.h
    src/core/reader/RenderPlanner.cpp
    src/core/reader/RenderPlanner.h
)
target_include_directories(atlas_reader_viewport PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(atlas_reader_viewport PUBLIC atlas_core)
atlas_enable_warnings(atlas_reader_viewport)

# N6: annotation model, page geometry, ink geometry and editing (pure C++).
add_library(atlas_annotation_core STATIC
    src/core/annotations/Annotation.cpp
    src/core/annotations/Annotation.h
    src/core/annotations/AnnotationEditor.cpp
    src/core/annotations/AnnotationEditor.h
    src/core/annotations/AnnotationReconcile.cpp
    src/core/annotations/AnnotationReconcile.h
    src/core/annotations/GeometryCodec.cpp
    src/core/annotations/PagePaint.cpp
    src/core/annotations/PagePaint.h
    src/core/annotations/GeometryCodec.h
    src/core/annotations/InkGeometry.cpp
    src/core/annotations/InkGeometry.h
    src/core/annotations/PageGeometry.cpp
    src/core/annotations/PageGeometry.h
    src/core/annotations/ReadingOrder.cpp
    src/core/annotations/ReadingOrder.h
    src/core/annotations/ShapeFit.cpp
    src/core/annotations/ShapeFit.h
)
target_include_directories(atlas_annotation_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(atlas_annotation_core PUBLIC atlas_core)
atlas_enable_warnings(atlas_annotation_core)

add_library(atlas_bookmark_overlay STATIC
    src/core/bookmarks/BookmarkEditor.cpp
    src/core/bookmarks/BookmarkEditor.h
    src/core/bookmarks/BookmarkOverlay.cpp
    src/core/bookmarks/BookmarkOverlay.h
    src/core/bookmarks/BookmarkSearch.cpp
    src/core/bookmarks/HeadingDetector.cpp
    src/core/bookmarks/OutlineSavePlan.cpp
    src/core/bookmarks/Reconcile.cpp
    src/core/bookmarks/BookmarkSearch.h
    src/core/bookmarks/LocationEnvelope.cpp
    src/core/bookmarks/LocationEnvelope.h
    src/core/bookmarks/OverlayTreeIndex.cpp
    src/core/bookmarks/OverlayTreeIndex.h
    src/core/bookmarks/Utf8.h
)
target_include_directories(atlas_bookmark_overlay PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(atlas_bookmark_overlay PUBLIC atlas_core atlas_reader_viewport)
atlas_enable_warnings(atlas_bookmark_overlay)

add_library(atlas_document_identity STATIC
    src/core/index/DocumentIdentityReconciler.cpp
    src/core/index/DocumentIdentityReconciler.h
)
target_include_directories(atlas_document_identity PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(atlas_document_identity PUBLIC atlas_core)
atlas_enable_warnings(atlas_document_identity)

add_library(atlas_file_identity STATIC
    src/app/index/IFileIdentityProvider.h
    src/app/index/NativeFileIdentityProvider.cpp
    src/app/index/NativeFileIdentityProvider.h
)
target_include_directories(atlas_file_identity PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(atlas_file_identity PUBLIC atlas_core)
atlas_enable_warnings(atlas_file_identity)

add_library(atlas_library_index STATIC
    src/core/index/BookSearch.cpp
    src/core/index/BookSearch.h
    src/core/index/LibraryRecord.h
    src/app/index/ProfileCopies.cpp
    src/app/index/ProfileCopies.h
    src/app/index/SqliteLibraryIndex.cpp
    src/app/index/SqliteLibraryIndex.h
)
target_include_directories(atlas_library_index PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(atlas_library_index PUBLIC atlas_core atlas_document_identity atlas_reader_viewport unofficial::sqlite3::sqlite3)
atlas_enable_warnings(atlas_library_index)

add_library(atlas_bookmark_store STATIC
    src/app/bookmarks/SqliteBookmarkOverlay.cpp
    src/app/bookmarks/SqliteBookmarkOverlay.h
    src/app/storage/SqliteProfile.h
)
target_include_directories(atlas_bookmark_store PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(atlas_bookmark_store PUBLIC atlas_core atlas_bookmark_overlay unofficial::sqlite3::sqlite3)
atlas_enable_warnings(atlas_bookmark_store)

add_library(atlas_annotation_store STATIC
    src/app/annotations/SqliteAnnotationStore.cpp
    src/app/annotations/SqliteAnnotationStore.h
    src/app/storage/SqliteProfile.h
)
target_include_directories(atlas_annotation_store PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(atlas_annotation_store PUBLIC atlas_annotation_core)
target_link_libraries(atlas_annotation_store PRIVATE unofficial::sqlite3::sqlite3)
atlas_enable_warnings(atlas_annotation_store)

add_library(atlas_library_scanner STATIC
    src/app/index/LibraryScanner.cpp
    src/app/index/LibraryScanner.h
    src/app/index/LibraryPathKey.cpp
    src/app/index/LibraryPathKey.h
    src/app/index/NativeLibraryEnumerator.cpp
    src/app/index/NativeLibraryEnumerator.h
    src/app/index/ILibraryEnumerator.h
)
target_include_directories(atlas_library_scanner PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(atlas_library_scanner PUBLIC atlas_core)
atlas_enable_warnings(atlas_library_scanner)

add_library(atlas_library_scan_service STATIC
    src/app/index/LibraryScanService.cpp
    src/app/index/LibraryScanService.h
)
target_include_directories(atlas_library_scan_service PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(atlas_library_scan_service PUBLIC atlas_library_scanner atlas_library_index atlas_file_identity)
atlas_enable_warnings(atlas_library_scan_service)

add_library(atlas_library_document_inspector STATIC
    src/app/index/ILibraryDocumentInspector.h
    src/app/index/LibraryMetadataPolicy.cpp
    src/app/index/LibraryMetadataPolicy.h
    src/app/index/QtPdfDocumentInspector.cpp
    src/app/index/QtPdfDocumentInspector.h
)
target_include_directories(atlas_library_document_inspector PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(atlas_library_document_inspector PUBLIC atlas_core Qt6::Core Qt6::Pdf)
atlas_enable_warnings(atlas_library_document_inspector)

add_library(atlas_library_ingestion STATIC
    src/app/index/LibraryIngestionService.cpp
    src/app/index/LibraryIngestionService.h
)
target_include_directories(atlas_library_ingestion PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(atlas_library_ingestion PUBLIC
    atlas_library_scan_service atlas_library_document_inspector atlas_library_index
)
atlas_enable_warnings(atlas_library_ingestion)

add_library(atlas_app_support STATIC
    src/app/accessibility/TreeItemAccessible.cpp
    src/app/accessibility/TreeItemAccessible.h
    src/app/fonts/InterfaceFonts.cpp
    src/app/fonts/InterfaceFonts.h
    src/app/diagnostics/AccessibilityDump.cpp
    src/app/diagnostics/AccessibilityDump.h
    src/app/diagnostics/FontFallbackTrace.cpp
    src/app/diagnostics/FontFallbackTrace.h
    src/app/diagnostics/ShellMetrics.cpp
    src/app/diagnostics/ShellMetrics.h
    src/app/logging/Logging.cpp
    src/app/logging/Logging.h
    src/app/annotations/AnnotationStyle.cpp
    src/app/annotations/AnnotationStyle.h
    src/app/settings/AppPreferences.cpp
    src/app/settings/AppPreferences.h
    src/app/platform/SingleInstance.cpp
    src/app/platform/SingleInstance.h
    src/app/platform/ShortcutKeys.cpp
    src/app/platform/ShortcutKeys.h
    src/app/platform/UpdateInProgress.cpp
    src/app/platform/SystemIntegration.cpp
    src/app/platform/SystemIntegration.h
    src/app/platform/WindowFrame.cpp
    src/app/platform/WindowFrame.h
    src/app/update/ReleaseFeed.cpp
    src/app/update/ReleaseFeed.h
    src/app/update/UpdateService.cpp
    src/app/update/UpdateService.h
)
target_include_directories(atlas_app_support PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(atlas_app_support PUBLIC atlas_annotation_core Qt6::Core Qt6::Concurrent Qt6::Gui Qt6::Network Qt6::Quick PRIVATE Qt6::QuickPrivate)
if(WIN32)
    target_link_libraries(atlas_app_support PRIVATE dwmapi)
endif()
atlas_enable_warnings(atlas_app_support)

add_library(atlas_library_ui STATIC
    src/app/library/FolderWatch.cpp
    src/app/library/FolderWatch.h
    src/app/library/LibraryController.cpp
    src/app/library/LibraryController.h
)
target_include_directories(atlas_library_ui PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(atlas_library_ui PUBLIC
    atlas_library_ingestion atlas_file_identity atlas_library_scanner
    Qt6::Core Qt6::Concurrent Qt6::Gui
)
atlas_enable_warnings(atlas_library_ui)

add_library(atlas_reader_ui STATIC
    src/app/document/DocumentCapabilityCheck.cpp
    src/app/annotations/AnnotationAppearance.cpp
    src/app/annotations/AnnotationAppearance.h
    src/app/annotations/AnnotationSample.cpp
    src/app/annotations/AnnotationSample.h
    src/app/annotations/WindowColors.cpp
    src/app/annotations/WindowColors.h
    src/app/annotations/AnnotationDocument.cpp
    src/app/annotations/AnnotationDocument.h
    src/app/annotations/AnnotationPainter.cpp
    src/app/annotations/AnnotationPainter.h
    src/app/annotations/AnnotationService.cpp
    src/app/annotations/AnnotationService.h
    src/app/annotations/CommentExport.cpp
    src/app/annotations/CommentExport.h
    src/app/annotations/CommentImport.cpp
    src/app/annotations/CommentImport.h
    src/app/annotations/CommentInterchange.cpp
    src/app/annotations/CommentInterchange.h
    src/app/annotations/CommentSummary.cpp
    src/app/annotations/CommentSummary.h
    src/app/annotations/CommentsModel.cpp
    src/app/annotations/CommentsModel.h
    src/app/storage/ExportFile.cpp
    src/app/storage/ReplaceFile.cpp
    src/app/storage/ExportFile.h
    src/app/document/FileRevision.cpp
    src/app/document/FileRevision.h
    src/app/document/QpdfAnnotationReader.cpp
    src/app/document/QpdfAnnotationReader.h
    src/app/document/QpdfAnnotationWriter.cpp
    src/app/document/QpdfAnnotationWriter.h
    src/app/document/QpdfJson.cpp
    src/app/document/FontLetters.cpp
    src/app/document/LetterMap.cpp
    src/app/document/ReadingCopy.cpp
    src/app/document/VowelPlaces.cpp
    src/app/document/PdfFileId.cpp
    src/app/document/QpdfJson.h
    src/app/document/FontLetters.h
    src/app/document/LetterMap.h
    src/app/document/ReadingCopy.h
    src/app/document/QpdfOutlineWriter.cpp
    src/app/document/DocumentCapabilityCheck.h
    src/app/reader/ReaderController.cpp
    src/app/reader/ReaderController.h
    src/app/reader/PdfRenderWorker.cpp
    src/app/platform/FreeMemory.cpp
    src/app/reader/PageThumbnailProvider.cpp
    src/app/reader/DocumentTextWorker.cpp
    src/app/reader/DocumentTextWorker.h
    src/app/reader/OutlineObjects.cpp
    src/app/reader/PdfLinks.cpp
    src/app/reader/BooksSearch.cpp
    src/app/reader/BooksSearch.h
    src/app/reader/OutlineObjects.h
    src/app/reader/PdfLinks.h
    src/app/reader/NoteSearch.cpp
    src/app/reader/NoteSearch.h
    src/app/reader/SearchSnippet.cpp
    src/app/reader/SearchSnippet.h
    src/app/reader/ReaderViewportInk.cpp
    src/app/reader/ReaderViewportText.cpp
    src/app/reader/PageThumbnailProvider.h
    src/app/reader/PdfRenderWorker.h
    src/app/reader/ReaderViewport.cpp
    src/app/reader/ReaderViewport.h
)
target_include_directories(atlas_reader_ui PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(atlas_reader_ui PUBLIC atlas_document_policy atlas_app_support
    atlas_reader_session atlas_reader_viewport atlas_library_document_inspector atlas_bookmark_overlay
    atlas_bookmark_store atlas_annotation_store atlas_library_index atlas_file_identity Qt6::Core Qt6::Concurrent Qt6::Gui Qt6::Quick Qt6::Pdf
    PRIVATE Qt6::Svg
)
atlas_enable_warnings(atlas_reader_ui)

# N5.3: Bookmarks panel model and its storage worker (Qt Core only).
add_library(atlas_bookmark_ui STATIC
    src/app/bookmarks/BookmarkExchange.cpp
    src/app/bookmarks/BookmarkExchange.h
    src/app/bookmarks/BookmarkModel.cpp
    src/app/bookmarks/BookmarkModel.h
    src/app/bookmarks/BookmarkService.cpp
    src/app/bookmarks/BookmarkService.h
    src/app/bookmarks/OutlineSafeSave.cpp
    src/app/bookmarks/OutlineSafeSave.h
    src/app/history/DocumentHistory.cpp
    src/app/history/DocumentHistory.h
)
target_include_directories(atlas_bookmark_ui PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(atlas_bookmark_ui PUBLIC atlas_bookmark_store atlas_library_index atlas_file_identity atlas_reader_ui Qt6::Core Qt6::Pdf)
atlas_enable_warnings(atlas_bookmark_ui)

set(ATLAS_READER_PLATFORM_SOURCES)
if(WIN32)
    set(ATLAS_WINDOWS_ASSETS "${CMAKE_CURRENT_SOURCE_DIR}/assets/windows")
    configure_file(assets/windows/atlas_reader.rc.in "${CMAKE_CURRENT_BINARY_DIR}/atlas_reader.rc" @ONLY)
    # The manifest lets Windows open paths over 260 characters.
    list(APPEND ATLAS_READER_PLATFORM_SOURCES "${CMAKE_CURRENT_BINARY_DIR}/atlas_reader.rc"
        assets/windows/atlas_reader.manifest)
endif()

qt_add_executable(atlas_reader
    src/app/main.cpp
    ${ATLAS_READER_PLATFORM_SOURCES}
)
if(WIN32)
    set_target_properties(atlas_reader PROPERTIES WIN32_EXECUTABLE TRUE)
endif()

set(ATLAS_QML_FILES
    qml/Main.qml qml/Theme.qml qml/I18n.qml qml/AppState.qml
    qml/AtlasButton.qml qml/AtlasIconButton.qml qml/AtlasTextField.qml qml/AtlasSearchField.qml qml/SidebarItem.qml
    qml/TitleBar.qml qml/LibraryView.qml qml/ReaderView.qml qml/ReaderTab.qml
    qml/RibbonButton.qml qml/RibbonBar.qml qml/DocumentTabBar.qml qml/Backstage.qml
    qml/SkinsPanel.qml qml/PreferencesWindow.qml qml/DialogWindow.qml qml/MessageWindow.qml qml/FieldGroup.qml qml/ReviewDialog.qml qml/AboutDialog.qml qml/PagesPanel.qml qml/PanelTitle.qml qml/PanelNotice.qml qml/PageBanner.qml qml/BookmarksPanel.qml qml/SignaturesPanel.qml qml/CommandCenter.qml qml/AutoBookmarksDialog.qml qml/SaveBookmarksDialog.qml qml/ExportBookmarksDialog.qml qml/ImportBookmarksDialog.qml qml/AtlasCheckBox.qml qml/AtlasRadioButton.qml qml/AtlasMenu.qml qml/AtlasMenuItem.qml
    qml/AtlasMenuRow.qml qml/Later.qml qml/AtlasMenuSeparator.qml qml/AtlasTextMenu.qml qml/AtlasToolButton.qml qml/AtlasSpinner.qml qml/AtlasProgressBar.qml qml/DifferentBookDialog.qml qml/RemoveFromLibraryDialog.qml qml/ReadingRuler.qml qml/WritingField.qml qml/ZoomBox.qml qml/SummaryDialog.qml qml/HelpCard.qml qml/TipSurface.qml qml/SharedTip.qml qml/AtlasToolTip.qml qml/AtlasScrollBar.qml qml/AtlasScrollView.qml qml/MenuCaret.qml qml/PanelsMenu.qml qml/StatusBarMenu.qml qml/Notices.qml qml/PanelSplitter.qml qml/PagePinch.qml qml/HoldTap.qml qml/ShortcutsDialog.qml qml/PageBox.qml qml/BookmarkPropertiesDialog.qml qml/CommentPropertiesDialog.qml qml/CommentTools.qml qml/NameDialog.qml qml/ColorSwatches.qml qml/OptionButton.qml qml/AtlasComboBox.qml qml/NoteCard.qml qml/AnnotationOverlay.qml qml/CommentsPanel.qml qml/FormatPanel.qml qml/DocumentComments.qml qml/FindBar.qml qml/SearchPanel.qml qml/ReaderDialogs.qml qml/RibbonSmallButton.qml qml/RibbonStrip.qml qml/BookSearch.qml qml/ColorPipette.qml
    qml/DefaultReaderCard.qml qml/WelcomeDialog.qml qml/UpdateDialog.qml qml/UpdateChoices.qml
)
# A QML file left out of the list builds, and then the app does not start.
file(GLOB ATLAS_QML_ON_DISK RELATIVE ${CMAKE_CURRENT_SOURCE_DIR} CONFIGURE_DEPENDS qml/*.qml)
list(REMOVE_ITEM ATLAS_QML_ON_DISK ${ATLAS_QML_FILES})
if(ATLAS_QML_ON_DISK)
    message(FATAL_ERROR "Add to ATLAS_QML_FILES: ${ATLAS_QML_ON_DISK}")
endif()
# Place every QML file at the module root so the module's qmldir (and its
# singletons) is the implicit import of each file.
foreach(qml_file IN LISTS ATLAS_QML_FILES)
    get_filename_component(qml_name ${qml_file} NAME)
    set_source_files_properties(${qml_file} PROPERTIES QT_RESOURCE_ALIAS ${qml_name})
endforeach()
set_source_files_properties(qml/i18n/Strings.js PROPERTIES QT_RESOURCE_ALIAS i18n/Strings.js)
set_source_files_properties(qml/Theme.qml qml/I18n.qml qml/AppState.qml qml/CommentTools.qml
    PROPERTIES QT_QML_SINGLETON_TYPE TRUE)
file(GLOB ATLAS_ICON_FILES RELATIVE ${CMAKE_CURRENT_SOURCE_DIR} CONFIGURE_DEPENDS assets/icons/*.svg)

qt_add_qml_module(atlas_reader
    URI AtlasReader
    VERSION 1.0
    QML_FILES
        ${ATLAS_QML_FILES}
        qml/i18n/Strings.js
    RESOURCES
        ${ATLAS_ICON_FILES}
        assets/fonts/AtlasSansArabic-Regular.ttf
        assets/fonts/AtlasSansArabic-SemiBold.ttf
        assets/branding/atlas-reader-icon.png
        assets/branding/atlas-reader-icon-18.svg
)

target_compile_definitions(atlas_reader PRIVATE ATLAS_VERSION_STRING="${ATLAS_VERSION_STRING}")
target_link_libraries(atlas_reader
    PRIVATE atlas_core atlas_app_support atlas_library_ui atlas_reader_ui atlas_bookmark_ui
    Qt6::Core Qt6::Gui Qt6::Network Qt6::Quick Qt6::Qml Qt6::QuickControls2 Qt6::Svg
)
atlas_enable_warnings(atlas_reader)
if(MSVC)
    # Qt 6.10.3's generated QML cache code reaches constexpr branches that
    # MSVC reports as C4702 inside Qt headers. Keep /WX for Atlas code while
    # suppressing this upstream/generated warning on the QML executable only.
    target_compile_options(atlas_reader PRIVATE /wd4702)
endif()

add_executable(atlas_n5_bookmark_benchmark tools/bench/n5_bookmark_benchmark.cpp)
target_link_libraries(atlas_n5_bookmark_benchmark PRIVATE atlas_bookmark_store atlas_library_index)
atlas_enable_warnings(atlas_n5_bookmark_benchmark)

add_executable(atlas_n3_library_benchmark tools/bench/n3_library_benchmark.cpp)
target_link_libraries(atlas_n3_library_benchmark PRIVATE atlas_library_scanner atlas_library_index)
atlas_enable_warnings(atlas_n3_library_benchmark)

if(WIN32)
    add_custom_command(
        TARGET atlas_reader
        POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
                ${CMAKE_SOURCE_DIR}/qt.conf
                $<TARGET_FILE_DIR:atlas_reader>/qt.conf
        VERBATIM
    )
endif()

add_executable(atlas_qt_pdf_probe tools/pdf/qt_pdf_probe.cpp)
target_compile_definitions(atlas_qt_pdf_probe PRIVATE ATLAS_VERSION_STRING="${ATLAS_VERSION_STRING}")
target_link_libraries(atlas_qt_pdf_probe PRIVATE Qt6::Core Qt6::Gui Qt6::Pdf)
atlas_enable_warnings(atlas_qt_pdf_probe)

add_executable(atlas_qt_pdf_search_probe tools/pdf/qt_pdf_search_probe.cpp)
target_compile_definitions(atlas_qt_pdf_search_probe PRIVATE ATLAS_VERSION_STRING="${ATLAS_VERSION_STRING}")
target_link_libraries(atlas_qt_pdf_search_probe PRIVATE Qt6::Core Qt6::Pdf)
atlas_enable_warnings(atlas_qt_pdf_search_probe)

add_executable(atlas_qt_pdf_security_probe tools/pdf/qt_pdf_security_probe.cpp)
target_compile_definitions(atlas_qt_pdf_security_probe PRIVATE ATLAS_VERSION_STRING="${ATLAS_VERSION_STRING}")
target_link_libraries(atlas_qt_pdf_security_probe PRIVATE Qt6::Core Qt6::Pdf)
atlas_enable_warnings(atlas_qt_pdf_security_probe)

if(ATLAS_ENABLE_PDFIUM_PROBE)
    add_executable(atlas_pdfium_probe tools/pdf/pdfium_probe.cpp)
    target_compile_definitions(atlas_pdfium_probe PRIVATE
        ATLAS_VERSION_STRING="${ATLAS_VERSION_STRING}"
        ATLAS_PDFIUM_PIN="chromium/8066"
        ATLAS_PDFIUM_VERSION="156.0.8066.0"
    )
    target_link_libraries(atlas_pdfium_probe PRIVATE Qt6::Core pdfium)
    atlas_enable_warnings(atlas_pdfium_probe)

    add_executable(atlas_pdfium_search_probe tools/pdf/pdfium_search_probe.cpp)
    target_compile_definitions(atlas_pdfium_search_probe PRIVATE
        ATLAS_VERSION_STRING="${ATLAS_VERSION_STRING}"
        ATLAS_PDFIUM_PIN="chromium/8066"
        ATLAS_PDFIUM_VERSION="156.0.8066.0"
    )
    target_link_libraries(atlas_pdfium_search_probe PRIVATE Qt6::Core pdfium)
    atlas_enable_warnings(atlas_pdfium_search_probe)

    add_executable(atlas_pdfium_security_probe tools/pdf/pdfium_security_probe.cpp)
    target_compile_definitions(atlas_pdfium_security_probe PRIVATE
        ATLAS_VERSION_STRING="${ATLAS_VERSION_STRING}"
        ATLAS_PDFIUM_PIN="chromium/8066"
        ATLAS_PDFIUM_VERSION="156.0.8066.0"
    )
    target_link_libraries(atlas_pdfium_security_probe PRIVATE Qt6::Core pdfium)
    atlas_enable_warnings(atlas_pdfium_security_probe)

    if(WIN32)
        # All three probes write the same runtime DLL beside their executables.
        # Serialize their post-link deployment so parallel MSBuild jobs cannot
        # race while vcpkg and the explicit copy update pdfium.dll.
        add_dependencies(atlas_pdfium_search_probe atlas_pdfium_probe)
        add_dependencies(atlas_pdfium_security_probe atlas_pdfium_search_probe)

        add_custom_command(
            TARGET atlas_pdfium_probe
            POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                    $<TARGET_FILE:pdfium>
                    $<TARGET_FILE_DIR:atlas_pdfium_probe>
            VERBATIM
        )
        add_custom_command(
            TARGET atlas_pdfium_search_probe
            POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                    $<TARGET_FILE:pdfium>
                    $<TARGET_FILE_DIR:atlas_pdfium_search_probe>
            VERBATIM
        )
        add_custom_command(
            TARGET atlas_pdfium_security_probe
            POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                    $<TARGET_FILE:pdfium>
                    $<TARGET_FILE_DIR:atlas_pdfium_security_probe>
            VERBATIM
        )
    endif()
endif()

enable_testing()

add_executable(atlas_core_smoke tests/core_smoke.cpp)
target_link_libraries(atlas_core_smoke PRIVATE atlas_core)
atlas_enable_warnings(atlas_core_smoke)
add_test(NAME atlas_core_smoke COMMAND atlas_core_smoke)

# The real app opens each of these screens and closes again. Any interface error fails the test.
foreach(screen IN ITEMS library library-search:a reader menu:page bookmarks-menu comments-menu comments-textbox
        comments-widths comments-review comments-filter comments-summary comments-format search:a find:page preferences
        backstage pages signatures bookmarks-export bookmarks-properties bookmarks-select:2 autobookmarks)
    string(MAKE_C_IDENTIFIER ${screen} screen_name)
    set(screen_arguments --language en --quit-after-ms 5000
        --profile-directory ${CMAKE_CURRENT_BINARY_DIR}/app-start/${screen_name})
    if(NOT screen STREQUAL "reader")
        list(APPEND screen_arguments --show ${screen})
    endif()
    if(screen MATCHES "comments")
        list(APPEND screen_arguments ${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/pdf/generated/A020_annotations.pdf)
    elseif(NOT screen MATCHES "^library")
        list(APPEND screen_arguments ${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/pdf/generated/A003_outlines_links.pdf)
    endif()
    add_test(NAME atlas_app_opens_${screen_name} COMMAND atlas_reader ${screen_arguments})
    set_tests_properties(atlas_app_opens_${screen_name} PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_FORCE_STDERR_LOGGING=1"
        FAIL_REGULAR_EXPRESSION "qrc:/qt/qml/AtlasReader" TIMEOUT 60)
endforeach()

# The whole program driven by its own screens (tests/app/AppDriver.h): main.cpp and the
# same QML, without the compiled cache, which would only make the build longer.
qt_add_executable(atlas_whole_app_tests tests/app/whole_app_tests.cpp tests/app/AppDriver.h)
qt_add_qml_module(atlas_whole_app_tests
    URI AtlasReader
    VERSION 1.0
    NO_CACHEGEN NO_LINT NO_GENERATE_QMLTYPES NO_PLUGIN
    OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/whole-app/AtlasReader
    QML_FILES ${ATLAS_QML_FILES} qml/i18n/Strings.js
    RESOURCES ${ATLAS_ICON_FILES} assets/fonts/AtlasSansArabic-Regular.ttf assets/fonts/AtlasSansArabic-SemiBold.ttf
        assets/branding/atlas-reader-icon.png assets/branding/atlas-reader-icon-18.svg
)
target_compile_definitions(atlas_whole_app_tests PRIVATE ATLAS_VERSION_STRING="${ATLAS_VERSION_STRING}"
    ATLAS_FIXTURE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/pdf/generated")
target_link_libraries(atlas_whole_app_tests PRIVATE atlas_core atlas_app_support atlas_library_ui atlas_reader_ui atlas_bookmark_ui
    Qt6::Core Qt6::Gui Qt6::Network Qt6::Quick Qt6::Qml Qt6::QuickControls2 Qt6::Svg Qt6::Test)
atlas_enable_warnings(atlas_whole_app_tests)
foreach(scenario IN ITEMS study closing leaving tabs keys tool-keys finding preferences menus file-page
        drop bookmarks comment-list library save-as outside
        drawing editing exchange reverting ribbon words searching headings looks all-menus odd-books
        impatient file-names two-books contrast tabbing keys-under-window monkey)
    string(MAKE_C_IDENTIFIER ${scenario} scenario_name)
    add_test(NAME atlas_whole_app_${scenario_name} COMMAND atlas_whole_app_tests ${scenario})
    set_tests_properties(atlas_whole_app_${scenario_name} PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_FORCE_STDERR_LOGGING=1" TIMEOUT 420)
endforeach()

add_executable(atlas_reader_session_tests tests/reader/reader_session_model_tests.cpp)
target_link_libraries(atlas_reader_session_tests PRIVATE atlas_reader_session)
atlas_enable_warnings(atlas_reader_session_tests)
add_test(NAME atlas_reader_session COMMAND atlas_reader_session_tests)

add_executable(atlas_reader_viewport_tests tests/reader/viewport_tests.cpp)
target_link_libraries(atlas_reader_viewport_tests PRIVATE atlas_reader_viewport)
atlas_enable_warnings(atlas_reader_viewport_tests)
add_test(NAME atlas_reader_viewport COMMAND atlas_reader_viewport_tests)

add_executable(atlas_reader_viewport_render_tests tests/reader/reader_viewport_render_tests.cpp)
target_link_libraries(atlas_reader_viewport_render_tests PRIVATE atlas_reader_ui Qt6::Gui Qt6::Quick)
atlas_enable_warnings(atlas_reader_viewport_render_tests)
add_test(NAME atlas_reader_viewport_render COMMAND atlas_reader_viewport_render_tests)
add_test(NAME atlas_reader_viewport_render_125 COMMAND atlas_reader_viewport_render_tests)
set_tests_properties(atlas_reader_viewport_render_125 PROPERTIES ENVIRONMENT "QT_SCALE_FACTOR=1.25")

add_executable(atlas_heading_scan_tests tests/reader/heading_scan_tests.cpp)
target_link_libraries(atlas_heading_scan_tests PRIVATE atlas_reader_ui Qt6::Gui)
atlas_enable_warnings(atlas_heading_scan_tests)
add_test(NAME atlas_heading_scan COMMAND atlas_heading_scan_tests)

add_executable(atlas_library_controller_tests tests/index/library_controller_tests.cpp)
target_link_libraries(atlas_library_controller_tests PRIVATE atlas_library_ui)
atlas_enable_warnings(atlas_library_controller_tests)
add_test(NAME atlas_library_controller COMMAND atlas_library_controller_tests)

add_executable(atlas_reader_controller_tests tests/reader/reader_controller_tests.cpp)
target_link_libraries(atlas_reader_controller_tests PRIVATE atlas_reader_ui)
atlas_enable_warnings(atlas_reader_controller_tests)

add_executable(atlas_capability_policy_tests tests/document/capability_policy_tests.cpp)
target_link_libraries(atlas_capability_policy_tests PRIVATE atlas_document_policy)
atlas_enable_warnings(atlas_capability_policy_tests)
add_test(NAME atlas_capability_policy COMMAND atlas_capability_policy_tests)

add_executable(atlas_annotation_core_tests tests/annotations/annotation_core_tests.cpp)
target_link_libraries(atlas_annotation_core_tests PRIVATE atlas_annotation_core)
atlas_enable_warnings(atlas_annotation_core_tests)
add_test(NAME atlas_annotation_core COMMAND atlas_annotation_core_tests)

add_executable(atlas_shape_fit_tests tests/annotations/shape_fit_tests.cpp)
target_link_libraries(atlas_shape_fit_tests PRIVATE atlas_annotation_core)
atlas_enable_warnings(atlas_shape_fit_tests)
add_test(NAME atlas_shape_fit COMMAND atlas_shape_fit_tests)

add_executable(atlas_annotation_store_tests tests/annotations/annotation_store_tests.cpp)
target_link_libraries(atlas_annotation_store_tests PRIVATE atlas_annotation_store atlas_library_index)
atlas_enable_warnings(atlas_annotation_store_tests)
add_test(NAME atlas_annotation_store COMMAND atlas_annotation_store_tests)

add_executable(atlas_annotation_reconcile_tests tests/annotations/annotation_reconcile_tests.cpp)
target_link_libraries(atlas_annotation_reconcile_tests PRIVATE atlas_annotation_core)
atlas_enable_warnings(atlas_annotation_reconcile_tests)
add_test(NAME atlas_annotation_reconcile COMMAND atlas_annotation_reconcile_tests)

add_executable(atlas_bookmark_overlay_tests tests/bookmarks/bookmark_overlay_tests.cpp)
target_link_libraries(atlas_bookmark_overlay_tests PRIVATE atlas_bookmark_overlay)
atlas_enable_warnings(atlas_bookmark_overlay_tests)
add_test(NAME atlas_bookmark_overlay COMMAND atlas_bookmark_overlay_tests)

add_executable(atlas_bookmark_store_tests tests/bookmarks/bookmark_overlay_store_tests.cpp)
target_link_libraries(atlas_bookmark_store_tests PRIVATE atlas_bookmark_store atlas_library_index)
atlas_enable_warnings(atlas_bookmark_store_tests)
add_test(NAME atlas_bookmark_store COMMAND atlas_bookmark_store_tests)

add_executable(atlas_bookmark_editor_tests tests/bookmarks/bookmark_editor_tests.cpp)
target_link_libraries(atlas_bookmark_editor_tests PRIVATE atlas_bookmark_store atlas_library_index)
atlas_enable_warnings(atlas_bookmark_editor_tests)
add_test(NAME atlas_bookmark_editor COMMAND atlas_bookmark_editor_tests)

add_executable(atlas_heading_detector_tests tests/bookmarks/heading_detector_tests.cpp)
target_link_libraries(atlas_heading_detector_tests PRIVATE atlas_bookmark_overlay)
atlas_enable_warnings(atlas_heading_detector_tests)
add_test(NAME atlas_heading_detector COMMAND atlas_heading_detector_tests)

add_executable(atlas_outline_save_plan_tests tests/bookmarks/outline_save_plan_tests.cpp)
target_link_libraries(atlas_outline_save_plan_tests PRIVATE atlas_bookmark_overlay)
atlas_enable_warnings(atlas_outline_save_plan_tests)
add_test(NAME atlas_outline_save_plan COMMAND atlas_outline_save_plan_tests)

add_executable(atlas_reconcile_tests tests/bookmarks/reconcile_tests.cpp)
target_link_libraries(atlas_reconcile_tests PRIVATE atlas_bookmark_overlay)
atlas_enable_warnings(atlas_reconcile_tests)
add_test(NAME atlas_reconcile COMMAND atlas_reconcile_tests)

add_executable(atlas_pdf_links_tests tests/reader/pdf_links_tests.cpp)
target_link_libraries(atlas_pdf_links_tests PRIVATE atlas_reader_ui)
atlas_enable_warnings(atlas_pdf_links_tests)
add_test(NAME atlas_pdf_links COMMAND atlas_pdf_links_tests)

add_executable(atlas_bookmark_exchange_tests tests/bookmarks/bookmark_exchange_tests.cpp)
target_link_libraries(atlas_bookmark_exchange_tests PRIVATE atlas_bookmark_ui)
target_compile_definitions(atlas_bookmark_exchange_tests PRIVATE
    ATLAS_BOOKMARK_FIXTURE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/bookmarks")
atlas_enable_warnings(atlas_bookmark_exchange_tests)
add_test(NAME atlas_bookmark_exchange COMMAND atlas_bookmark_exchange_tests)

add_executable(atlas_bookmark_model_tests tests/bookmarks/bookmark_model_tests.cpp)
target_link_libraries(atlas_bookmark_model_tests PRIVATE atlas_bookmark_ui)
atlas_enable_warnings(atlas_bookmark_model_tests)
add_test(NAME atlas_bookmark_model COMMAND atlas_bookmark_model_tests)

add_executable(atlas_outline_safe_save_tests tests/bookmarks/outline_safe_save_tests.cpp
    $<$<BOOL:${WIN32}>:${CMAKE_CURRENT_SOURCE_DIR}/assets/windows/atlas_reader.manifest>)
target_link_libraries(atlas_outline_safe_save_tests PRIVATE atlas_bookmark_ui)
target_compile_definitions(atlas_outline_safe_save_tests PRIVATE
    ATLAS_FIXTURE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/pdf/generated")
atlas_enable_warnings(atlas_outline_safe_save_tests)
add_test(NAME atlas_outline_safe_save COMMAND atlas_outline_safe_save_tests)

add_executable(atlas_book_identity_tests tests/bookmarks/book_identity_tests.cpp)
target_link_libraries(atlas_book_identity_tests PRIVATE atlas_bookmark_ui atlas_library_ingestion)
target_compile_definitions(atlas_book_identity_tests PRIVATE
    ATLAS_FIXTURE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/pdf/generated")
atlas_enable_warnings(atlas_book_identity_tests)
add_test(NAME atlas_book_identity COMMAND atlas_book_identity_tests)

add_executable(atlas_qpdf_inspector_tests tests/document/qpdf_inspector_tests.cpp)
target_link_libraries(atlas_qpdf_inspector_tests PRIVATE atlas_reader_ui)
target_compile_definitions(atlas_qpdf_inspector_tests PRIVATE
    ATLAS_FIXTURE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/pdf/generated")
atlas_enable_warnings(atlas_qpdf_inspector_tests)
add_test(NAME atlas_qpdf_inspector COMMAND atlas_qpdf_inspector_tests)

add_executable(atlas_qpdf_outline_writer_tests tests/document/qpdf_outline_writer_tests.cpp)
target_link_libraries(atlas_qpdf_outline_writer_tests PRIVATE atlas_reader_ui)
target_compile_definitions(atlas_qpdf_outline_writer_tests PRIVATE
    ATLAS_FIXTURE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/pdf/generated")
atlas_enable_warnings(atlas_qpdf_outline_writer_tests)
add_test(NAME atlas_qpdf_outline_writer COMMAND atlas_qpdf_outline_writer_tests)

add_executable(atlas_qpdf_annotation_reader_tests tests/document/qpdf_annotation_reader_tests.cpp)
target_link_libraries(atlas_qpdf_annotation_reader_tests PRIVATE atlas_reader_ui)
target_compile_definitions(atlas_qpdf_annotation_reader_tests PRIVATE
    ATLAS_FIXTURE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/pdf/generated")
atlas_enable_warnings(atlas_qpdf_annotation_reader_tests)
add_test(NAME atlas_qpdf_annotation_reader COMMAND atlas_qpdf_annotation_reader_tests)

add_executable(atlas_annotation_save_tests tests/document/annotation_save_tests.cpp)
target_link_libraries(atlas_annotation_save_tests PRIVATE atlas_bookmark_ui)
target_include_directories(atlas_annotation_save_tests PRIVATE tests/annotations)
target_compile_definitions(atlas_annotation_save_tests PRIVATE
    ATLAS_FIXTURE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/pdf/generated")
atlas_enable_warnings(atlas_annotation_save_tests)
add_test(NAME atlas_annotation_save COMMAND atlas_annotation_save_tests)

add_executable(atlas_annotation_document_tests tests/annotations/annotation_document_tests.cpp)
target_link_libraries(atlas_annotation_document_tests PRIVATE atlas_reader_ui unofficial::sqlite3::sqlite3)
target_compile_definitions(atlas_annotation_document_tests PRIVATE
    ATLAS_FIXTURE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/pdf/generated")
atlas_enable_warnings(atlas_annotation_document_tests)
add_test(NAME atlas_annotation_document COMMAND atlas_annotation_document_tests)

add_executable(atlas_comments_model_tests tests/annotations/comments_model_tests.cpp)
target_link_libraries(atlas_comments_model_tests PRIVATE atlas_bookmark_ui)
target_compile_definitions(atlas_comments_model_tests PRIVATE
    ATLAS_FIXTURE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/pdf/generated")
atlas_enable_warnings(atlas_comments_model_tests)
add_test(NAME atlas_comments_model COMMAND atlas_comments_model_tests)

add_executable(atlas_annotation_tools_tests tests/annotations/annotation_tools_tests.cpp)
target_link_libraries(atlas_annotation_tools_tests PRIVATE atlas_reader_ui Qt6::Gui Qt6::Quick)
target_compile_definitions(atlas_annotation_tools_tests PRIVATE
    ATLAS_FIXTURE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/pdf/generated")
atlas_enable_warnings(atlas_annotation_tools_tests)
add_test(NAME atlas_annotation_tools COMMAND atlas_annotation_tools_tests)
add_executable(atlas_text_selection_tests tests/reader/text_selection_tests.cpp)
target_link_libraries(atlas_text_selection_tests PRIVATE atlas_reader_ui Qt6::Gui Qt6::Pdf Qt6::Quick)
target_compile_definitions(atlas_text_selection_tests PRIVATE
    ATLAS_FIXTURE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/pdf/generated")
atlas_enable_warnings(atlas_text_selection_tests)
add_test(NAME atlas_text_selection COMMAND atlas_text_selection_tests)
add_executable(atlas_joined_letters_tests tests/reader/joined_letters_tests.cpp)
target_link_libraries(atlas_joined_letters_tests PRIVATE atlas_reader_ui Qt6::Gui)
atlas_enable_warnings(atlas_joined_letters_tests)
add_test(NAME atlas_joined_letters COMMAND atlas_joined_letters_tests)
add_executable(atlas_page_moves_tests tests/reader/page_moves_tests.cpp)
target_link_libraries(atlas_page_moves_tests PRIVATE atlas_reader_ui Qt6::Gui Qt6::Quick)
target_compile_definitions(atlas_page_moves_tests PRIVATE
    ATLAS_FIXTURE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/pdf/generated")
atlas_enable_warnings(atlas_page_moves_tests)
add_test(NAME atlas_page_moves COMMAND atlas_page_moves_tests)
add_executable(atlas_books_search_tests tests/reader/books_search_tests.cpp)
target_link_libraries(atlas_books_search_tests PRIVATE atlas_reader_ui Qt6::Gui Qt6::Quick)
target_compile_definitions(atlas_books_search_tests PRIVATE
    ATLAS_FIXTURE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/pdf/generated")
atlas_enable_warnings(atlas_books_search_tests)
add_test(NAME atlas_books_search COMMAND atlas_books_search_tests)

add_executable(atlas_save_in_app_tests tests/annotations/save_in_app_tests.cpp)
target_link_libraries(atlas_save_in_app_tests PRIVATE atlas_bookmark_ui Qt6::Gui Qt6::Quick)
atlas_enable_warnings(atlas_save_in_app_tests)
add_test(NAME atlas_save_in_app COMMAND atlas_save_in_app_tests)

add_executable(atlas_killed_app_tests tests/annotations/killed_app_tests.cpp)
target_link_libraries(atlas_killed_app_tests PRIVATE atlas_bookmark_ui Qt6::Gui Qt6::Quick)
target_compile_definitions(atlas_killed_app_tests PRIVATE
    ATLAS_FIXTURE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/pdf/generated")
atlas_enable_warnings(atlas_killed_app_tests)
add_test(NAME atlas_killed_app COMMAND atlas_killed_app_tests)

add_executable(atlas_big_book_tests tests/reader/big_book_tests.cpp)
target_link_libraries(atlas_big_book_tests PRIVATE atlas_bookmark_ui Qt6::Gui Qt6::Quick)
atlas_enable_warnings(atlas_big_book_tests)
add_test(NAME atlas_big_book COMMAND atlas_big_book_tests)
add_test(NAME atlas_busy_computer COMMAND atlas_big_book_tests --busy)
set_tests_properties(atlas_busy_computer PROPERTIES RUN_SERIAL TRUE)

add_executable(atlas_long_run_tests tests/reader/long_run_tests.cpp)
target_compile_definitions(atlas_long_run_tests PRIVATE ATLAS_FIXTURE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/pdf/generated")
target_link_libraries(atlas_long_run_tests PRIVATE atlas_bookmark_ui Qt6::Gui Qt6::Quick)
atlas_enable_warnings(atlas_long_run_tests)
add_test(NAME atlas_long_run COMMAND atlas_long_run_tests)

add_executable(atlas_damaged_files_tests tests/reader/damaged_files_tests.cpp)
target_link_libraries(atlas_damaged_files_tests PRIVATE atlas_bookmark_ui Qt6::Gui Qt6::Quick)
target_compile_definitions(atlas_damaged_files_tests PRIVATE
    ATLAS_FIXTURE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/pdf/generated")
atlas_enable_warnings(atlas_damaged_files_tests)
add_test(NAME atlas_damaged_files COMMAND atlas_damaged_files_tests)

add_executable(atlas_annotation_paint_tests tests/annotations/annotation_paint_tests.cpp)
target_link_libraries(atlas_annotation_paint_tests PRIVATE atlas_reader_ui)
target_compile_definitions(atlas_annotation_paint_tests PRIVATE
    ATLAS_FIXTURE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/pdf/generated")
atlas_enable_warnings(atlas_annotation_paint_tests)
add_test(NAME atlas_annotation_paint COMMAND atlas_annotation_paint_tests)

add_executable(atlas_app_preferences_tests tests/app/app_preferences_tests.cpp)
target_link_libraries(atlas_app_preferences_tests PRIVATE atlas_app_support)
atlas_enable_warnings(atlas_app_preferences_tests)
add_test(NAME atlas_app_preferences COMMAND atlas_app_preferences_tests)
set_tests_properties(atlas_app_preferences PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

add_executable(atlas_update_feed_tests tests/app/update_feed_tests.cpp)
target_link_libraries(atlas_update_feed_tests PRIVATE atlas_app_support)
atlas_enable_warnings(atlas_update_feed_tests)
add_test(NAME atlas_update_feed COMMAND atlas_update_feed_tests)

add_executable(atlas_single_instance_tests tests/app/single_instance_tests.cpp)
target_link_libraries(atlas_single_instance_tests PRIVATE atlas_app_support)
atlas_enable_warnings(atlas_single_instance_tests)
add_test(NAME atlas_single_instance COMMAND atlas_single_instance_tests)
set_tests_properties(atlas_single_instance PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

add_executable(atlas_search_snippet_tests tests/reader/search_snippet_tests.cpp)
target_link_libraries(atlas_search_snippet_tests PRIVATE atlas_reader_ui)
atlas_enable_warnings(atlas_search_snippet_tests)
add_test(NAME atlas_search_snippet COMMAND atlas_search_snippet_tests)

if(WIN32)
    # Real windows, never shown.
    add_executable(atlas_window_frame_tests tests/app/window_frame_tests.cpp)
    target_link_libraries(atlas_window_frame_tests PRIVATE atlas_app_support)
    atlas_enable_warnings(atlas_window_frame_tests)
    add_test(NAME atlas_window_frame COMMAND atlas_window_frame_tests)
    add_executable(atlas_shortcut_keys_tests tests/app/shortcut_keys_tests.cpp)
    target_link_libraries(atlas_shortcut_keys_tests PRIVATE atlas_app_support)
    atlas_enable_warnings(atlas_shortcut_keys_tests)
    add_test(NAME atlas_shortcut_keys COMMAND atlas_shortcut_keys_tests)
    set_tests_properties(atlas_window_frame PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=windows")
endif()

add_executable(atlas_button_layout_tests tests/app/button_layout_tests.cpp)
target_link_libraries(atlas_button_layout_tests PRIVATE Qt6::Gui Qt6::Qml Qt6::Quick)
target_compile_definitions(atlas_button_layout_tests PRIVATE ATLAS_QML_DIR="${CMAKE_CURRENT_SOURCE_DIR}/qml")
atlas_enable_warnings(atlas_button_layout_tests)
add_test(NAME atlas_button_layout COMMAND atlas_button_layout_tests)
set_tests_properties(atlas_button_layout PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

add_executable(atlas_button_state_tests tests/app/button_state_tests.cpp)
target_link_libraries(atlas_button_state_tests PRIVATE Qt6::Gui Qt6::Qml Qt6::Quick Qt6::Test)
target_compile_definitions(atlas_button_state_tests PRIVATE ATLAS_QML_DIR="${CMAKE_CURRENT_SOURCE_DIR}/qml")
atlas_enable_warnings(atlas_button_state_tests)
add_test(NAME atlas_button_state COMMAND atlas_button_state_tests)
set_tests_properties(atlas_button_state PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

add_executable(atlas_menu_tests tests/app/menu_tests.cpp)
target_link_libraries(atlas_menu_tests PRIVATE Qt6::Gui Qt6::Qml Qt6::Quick Qt6::Test)
target_compile_definitions(atlas_menu_tests PRIVATE ATLAS_QML_DIR="${CMAKE_CURRENT_SOURCE_DIR}/qml")
atlas_enable_warnings(atlas_menu_tests)
add_test(NAME atlas_menu COMMAND atlas_menu_tests)
set_tests_properties(atlas_menu PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

add_executable(atlas_tree_item_accessible_tests tests/app/tree_item_accessible_tests.cpp)
target_link_libraries(atlas_tree_item_accessible_tests PRIVATE atlas_app_support Qt6::Qml Qt6::Quick)
atlas_enable_warnings(atlas_tree_item_accessible_tests)
add_test(NAME atlas_tree_item_accessible COMMAND atlas_tree_item_accessible_tests)
set_tests_properties(atlas_tree_item_accessible PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

add_executable(atlas_interface_fonts_tests tests/app/interface_fonts_tests.cpp)
target_link_libraries(atlas_interface_fonts_tests PRIVATE atlas_app_support Qt6::Gui)
target_compile_definitions(atlas_interface_fonts_tests PRIVATE ATLAS_FONT_DIRECTORY="${CMAKE_CURRENT_SOURCE_DIR}/assets/fonts")
atlas_enable_warnings(atlas_interface_fonts_tests)
add_test(NAME atlas_interface_fonts COMMAND atlas_interface_fonts_tests)
set_tests_properties(atlas_interface_fonts PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

add_executable(atlas_document_identity_tests tests/index/document_identity_reconciler_tests.cpp)
target_link_libraries(atlas_document_identity_tests PRIVATE atlas_document_identity)
atlas_enable_warnings(atlas_document_identity_tests)
add_test(NAME atlas_document_identity COMMAND atlas_document_identity_tests)

add_executable(atlas_native_file_identity_tests tests/index/native_file_identity_tests.cpp)
target_link_libraries(atlas_native_file_identity_tests PRIVATE atlas_file_identity)
atlas_enable_warnings(atlas_native_file_identity_tests)
add_test(NAME atlas_native_file_identity COMMAND atlas_native_file_identity_tests)

add_executable(atlas_library_index_tests tests/index/library_index_tests.cpp)
target_link_libraries(atlas_library_index_tests PRIVATE atlas_library_index)
atlas_enable_warnings(atlas_library_index_tests)
add_test(NAME atlas_library_index COMMAND atlas_library_index_tests)

add_executable(atlas_library_scanner_tests tests/index/library_scanner_tests.cpp)
target_link_libraries(atlas_library_scanner_tests PRIVATE atlas_library_scanner atlas_library_scan_service)
atlas_enable_warnings(atlas_library_scanner_tests)
add_test(NAME atlas_library_scanner COMMAND atlas_library_scanner_tests)

add_executable(atlas_library_ingestion_tests tests/index/library_ingestion_tests.cpp)
target_link_libraries(atlas_library_ingestion_tests PRIVATE
    atlas_library_ingestion atlas_file_identity atlas_library_scanner
)
atlas_enable_warnings(atlas_library_ingestion_tests)
add_test(NAME atlas_library_ingestion COMMAND atlas_library_ingestion_tests)

add_executable(atlas_library_document_inspector_tests tests/index/library_document_inspector_tests.cpp)
target_link_libraries(atlas_library_document_inspector_tests PRIVATE atlas_library_document_inspector)
atlas_enable_warnings(atlas_library_document_inspector_tests)

set(ATLAS_N2_PDF_FIXTURE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/pdf/generated")

add_test(
    NAME atlas_reader_controller
    COMMAND atlas_reader_controller_tests
        "${ATLAS_N2_PDF_FIXTURE_DIR}/A001_simple_text.pdf"
        "${ATLAS_N2_PDF_FIXTURE_DIR}/A008_password_rc4_40.pdf"
)

add_test(
    NAME atlas_library_document_inspector
    COMMAND atlas_library_document_inspector_tests
        "${ATLAS_N2_PDF_FIXTURE_DIR}/A001_simple_text.pdf"
        "${ATLAS_N2_PDF_FIXTURE_DIR}/A006_unicode_semantics.pdf"
        "${ATLAS_N2_PDF_FIXTURE_DIR}/A007_malformed_truncated.pdf"
        "${ATLAS_N2_PDF_FIXTURE_DIR}/A008_password_rc4_40.pdf"
)

add_test(
    NAME n2_qt_pdf_a001_simple_text
    COMMAND atlas_qt_pdf_probe
        --fixture-id A001
        --expect-pages 1
        --expect-labels 1
        --expect-text-contains "Atlas N2 Fixture A001"
        --expect-outline-count 0
        --expect-link-count 0
        --render-page 0
        --render-width 612
        --render-height 792
        "${ATLAS_N2_PDF_FIXTURE_DIR}/A001_simple_text.pdf"
)

add_test(
    NAME n2_qt_pdf_a002_geometry_labels
    COMMAND atlas_qt_pdf_probe
        --fixture-id A002
        --expect-pages 3
        --expect-labels i,ii,1
        --expect-text-contains "Atlas N2 Fixture A002 page 1"
        --expect-outline-count 0
        --expect-link-count 0
        "${ATLAS_N2_PDF_FIXTURE_DIR}/A002_geometry_labels.pdf"
)

add_test(
    NAME n2_qt_pdf_a003_outlines_links
    COMMAND atlas_qt_pdf_probe
        --fixture-id A003
        --expect-pages 3
        --expect-labels 1,2,3
        --expect-text-contains "Atlas N2 Fixture A003 page 1"
        --expect-outline-count 3
        --expect-outline-titles "Chapter 1|Section 1.1|Chapter 2"
        --expect-outline-depths 0,1,0
        --expect-outline-pages 0,1,2
        --expect-link-count 3
        --expect-internal-link-page 2
        --expect-external-uri "https://example.com/atlas-n2-fixture"
        "${ATLAS_N2_PDF_FIXTURE_DIR}/A003_outlines_links.pdf"
)

add_test(
    NAME n2_qt_pdf_a004_outlines_only
    COMMAND atlas_qt_pdf_probe
        --fixture-id A004
        --expect-pages 3
        --expect-labels 1,2,3
        --expect-text-contains "Atlas N2 Fixture A004 page 1"
        --expect-outline-count 3
        --expect-outline-titles "Chapter 1|Section 1.1|Chapter 2"
        --expect-outline-depths 0,1,0
        --expect-outline-pages 0,1,2
        --expect-link-count 0
        "${ATLAS_N2_PDF_FIXTURE_DIR}/A004_outlines_only.pdf"
)

add_test(
    NAME n2_qt_pdf_a005_links_only
    COMMAND atlas_qt_pdf_probe
        --fixture-id A005
        --expect-pages 3
        --expect-labels 1,2,3
        --expect-text-contains "Atlas N2 Fixture A005 page 1"
        --expect-outline-count 0
        --expect-link-count 3
        --expect-internal-link-page 2
        --expect-external-uri "https://example.com/atlas-n2-fixture"
        "${ATLAS_N2_PDF_FIXTURE_DIR}/A005_links_only.pdf"
)

# A006 is regenerated from checked-in source before CI validation/tests. Its
# Type3 glyphs are synthetic; these tests qualify logical Unicode extraction
# and outline semantics only, never Arabic/Urdu shaping or raster fidelity.
add_test(
    NAME n2_qt_pdf_a006_arabic_outline
    COMMAND atlas_qt_pdf_probe
        --fixture-id A006
        --expect-pages 4
        --expect-labels 1,2,3,4
        --expect-text-contains "مرحبا بالعالم"
        --expect-outline-count 4
        --expect-outline-titles "العربية|مُشَكَّل|Mixed العربية English|اردو"
        --expect-outline-depths 0,1,0,0
        --expect-outline-pages 0,1,2,3
        --expect-link-count 0
        "${ATLAS_N2_PDF_FIXTURE_DIR}/A006_unicode_semantics.pdf"
)

# Both read engines preserve every vocalized code point but reverse the order
# of combining marks within a base-letter cluster. This full raw line has
# SHA-256 376cdb244082d82602d5f60ab1edff730450a55d53b5b9bcb2eaf2755ce76cb0
# and is NFD/canonically equivalent to the source fixture string.
add_test(
    NAME n2_qt_pdf_a006_vocalized_arabic
    COMMAND atlas_qt_pdf_probe
        --fixture-id A006
        --expect-pages 4
        --expect-text-contains "بِسْمِ اللَّهِ الرَّحْمَٰنِ الرَّحِيمِ"
        "${ATLAS_N2_PDF_FIXTURE_DIR}/A006_unicode_semantics.pdf"
)

add_test(
    NAME n2_qt_pdf_a006_urdu
    COMMAND atlas_qt_pdf_probe
        --fixture-id A006
        --expect-pages 4
        --expect-text-contains "یہ اردو متن ہے"
        "${ATLAS_N2_PDF_FIXTURE_DIR}/A006_unicode_semantics.pdf"
)

# Search probes normalize only document-order page/ordinal identity. Qt's
# IndexOnPage and PDFium's character start/count remain engine-native evidence.
add_test(
    NAME n2_qt_pdf_search_a001_english
    COMMAND atlas_qt_pdf_search_probe
        --fixture-id A001
        --query "Atlas N2 Fixture A001"
        --expect-count 1
        --expect-first-page 0
        --expect-first-ordinal 0
        "${ATLAS_N2_PDF_FIXTURE_DIR}/A001_simple_text.pdf"
)

add_test(
    NAME n2_qt_pdf_search_a006_arabic
    COMMAND atlas_qt_pdf_search_probe
        --fixture-id A006
        --query "مرحبا بالعالم"
        --expect-count 2
        --expect-first-page 0
        --expect-first-ordinal 0
        "${ATLAS_N2_PDF_FIXTURE_DIR}/A006_unicode_semantics.pdf"
)

add_test(
    NAME n2_qt_pdf_search_a006_mixed_english
    COMMAND atlas_qt_pdf_search_probe
        --fixture-id A006
        --query "Atlas PDF 123"
        --expect-count 1
        --expect-first-page 2
        --expect-first-ordinal 0
        "${ATLAS_N2_PDF_FIXTURE_DIR}/A006_unicode_semantics.pdf"
)

add_test(
    NAME n2_qt_pdf_search_a006_urdu
    COMMAND atlas_qt_pdf_search_probe
        --fixture-id A006
        --query "یہ اردو متن ہے"
        --expect-count 1
        --expect-first-page 3
        --expect-first-ordinal 0
        "${ATLAS_N2_PDF_FIXTURE_DIR}/A006_unicode_semantics.pdf"
)

add_test(
    NAME n2_qt_pdf_search_a006_vocalized_raw
    COMMAND atlas_qt_pdf_search_probe
        --fixture-id A006
        --query "بِسْمِ اللَّهِ الرَّحْمَٰنِ الرَّحِيمِ"
        --expect-count 1
        --expect-first-page 1
        --expect-first-ordinal 0
        "${ATLAS_N2_PDF_FIXTURE_DIR}/A006_unicode_semantics.pdf"
)

# A007/A008 are deterministic security fixtures regenerated before CI tests.
# Password values are public test data; probes only emit password_supplied.
add_test(
    NAME n2_qt_pdf_security_a007_malformed
    COMMAND atlas_qt_pdf_security_probe
        --fixture-id A007-malformed
        --expect-load-error invalid-file-format
        "${ATLAS_N2_PDF_FIXTURE_DIR}/A007_malformed_truncated.pdf"
)

add_test(
    NAME n2_qt_pdf_security_a008_no_password
    COMMAND atlas_qt_pdf_security_probe
        --fixture-id A008-no-password
        --expect-load-error incorrect-password
        "${ATLAS_N2_PDF_FIXTURE_DIR}/A008_password_rc4_40.pdf"
)

add_test(
    NAME n2_qt_pdf_security_a008_wrong_password
    COMMAND atlas_qt_pdf_security_probe
        --fixture-id A008-wrong-password
        --password atlas-wrong
        --expect-load-error incorrect-password
        "${ATLAS_N2_PDF_FIXTURE_DIR}/A008_password_rc4_40.pdf"
)

add_test(
    NAME n2_qt_pdf_security_a008_correct_password
    COMMAND atlas_qt_pdf_security_probe
        --fixture-id A008-correct-password
        --password atlas-user
        --expect-load-error none
        --expect-pages 1
        --expect-labels 1
        "${ATLAS_N2_PDF_FIXTURE_DIR}/A008_password_rc4_40.pdf"
)

if(ATLAS_ENABLE_PDFIUM_PROBE)
    add_test(
        NAME n2_pdfium_a001_simple_text
        COMMAND atlas_pdfium_probe
            --fixture-id A001
            --expect-pages 1
            --expect-labels 1
            --expect-text-contains "Atlas N2 Fixture A001"
            --expect-outline-count 0
            --expect-link-count 0
            --render-page 0
            --render-width 612
            --render-height 792
            "${ATLAS_N2_PDF_FIXTURE_DIR}/A001_simple_text.pdf"
    )

    add_test(
        NAME n2_pdfium_a002_geometry_labels
        COMMAND atlas_pdfium_probe
            --fixture-id A002
            --expect-pages 3
            --expect-labels i,ii,1
            --expect-text-contains "Atlas N2 Fixture A002 page 1"
            --expect-outline-count 0
            --expect-link-count 0
            "${ATLAS_N2_PDF_FIXTURE_DIR}/A002_geometry_labels.pdf"
    )

    add_test(
        NAME n2_pdfium_a003_outlines_links
        COMMAND atlas_pdfium_probe
            --fixture-id A003
            --expect-pages 3
            --expect-labels 1,2,3
            --expect-text-contains "Atlas N2 Fixture A003 page 1"
            --expect-outline-count 3
            --expect-outline-titles "Chapter 1|Section 1.1|Chapter 2"
            --expect-outline-depths 0,1,0
            --expect-outline-pages 0,1,2
            --expect-link-count 2
            --expect-internal-link-page 2
            --expect-external-uri "https://example.com/atlas-n2-fixture"
            "${ATLAS_N2_PDF_FIXTURE_DIR}/A003_outlines_links.pdf"
    )

    add_test(
        NAME n2_pdfium_a004_outlines_only
        COMMAND atlas_pdfium_probe
            --fixture-id A004
            --expect-pages 3
            --expect-labels 1,2,3
            --expect-text-contains "Atlas N2 Fixture A004 page 1"
            --expect-outline-count 3
            --expect-outline-titles "Chapter 1|Section 1.1|Chapter 2"
            --expect-outline-depths 0,1,0
            --expect-outline-pages 0,1,2
            --expect-link-count 0
            "${ATLAS_N2_PDF_FIXTURE_DIR}/A004_outlines_only.pdf"
    )

    add_test(
        NAME n2_pdfium_a005_links_only
        COMMAND atlas_pdfium_probe
            --fixture-id A005
            --expect-pages 3
            --expect-labels 1,2,3
            --expect-text-contains "Atlas N2 Fixture A005 page 1"
            --expect-outline-count 0
            --expect-link-count 2
            --expect-internal-link-page 2
            --expect-external-uri "https://example.com/atlas-n2-fixture"
            "${ATLAS_N2_PDF_FIXTURE_DIR}/A005_links_only.pdf"
    )

    add_test(
        NAME n2_pdfium_a006_arabic_outline
        COMMAND atlas_pdfium_probe
            --fixture-id A006
            --expect-pages 4
            --expect-labels 1,2,3,4
            --expect-text-contains "مرحبا بالعالم"
            --expect-outline-count 4
            --expect-outline-titles "العربية|مُشَكَّل|Mixed العربية English|اردو"
            --expect-outline-depths 0,1,0,0
            --expect-outline-pages 0,1,2,3
            --expect-link-count 0
            "${ATLAS_N2_PDF_FIXTURE_DIR}/A006_unicode_semantics.pdf"
    )

    add_test(
        NAME n2_pdfium_a006_vocalized_arabic
        COMMAND atlas_pdfium_probe
            --fixture-id A006
            --expect-pages 4
            --expect-text-contains "بِسْمِ اللَّهِ الرَّحْمَٰنِ الرَّحِيمِ"
            "${ATLAS_N2_PDF_FIXTURE_DIR}/A006_unicode_semantics.pdf"
    )

    add_test(
        NAME n2_pdfium_a006_urdu
        COMMAND atlas_pdfium_probe
            --fixture-id A006
            --expect-pages 4
            --expect-text-contains "یہ اردو متن ہے"
            "${ATLAS_N2_PDF_FIXTURE_DIR}/A006_unicode_semantics.pdf"
    )

    add_test(
        NAME n2_pdfium_search_a001_english
        COMMAND atlas_pdfium_search_probe
            --fixture-id A001
            --query "Atlas N2 Fixture A001"
            --expect-count 1
            --expect-first-page 0
            --expect-first-ordinal 0
            "${ATLAS_N2_PDF_FIXTURE_DIR}/A001_simple_text.pdf"
    )

    add_test(
        NAME n2_pdfium_search_a006_arabic
        COMMAND atlas_pdfium_search_probe
            --fixture-id A006
            --query "مرحبا بالعالم"
            --expect-count 2
            --expect-first-page 0
            --expect-first-ordinal 0
            "${ATLAS_N2_PDF_FIXTURE_DIR}/A006_unicode_semantics.pdf"
    )

    add_test(
        NAME n2_pdfium_search_a006_mixed_english
        COMMAND atlas_pdfium_search_probe
            --fixture-id A006
            --query "Atlas PDF 123"
            --expect-count 1
            --expect-first-page 2
            --expect-first-ordinal 0
            "${ATLAS_N2_PDF_FIXTURE_DIR}/A006_unicode_semantics.pdf"
    )

    add_test(
        NAME n2_pdfium_search_a006_urdu
        COMMAND atlas_pdfium_search_probe
            --fixture-id A006
            --query "یہ اردو متن ہے"
            --expect-count 1
            --expect-first-page 3
            --expect-first-ordinal 0
            "${ATLAS_N2_PDF_FIXTURE_DIR}/A006_unicode_semantics.pdf"
    )

    add_test(
        NAME n2_pdfium_search_a006_vocalized_raw
        COMMAND atlas_pdfium_search_probe
            --fixture-id A006
            --query "بِسْمِ اللَّهِ الرَّحْمَٰنِ الرَّحِيمِ"
            --expect-count 1
            --expect-first-page 1
            --expect-first-ordinal 0
            "${ATLAS_N2_PDF_FIXTURE_DIR}/A006_unicode_semantics.pdf"
    )

    add_test(
        NAME n2_pdfium_security_a007_malformed
        COMMAND atlas_pdfium_security_probe
            --fixture-id A007-malformed
            --expect-load-error format
            "${ATLAS_N2_PDF_FIXTURE_DIR}/A007_malformed_truncated.pdf"
    )

    add_test(
        NAME n2_pdfium_security_a008_no_password
        COMMAND atlas_pdfium_security_probe
            --fixture-id A008-no-password
            --expect-load-error password
            "${ATLAS_N2_PDF_FIXTURE_DIR}/A008_password_rc4_40.pdf"
    )

    add_test(
        NAME n2_pdfium_security_a008_wrong_password
        COMMAND atlas_pdfium_security_probe
            --fixture-id A008-wrong-password
            --password atlas-wrong
            --expect-load-error password
            "${ATLAS_N2_PDF_FIXTURE_DIR}/A008_password_rc4_40.pdf"
    )

    add_test(
        NAME n2_pdfium_security_a008_correct_password
        COMMAND atlas_pdfium_security_probe
            --fixture-id A008-correct-password
            --password atlas-user
            --expect-load-error success
            --expect-pages 1
            --expect-labels 1
            "${ATLAS_N2_PDF_FIXTURE_DIR}/A008_password_rc4_40.pdf"
    )
endif()

# Other programs put a Qt of their own on the PATH, and Windows would take the first one it finds.
get_property(atlas_tests DIRECTORY PROPERTY TESTS)
set_property(TEST ${atlas_tests} APPEND PROPERTY ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
