#pragma once

// The maps in which a PDF says which letters the signs of a font stand for.

#include <QByteArray>
#include <QByteArrayView>
#include <QMap>
#include <QString>

#include <optional>
#include <vector>

namespace atlas::app::lettermap {

// The parts of a section: <..> as one, [..] as one, anything else is left out.
[[nodiscard]] std::vector<QByteArray> partsOf(QByteArrayView section);
// The digits of <..> without the spaces allowed among them.
[[nodiscard]] QByteArray digitsOf(const QByteArray& part);

// The sections of a map that name letters, one after the other.
struct Section final {
    qsizetype start{}; // of "beginbfchar" or "beginbfrange"
    qsizetype body{}, end{};
    bool range{};
};
class Sections final {
public:
    explicit Sections(QByteArrayView map) : map_(map) {}
    [[nodiscard]] std::optional<Section> next();

private:
    QByteArrayView map_;
    qsizetype done_{};
    qsizetype chars_{-2}, ranges_{-2}; // -2: not looked for, -1: no more
};

// Sign to letters, and such a map again. Nothing from a map that is made to keep a reader busy.
[[nodiscard]] QMap<int, QString> read(const QByteArray& map);
[[nodiscard]] QByteArray write(const QMap<int, QString>& entries);

} // namespace atlas::app::lettermap
