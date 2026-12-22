#include "app/annotations/CommentSummary.h"

#include "app/storage/ExportFile.h"

#include <QAbstractTextDocumentLayout>
#include <QBuffer>
#include <QFileInfo>
#include <QPainter>
#include <QPdfDocument>
#include <QPdfWriter>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextLayout>

#include <algorithm>

namespace atlas::app {

using namespace annotations;

namespace {

constexpr const char* madeBy = "Atlas Reader comment summary"; // how a summary is known again

// One line or paragraph each; its direction follows its own words.
class SummaryText final {
public:
    SummaryText(QTextDocument& document, qreal scale) : cursor_{&document}, scale_{scale} {}

    void add(const QString& text, qreal points, const QColor& color, int indent, qreal above, bool bold = false, bool keepsNext = false) {
        begin(indent, above, keepsNext);
        write(text, points, color, bold);
    }
    void begin(int indent, qreal above, bool keepsNext) {
        QTextBlockFormat block;
        block.setIndent(indent);
        block.setTopMargin(above);
        if (first_) cursor_.setBlockFormat(block);
        else cursor_.insertBlock(block);
        first_ = false;
        cursor_.block().setUserState(keepsNext ? 1 : 0);
    }
    void write(QString text, qreal points, const QColor& color, bool bold = false, const QColor& behind = {}) {
        QTextCharFormat look;
        look.setFontPointSize(points * scale_);
        look.setForeground(color);
        if (bold) look.setFontWeight(QFont::DemiBold);
        if (behind.isValid()) look.setBackground(behind);
        cursor_.insertText(text.replace(u'\n', QChar::LineSeparator), look);
    }

private:
    QTextCursor cursor_;
    qreal scale_;
    bool first_{true};
};

QColor paler(const QColor& color) {
    const auto mix = [](int part) { return 255 - (255 - part) * 35 / 100; };
    return {mix(color.red()), mix(color.green()), mix(color.blue())};
}

QPageSize::PageSizeId paperOf(const QString& name) {
    static const QHash<QString, QPageSize::PageSizeId> papers{{QStringLiteral("A3"), QPageSize::A3}, {QStringLiteral("A4"), QPageSize::A4}, {QStringLiteral("A5"), QPageSize::A5},
                                                              {QStringLiteral("Letter"), QPageSize::Letter}, {QStringLiteral("Legal"), QPageSize::Legal}};
    return papers.value(name, QPageSize::A4);
}

// A heading or the line above a note does not stay behind at the foot of a page.
void keepTogether(QTextDocument& document, qreal pageHeight) {
    const auto pageOf = [&](const QTextBlock& block) { // of its first line
        static_cast<void>(document.documentLayout()->blockBoundingRect(block)); // lays it out
        return static_cast<int>((block.layout()->position().y() + block.layout()->lineAt(0).y()) / pageHeight);
    };
    for (QTextBlock block = document.begin(); block.isValid(); block = block.next()) {
        if (block.userState() != 1 || !block.next().isValid()) continue;
        QTextBlock last = block; // a chapter, its page and the first comment go together
        while (last.userState() == 1 && last.next().isValid()) last = last.next();
        if (pageOf(block) == pageOf(last)) {
            block = last.previous();
            continue;
        }
        QTextBlockFormat format = block.blockFormat();
        format.setPageBreakPolicy(QTextFormat::PageBreak_AlwaysBefore);
        QTextCursor{block}.setBlockFormat(format);
        block = last.previous();
    }
}

} // namespace

QByteArray commentsToSummary(const std::vector<Annotation>& comments, const QHash<QString, QString>& marked, const CommentExportInfo& info) {
    const QString title = info.title.isEmpty() ? info.fileName : info.title;
    QByteArray bytes;
    QBuffer buffer{&bytes};
    buffer.open(QIODevice::WriteOnly);
    QPdfWriter writer{&buffer};
    writer.setResolution(300);
    writer.setPageSize(QPageSize{paperOf(info.paper)});
    writer.setPageMargins(QMarginsF{20, 18, 20, 14}, QPageLayout::Millimeter);
    writer.setCreator(QString::fromLatin1(madeBy));
    writer.setTitle(info.word("summary").arg(title));

    const QColor ink{0x20, 0x20, 0x20};
    const QColor quiet{0x60, 0x60, 0x60};
    const qreal unit = writer.resolution() / 72.0; // a point
    QTextDocument document;
    document.setUndoRedoEnabled(false);
    document.setDocumentMargin(0);
    document.documentLayout()->setPaintDevice(&writer);
    QFont font{QStringLiteral("Segoe UI")};
    font.setPointSizeF(10);
    document.setDefaultFont(font);
    document.setIndentWidth(20); // this and the margins are pixels of 1/96 inch
    const qreal foot = 24 * unit;
    const QSizeF page{static_cast<qreal>(writer.width()), writer.height() - foot};
    document.setPageSize(page);

    SummaryText text{document, info.textScale};
    text.add(writer.title(), 16, ink, 0, 0, true);
    text.add(info.word("count").arg(std::ranges::count_if(comments, [](const Annotation& a) { return a.replyTo.empty(); })), 9, quiet, 0, 3);
    std::int64_t atPage = -1;
    QString chapter;
    for (const Annotation& a : comments) {
        if (const QString now = info.chapterOf(a.page); now != chapter) {
            chapter = now;
            if (!chapter.isEmpty()) text.add(chapter, 13, ink, 0, 22, true, true);
            atPage = -1;
        }
        if (static_cast<std::int64_t>(a.page) != atPage) {
            atPage = a.page;
            text.add(info.pageHeading.arg(info.pageName(a.page)), 11, ink, 0, 13, true, true);
        }
        const int indent = a.replyTo.empty() ? 0 : 1;
        const QString id = QString::fromStdString(a.id);
        const QString contents = QString::fromStdString(a.contents).trimmed();
        const QString words = marked.value(id).simplified();
        const QStringList about = info.about(a);
        // Dates and names of another direction stay in their place.
        const QChar mark{about.front().isRightToLeft() ? u'\u200F' : u'\u200E'};
        const QColor color = QColor::fromRgb(a.color >> 8);
        text.begin(indent, 12, !contents.isEmpty() || !words.isEmpty());
        if (indent == 0) text.write(QStringLiteral("\u25A0 "), 9, color);
        text.write(about.front(), 9, ink, true);
        if (about.size() > 1) text.write(mark + QStringLiteral(" · ") + mark + about.mid(1).join(mark + QStringLiteral(" · ") + mark), 9, quiet);
        if (!words.isEmpty()) {
            text.begin(indent, 3, false);
            text.write(words, 10, ink, false, a.kind == Kind::highlight ? paler(color) : QColor{});
        }
        if (!contents.isEmpty() && contents.simplified() != words) text.add(contents, 10, ink, indent + 1, 3);
    }
    keepTogether(document, page.height());

    QPainter painter{&writer};
    QFont small = font;
    small.setPointSizeF(8);
    const int pages = document.pageCount();
    for (int i = 0; i < pages; ++i) {
        if (i > 0) writer.newPage();
        painter.save();
        painter.translate(0, -i * page.height());
        QAbstractTextDocumentLayout::PaintContext context;
        // One dot less, or the first line of the next page is written here too, out of sight.
        context.clip = QRectF{0, i * page.height(), page.width(), page.height() - 1};
        painter.setClipRect(context.clip);
        context.palette.setColor(QPalette::Text, ink);
        document.documentLayout()->draw(&painter, context);
        painter.restore();
        painter.setFont(small);
        painter.setPen(quiet);
        painter.drawText(QRectF{0, page.height(), page.width(), foot}, Qt::AlignHCenter | Qt::AlignBottom, QStringLiteral("%1 / %2").arg(i + 1).arg(pages));
    }
    painter.end();
    buffer.close();
    return bytes;
}

QString writeSummaryFile(const QString& target, const QString& sourcePdf, const QByteArray& bytes) {
    if (isSameFile(target, sourcePdf)) return QStringLiteral("isPdf");
    if (QFileInfo::exists(target)) {
        QPdfDocument there;
        if (there.load(target) != QPdfDocument::Error::None || there.metaData(QPdfDocument::MetaDataField::Creator).toString() != QLatin1String(madeBy))
            return QStringLiteral("isPdf");
    }
    return writeWholeFile(target, bytes);
}

} // namespace atlas::app
