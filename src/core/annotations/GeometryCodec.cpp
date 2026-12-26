#include "core/annotations/GeometryCodec.h"

#include <bit>
#include <cmath>
#include <cstdint>
#include <utility>

namespace atlas::annotations {
namespace {

constexpr std::string_view signature{"AG\x01", 3}; // the last byte is the format version

class Writer final {
public:
    template <typename Unsigned> void number(Unsigned value) {
        for (std::size_t i = 0; i < sizeof(Unsigned); ++i) {
            bytes.push_back(static_cast<char>(static_cast<unsigned char>((value >> (8 * i)) & 0xFFu)));
        }
    }
    void real(double value) { number(std::bit_cast<std::uint64_t>(value)); }
    void real(float value) { number(std::bit_cast<std::uint32_t>(value)); }
    void point(Point p) {
        real(p.x);
        real(p.y);
    }
    std::string bytes{signature};
};

class Reader final {
public:
    explicit Reader(std::string_view bytes) : bytes_{bytes} {}

    template <typename Unsigned> [[nodiscard]] Unsigned number() {
        if (left() < sizeof(Unsigned)) {
            ok_ = false;
            bytes_ = {};
            return 0;
        }
        Unsigned value = 0;
        for (std::size_t i = 0; i < sizeof(Unsigned); ++i) {
            value |= static_cast<Unsigned>(static_cast<unsigned char>(bytes_[i])) << (8 * i);
        }
        bytes_.remove_prefix(sizeof(Unsigned));
        return value;
    }
    [[nodiscard]] double real() {
        const auto value = std::bit_cast<double>(number<std::uint64_t>());
        ok_ = ok_ && std::isfinite(value);
        return value;
    }
    [[nodiscard]] float shortReal() {
        const auto value = std::bit_cast<float>(number<std::uint32_t>());
        ok_ = ok_ && std::isfinite(value);
        return value;
    }
    [[nodiscard]] Point point() {
        const double x = real();
        return {x, real()};
    }
    // A count is believed only when that many items can still follow.
    [[nodiscard]] std::size_t count(std::size_t bytesEach) {
        const std::size_t value = number<std::uint32_t>();
        if (value > maxPointsPerAnnotation || value > left() / bytesEach) {
            ok_ = false;
            return 0;
        }
        return value;
    }
    [[nodiscard]] std::size_t left() const noexcept { return bytes_.size(); }
    [[nodiscard]] bool ok() const noexcept { return ok_; }

private:
    std::string_view bytes_;
    bool ok_{true};
};

constexpr std::size_t pointBytes = 16;
constexpr std::size_t strokeHeaderBytes = 5; // point count and pressure flag

} // namespace

std::string encodeGeometry(const Annotation& annotation) {
    Writer out;
    out.number(static_cast<std::uint32_t>(annotation.strokes.size()));
    for (const Stroke& stroke : annotation.strokes) {
        out.number(static_cast<std::uint32_t>(stroke.points.size()));
        out.number(static_cast<std::uint8_t>(stroke.pressure.empty() ? 0 : 1));
        for (const Point& p : stroke.points) out.point(p);
        for (const float pressure : stroke.pressure) out.real(pressure);
    }
    out.number(static_cast<std::uint32_t>(annotation.quads.size()));
    for (const Quad& quad : annotation.quads) {
        for (const Point& corner : {quad.topLeft, quad.topRight, quad.bottomRight, quad.bottomLeft}) out.point(corner);
    }
    out.point({annotation.rect.left, annotation.rect.top});
    out.point({annotation.rect.right, annotation.rect.bottom});
    out.point(annotation.from);
    out.point(annotation.to);
    out.real(annotation.turn);
    out.real(annotation.aspect);
    return std::move(out.bytes);
}

bool decodeGeometry(std::string_view bytes, Annotation& annotation) {
    if (!bytes.starts_with(signature)) return false;
    Reader in{bytes.substr(signature.size())};

    std::vector<Stroke> strokes(in.count(strokeHeaderBytes));
    for (Stroke& stroke : strokes) {
        stroke.points.resize(in.count(pointBytes));
        const auto withPressure = in.number<std::uint8_t>();
        if (withPressure > 1) return false;
        // The count was checked before the flag byte was read: the reader checks each value too.
        for (Point& p : stroke.points) p = in.point();
        if (withPressure == 1) {
            if (in.left() < stroke.points.size() * sizeof(float)) return false;
            stroke.pressure.resize(stroke.points.size());
            for (float& pressure : stroke.pressure) pressure = in.shortReal();
        }
        if (!in.ok()) return false;
    }
    std::vector<Quad> quads(in.count(4 * pointBytes));
    for (Quad& quad : quads) {
        quad.topLeft = in.point();
        quad.topRight = in.point();
        quad.bottomRight = in.point();
        quad.bottomLeft = in.point();
    }
    const Point corner = in.point();
    const Point opposite = in.point();
    const Point from = in.point();
    const Point to = in.point();
    const float turn = in.shortReal();
    const float aspect = in.shortReal();
    if (!in.ok() || in.left() != 0) return false;

    annotation.strokes = std::move(strokes);
    annotation.quads = std::move(quads);
    annotation.rect = {corner.x, corner.y, opposite.x, opposite.y};
    annotation.from = from;
    annotation.to = to;
    annotation.turn = turn;
    annotation.aspect = aspect;
    return true;
}

} // namespace atlas::annotations
