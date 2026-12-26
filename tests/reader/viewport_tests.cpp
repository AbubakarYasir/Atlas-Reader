// N4.2 viewport geometry, render planning, scheduling and cache-budget tests.
// Pure C++: no Qt, no PDF engine, no GUI.

#include "core/reader/JoinLines.h"
#include "core/reader/RenderPlanner.h"
#include "core/reader/TextCaret.h"
#include "core/reader/TextSearch.h"
#include "core/reader/ViewHistory.h"
#include "core/reader/ViewportLayout.h"

#include <cmath>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_set>

namespace {

using namespace atlas::reader;

void require(bool condition, std::string_view message) {
    if (!condition) {
        throw std::runtime_error(std::string{message});
    }
}

bool approx(double a, double b, double tolerance = 1e-6) {
    return std::abs(a - b) <= tolerance;
}

constexpr PageGeometry kLetter{612.0, 792.0, PageRotation::r0};
constexpr PageGeometry kLandscape{792.0, 612.0, PageRotation::r0};

std::vector<PageGeometry> uniform(std::size_t count, PageGeometry page = kLetter) {
    return std::vector<PageGeometry>(count, page);
}

void testRotationAndSizes() {
    require(rotatedSizePoints({100, 200, PageRotation::r90}).width == 200,
            "A quarter turn must swap width and height.");
    require(rotatedSizePoints({100, 200, PageRotation::r180}).width == 100,
            "A half turn must keep width and height.");
    require(combineRotation(PageRotation::r270, PageRotation::r180) == PageRotation::r90,
            "Page and view rotations must combine modulo 360 degrees.");
    require(approx(clampZoom(1000.0), kMaxZoom) && approx(clampZoom(0.0), kMinZoom) &&
                approx(clampZoom(std::nan("")), 1.0),
            "Zoom must be clamped and non-finite zoom must fall back to actual size.");
}

void testContinuousLayout() {
    std::vector<PageGeometry> pages{kLetter, kLandscape, {612, 792, PageRotation::r90}};
    const LayoutSettings settings{1.0, 10.0, 20.0, PageRotation::r0};
    const ViewportLayout layout(pages, settings);
    const double s = kPointsToLogicalPixels;

    const RectF first = layout.pageRect(0);
    require(approx(first.y, 20.0) && approx(first.height, 792 * s),
            "The first page must start after the top margin.");
    const RectF second = layout.pageRect(1);
    require(approx(second.y, first.bottom() + 10.0), "Pages must be separated by the page gap.");
    require(approx(second.width, 792 * s) && approx(second.x, 20.0),
            "The widest page defines the column and starts at the margin.");
    require(approx(first.x, 20.0 + (792 * s - 612 * s) / 2.0),
            "Narrower pages must be centred in the column.");
    const RectF third = layout.pageRect(2);
    require(approx(third.width, 792 * s) && approx(third.height, 612 * s),
            "A /Rotate 90 page must be laid out rotated.");
    require(approx(layout.contentSize().height, third.bottom() + 20.0) &&
                approx(layout.contentSize().width, 792 * s + 40.0),
            "Content size must include margins on all sides.");

    LayoutSettings rotated = settings;
    rotated.viewRotation = PageRotation::r90;
    const ViewportLayout turned(pages, rotated);
    require(approx(turned.pageRect(0).width, 792 * s) &&
                turned.effectiveRotation(2) == PageRotation::r180,
            "A user view rotation must rotate every page and combine with /Rotate.");
}

void testBandQueries() {
    const ViewportLayout layout(uniform(10), LayoutSettings{1.0, 10.0, 20.0, PageRotation::r0});
    const RectF p3 = layout.pageRect(3);

    auto range = layout.pagesInBand(p3.y + 1.0, 10.0);
    require(range && range->first == 3 && range->last == 3,
            "A band inside one page must return exactly that page.");
    range = layout.pagesInBand(p3.bottom() - 5.0, 20.0);
    require(range && range->first == 3 && range->last == 4,
            "A band crossing a page boundary must return both pages.");
    require(!layout.pagesInBand(p3.bottom() + 1.0, 5.0),
            "A band entirely inside a gap must return no pages.");
    require(!layout.pagesInBand(layout.contentSize().height + 100.0, 50.0),
            "A band past the end must return no pages.");
    range = layout.pagesInBand(0.0, layout.contentSize().height);
    require(range && range->first == 0 && range->last == 9,
            "A band covering the document must return every page.");

    require(layout.pageAt(-50.0) == 0u && layout.pageAt(p3.y + 2.0) == 3u &&
                layout.pageAt(1e12) == 9u,
            "pageAt must clamp before the first and after the last page.");
    require(approx(layout.scrollOffsetForPage(3), p3.y - 5.0),
            "Jumping to a page must place its top just below the viewport edge.");
    require(!ViewportLayout{}.pagesInBand(0, 100) && !ViewportLayout{}.pageAt(0),
            "An empty document must have no pages anywhere.");
}

void testFitZoom() {
    const ViewportLayout layout(uniform(3), LayoutSettings{1.0, 10.0, 20.0, PageRotation::r0});
    const double width = layout.fitWidthZoom(612 * kPointsToLogicalPixels + 40.0);
    require(approx(width, 1.0), "Fit width must make the widest page exactly fill the width.");
    const double page = layout.fitPageZoom({2000.0, 792 * kPointsToLogicalPixels / 2.0 + 40.0}, 0);
    require(approx(page, 0.5), "Fit page must be limited by the tighter dimension.");
    require(approx(layout.fitWidthZoom(0.0), 1.0),
            "Fit with no viewport must keep the current zoom.");
}

bool sameSize(SizeF a, SizeF b) { return a.width == b.width && a.height == b.height; }

void testScale() {
    require(renderScale(1.0) == kScaleUnit && renderScale(0.0) == kScaleUnit, "One pixel for a point.");
    // The picture of a page has the pixels that the page has on the screen: at 123%
    // it was once drawn 2.5% too large and pressed together, and every letter was soft.
    for (const double zoom : {0.1, 0.33, 0.77, 1.0, 1.23, 1.5, 2.66, 7.0}) {
        for (const double dpr : {1.0, 1.25, 1.5, 2.0}) {
            const ViewportLayout layout(uniform(1), LayoutSettings{zoom, 12.0, 24.0, PageRotation::r0});
            const auto shown = layout.pageRect(0);
            const SizeF drawn = renderedPixelSize(layout.page(0), renderScale(zoom * kPointsToLogicalPixels * dpr));
            require(drawn.width == std::round(shown.width * dpr) && drawn.height == std::round(shown.height * dpr),
                    "A page must be rendered at the very size it is shown.");
        }
    }

    // Fitted to the width, the sides of a page often end in half a pixel. The picture and its place must round alike.
    for (const double dpr : {1.0, 1.25, 1.5, 1.75, 2.0}) {
        for (int width = 600; width < 2600; ++width) {
            ViewportLayout layout(std::vector<PageGeometry>{{595.32, 841.92, PageRotation::r0}}, LayoutSettings{1.0, 12.0, 24.0, PageRotation::r0});
            layout.setSettings(LayoutSettings{layout.fitWidthZoom(width), 12.0, 24.0, PageRotation::r0});
            ViewportState state;
            state.viewportHeight = 900;
            state.devicePixelRatio = dpr;
            const auto plan = planRenders(layout, state);
            require(plan.requests.size() == 1 && sameSize(plan.requests[0].pixelSize, pixelsOnScreen(layout.pageRect(0), dpr)), "A page fitted to a width of " + std::to_string(width));
        }
    }

    const PageGeometry poster{14400.0, 14400.0, PageRotation::r0}; // 200 inch square
    const SizeF size = renderedPixelSize(poster, cappedScale(poster, renderScale(4.0), kDefaultMaxTextureSide));
    require(size.width <= kDefaultMaxTextureSide && size.height > kDefaultMaxTextureSide - 2,
            "Huge pages must be capped to the maximum texture side.");
}

void testPrefetchBudget() {
    const ViewportLayout layout(uniform(20), LayoutSettings{8.0, 12.0, 24.0, PageRotation::r0});
    ViewportState state;
    state.viewportHeight = 900;
    state.scrollTop = layout.pageRect(3).bottom() - 1000;
    const auto all = planRenders(layout, state);
    const std::size_t one = textureBytes(all.requests.front().pixelSize);
    require(all.requests.size() == 2 && all.requests[1].priority == RenderPriority::prefetch, "The next page is rendered ahead.");
    state.textureBudget = one * 3 / 2;
    require(planRenders(layout, state).requests.size() == 1, "Not when there is no room for it beside the page in view.");
    state.textureBudget = one / 2;
    require(planRenders(layout, state).requests.size() == 1, "A page in view is always rendered.");
    state.textureBudget = one * 2;
    require(planRenders(layout, state).requests.size() == 2, "Both when they fit.");
}

ViewportState stateAt(const ViewportLayout& layout, std::size_t page, double height = 900.0) {
    ViewportState state;
    state.scrollTop = layout.scrollOffsetForPage(page);
    state.viewportHeight = height;
    state.devicePixelRatio = 1.5;
    state.documentRevision = 7;
    return state;
}

void testPlanning() {
    const ViewportLayout layout(uniform(50), LayoutSettings{1.0, 12.0, 24.0, PageRotation::r0});
    const RenderPlan plan = planRenders(layout, stateAt(layout, 20));

    require(plan.visible && plan.visible->first == 20, "The jumped-to page must be visible.");
    require(plan.nearby && plan.nearby->first < plan.visible->first &&
                plan.nearby->last > plan.visible->last,
            "Prefetch must extend above and below the visible pages.");
    require(!plan.requests.empty() && plan.requests.front().priority == RenderPriority::visible,
            "Visible pages must be requested first.");

    bool seenNear = false;
    double lastDistance = -1.0;
    for (const auto& request : plan.requests) {
        if (request.priority == RenderPriority::prefetch) {
            if (!seenNear) {
                lastDistance = -1.0;
            }
            seenNear = true;
        } else {
            require(!seenNear, "No visible request may follow a prefetch request.");
        }
        require(request.distance >= lastDistance,
                "Within a priority, closer pages must render first.");
        lastDistance = request.distance;
        require(request.key.documentRevision == 7, "Requests must carry the document revision.");
    }
    require(plan.requests.size() == plan.nearby->count(),
            "Exactly one request per nearby page must be planned.");
    const int expected = renderScale(1.0 * kPointsToLogicalPixels * 1.5);
    require(plan.requests.front().key.scale == expected,
            "Requests must have the scale of zoom x device pixel ratio.");

    ViewportState empty = stateAt(layout, 0);
    empty.viewportHeight = 0.0;
    require(planRenders(layout, empty).requests.empty(), "No viewport means no work.");
}

void testSchedulerSupersedesStaleWork() {
    const ViewportLayout layout(uniform(500), LayoutSettings{});
    RenderScheduler scheduler(2);
    const auto never = [](const TextureKey&) { return false; };

    auto actions = scheduler.update(planRenders(layout, stateAt(layout, 10)), never);
    require(actions.start.size() == 2 && actions.cancel.empty(),
            "The scheduler must start at most maxConcurrent renders.");
    require(actions.start.front().second.key.page == 10,
            "The first render must be the visible page.");
    const RenderTicket stale = actions.start.front().first;

    // Fast jump far away: everything in flight becomes obsolete.
    actions = scheduler.update(planRenders(layout, stateAt(layout, 400)), never);
    require(actions.cancel.size() == 2, "Obsolete in-flight renders must be cancelled.");
    require(!scheduler.isCurrent(stale), "A cancelled ticket must no longer be current.");
    require(actions.start.size() == 2 && actions.start.front().second.key.page == 400,
            "The new visible page must start immediately after a jump.");
    require(scheduler.finished(stale).start.empty(),
            "A late result from a cancelled ticket must be ignored.");

    const RenderTicket current = actions.start.front().first;
    const auto more = scheduler.finished(current);
    require(more.start.size() == 1 && scheduler.inFlightCount() == 2,
            "Finishing a render must start the next queued request.");

    // Re-planning the same view keeps running work and does not duplicate it.
    const auto again = scheduler.update(planRenders(layout, stateAt(layout, 400)), never);
    require(again.cancel.empty(), "Still-wanted renders must not be cancelled.");
    for (const auto& [ticket, request] : again.start) {
        (void)ticket;
        require(request.key.page != 400, "A finished or running page must not be re-queued.");
    }
    (void)scheduler.update(planRenders(layout, stateAt(layout, 400)),
                           [](const TextureKey& key) { return key.page == 400; });

    // Cached pages are skipped entirely.
    {
        // Textures dropped (window moved to another screen) while pages render:
        // their late answers must not pass for the new work.
        RenderScheduler restarted(2);
        const auto none = [](const TextureKey&) { return false; };
        const auto before = restarted.update(planRenders(layout, stateAt(layout, 0, 1080.0)), none);
        restarted.reset();
        const auto after = restarted.update(planRenders(layout, stateAt(layout, 20, 1080.0)), none);
        require(!before.start.empty() && !after.start.empty(), "Both plans start work.");
        for (const auto& [ticket, request] : before.start) {
            require(!restarted.isCurrent(ticket), "A ticket is never used twice.");
        }
    }
    RenderScheduler fresh(4);
    const auto cachedAll = fresh.update(planRenders(layout, stateAt(layout, 5)),
                                        [](const TextureKey&) { return true; });
    require(cachedAll.start.empty() && fresh.queuedCount() == 0,
            "Fully cached views must not render anything.");
}

TextureKey key(std::uint32_t page, std::int32_t scale = 1000, std::uint64_t revision = 1) {
    return TextureKey{revision, page, scale, PageRotation::r0, 0};
}

void testCacheBudget() {
    PageTextureCache cache(1000);
    require(cache.insert(key(1), 400).empty() && cache.insert(key(2), 400).empty(),
            "Inserts within budget must not evict.");
    cache.touch(key(1));
    const auto evicted = cache.insert(key(3), 400);
    require(evicted.size() == 1 && evicted.front() == key(2),
            "The least recently used texture must be evicted first.");
    require(cache.bytesUsed() == 800 && cache.contains(key(1)) && cache.contains(key(3)),
            "Byte accounting must follow inserts and evictions.");

    (void)cache.pin({key(1), key(3)});
    const auto pinnedInsert = cache.insert(key(4), 400);
    require(pinnedInsert.size() == 1 && pinnedInsert.front() == key(4),
            "Pinned (visible) textures must never be evicted, even for newer ones.");

    (void)cache.insert(key(5, 2000), 100);
    (void)cache.insert(key(5, 500), 50);
    const auto best = cache.bestAvailable(1, 5, PageRotation::r0, 0, 900);
    require(best && best->scale == 500, "Take the texture that is nearest in size.");
    const auto above = cache.bestAvailable(1, 5, PageRotation::r0, 0, 100);
    require(above && above->scale == 500,
            "Fall back to the smallest larger texture when nothing smaller exists.");
    const auto sharp = cache.bestAvailable(1, 5, PageRotation::r0, 0, 1900);
    require(sharp && sharp->scale == 2000, "A little too large is better than four times too small.");
    require(!cache.bestAvailable(2, 5, PageRotation::r0, 0, 1000),
            "Textures from another document revision must never be reused.");

    const auto dropped = cache.retainOnlyRevision(2);
    require(cache.size() == 0 && cache.bytesUsed() == 0 && !dropped.empty(),
            "Reopening a document must drop every stale texture.");
}

// The N2 limitation "Qt working-set trend needs real-reader proof" requires that
// memory does not grow with page count. Simulate reading through 2,000 pages.
void testTwoThousandPageMemorySeries() {
    const ViewportLayout layout(uniform(2000), LayoutSettings{1.5, 12.0, 24.0, PageRotation::r0});
    constexpr std::size_t budget = 256ULL * 1024ULL * 1024ULL;
    PageTextureCache cache(budget);
    RenderScheduler scheduler(3);
    std::size_t peak = 0;
    std::size_t rendered = 0;

    for (std::size_t page = 0; page < 2000; page += 7) {
        ViewportState state = stateAt(layout, page, 1080.0);
        state.devicePixelRatio = 2.0;
        const RenderPlan plan = planRenders(layout, state);

        std::vector<TextureKey> visibleKeys;
        for (const auto& request : plan.requests) {
            if (request.priority == RenderPriority::visible) {
                visibleKeys.push_back(request.key);
            }
        }
        (void)cache.pin(visibleKeys);

        auto actions = scheduler.update(plan, [&](const TextureKey& k) { return cache.contains(k); });
        // Complete everything that starts, as a fast renderer would.
        while (!actions.start.empty()) {
            SchedulerActions next;
            for (const auto& [ticket, request] : actions.start) {
                (void)cache.insert(request.key, textureBytes(request.pixelSize));
                ++rendered;
                auto more = scheduler.finished(ticket);
                next.start.insert(next.start.end(), more.start.begin(), more.start.end());
            }
            actions = std::move(next);
        }
        peak = std::max(peak, cache.bytesUsed());
    }

    require(rendered > 280, "The series must actually render pages across the whole book.");
    require(peak <= budget, "Texture memory must stay within the cache budget.");
    const std::size_t oneDocumentAtThisZoom =
        2000 * textureBytes(renderedPixelSize(kLetter, renderScale(1.5 * kPointsToLogicalPixels * 2.0)));
    require(peak * 20 < oneDocumentAtThisZoom,
            "Memory must be bounded by the budget, not proportional to 2,000 pages.");
    std::cout << "2000-page series: rendered " << rendered << " textures, peak "
              << peak / (1024 * 1024) << " MiB of " << budget / (1024 * 1024) << " MiB budget\n";
}

} // namespace

void testTextCaret() {
    const std::u16string_view text = u"One fox\r\nTwo";
    require(lineAt(text, 5).start == 0 && lineAt(text, 5).length == 7, "The line around a place.");
    require(lineAt(text, 9).start == 9 && lineAt(text, 12).length == 3, "The last line, also from its end.");
    require(nextLetter(text, 7) == 9 && previousLetter(text, 9) == 7, "A line end is one step.");
    require(nextWord(text, 1) == 4 && nextWord(text, 4) == 9 && nextWord(text, 9) == 12, "On by words.");
    require(previousWord(text, 9) == 4 && previousWord(text, 6) == 4 && previousWord(text, 4) == 0 && previousWord(text, 0) == 0, "Back by words.");
    require(nextLetter(text, 12) == 12 && previousLetter(text, 0) == 0 && nextLetter(u"", 0) == 0, "The ends hold.");
    // A letter keeps its vowel marks, an emoji its two halves.
    const std::u16string_view arabic = u"\u0642\u064E\u0627\u0644\u0651\u064E x";
    require(nextLetter(arabic, 0) == 2 && nextLetter(arabic, 3) == 6 && previousLetter(arabic, 6) == 3 && previousLetter(arabic, 2) == 0, "Vowel marks go with their letter.");
    require(nextLetter(u"\U0001F600a", 0) == 2 && previousLetter(u"\U0001F600a", 2) == 0, "A pair is one letter.");
    require(rightToLeftAt(arabic, 0) && rightToLeftAt(arabic, 6) && !rightToLeftAt(arabic, 7), "Direction is that of the letters beside.");
    // Every press of an arrow goes on, over a number too.
    const std::u16string_view year = u"\u0633\u0646\u0629 1446 \u0647\u0640\nin 1446";
    for (std::size_t at = 0; at < 11; ++at) require(rightToLeftLine(year, at), "The whole line has one direction.");
    require(!rightToLeftLine(year, 13) && !rightToLeftLine(u"1446", 1) && !rightToLeftLine(u"", 0), "So have the others.");
    require(!rightToLeftAt(u"\u0633\u0646\u0629 1446", 5) && !rightToLeftAt(u"", 0), "Numbers run left to right.");
}

void testTextSearch() {
    {   // Older Arabic PDFs hold letters as printed shapes; each finds its plain letters.
        const atlas::reader::SearchOptions plain{};
        require(findMatches(u"\uFDF2", u"\u0627\u0644\u0644\u0647", plain).size() == 1, "The Allah ligature is found.");
        require(findMatches(u"\uFEB3\uFEFC\uFEE1", u"\u0633\u0644\u0627\u0645", plain).size() == 1,
                "Printed shapes with a lam-alef are found.");
        require(findMatches(u"\uFB8E\uFE98\uFE8E\uFE8F", u"\u06A9\u062A\u0627\u0628", plain).size() == 1,
                "Printed Urdu shapes are found.");
        const auto whole = findMatches(u"\uFDF2", u"\u0627\u0644\u0644\u0647", plain);
        require(whole.front().start == 0 && whole.front().length == 1, "The highlight covers the one printed sign.");
    }
    SearchOptions any;
    // Shaped Arabic (presentation forms, as many PDFs store it) matches plain letters.
    // "العلم" stored as isolated alef, initial lam, medial ain, medial lam, final meem; a lam-alef ligature too.
    const std::u16string shaped = u"\uFE8D\uFEDF\uFECC\uFEE0\uFEE2 \uFEFB";
    const auto shapedHits = findMatches(shaped, u"العلم", any);
    require(shapedHits.size() == 1 && shapedHits[0].start == 0 && shapedHits[0].length == 5,
            "Search must fold Arabic presentation forms to base letters.");
    require(findMatches(shaped, u"لا", any).size() == 1, "Lam-alef ligatures must match lam + alef.");
    require(findMatches(u"\uFB8E\uFBFE", u"کی", any).size() == 1, "Urdu presentation forms must match.");
    auto m = findMatches(u"The Quick brown fox, the end", u"the", any);
    require(m.size() == 2 && m[0].start == 0 && m[1].start == 21, "Search must ignore Latin case by default.");
    SearchOptions exact{true, false};
    require(findMatches(u"The the", u"the", exact).size() == 1, "Match Case must respect case.");
    SearchOptions whole{false, true};
    require(findMatches(u"other the theme", u"the", whole).size() == 1, "Whole words must skip partial words.");
    // Arabic: diacritics, tatweel and alef/yeh/teh-marbuta variants are ignored.
    const std::u16string arabic = u"\u0642\u064e\u0627\u0644\u064e \u0627\u0644\u0644\u0651\u0647\u064f \u0625\u0650\u0644\u0640\u064e\u0649";
    auto a = findMatches(arabic, u"\u0642\u0627\u0644", any);
    require(a.size() == 1 && a[0].start == 0 && a[0].length == 5, "Arabic search must ignore harakat and keep them in the hit.");
    require(findMatches(arabic, u"\u0627\u0644\u064a", any).size() == 1, "Alef forms, tatweel and alef maqsura must match.");
    require(findMatches(u"\u0645\u062f\u0631\u0633\u0629", u"\u0645\u062f\u0631\u0633\u0647", any).size() == 1, "Teh marbuta must match heh.");
    // Urdu: keheh/kaf and Farsi yeh/Arabic yeh.
    require(findMatches(u"\u06a9\u062a\u0627\u0628 \u06cc\u06c1", u"\u0643\u062a\u0627\u0628", any).size() == 1, "Kaf and keheh must match.");
    require(countWords(u"\u0628\u0633\u0645 \u0627\u0644\u0644\u0647, the end.") == 4, "Word Count must count mixed-script words.");
    require(findMatches(u"abc", u"", any).empty(), "An empty query finds nothing.");
    // Digits of the three sets are one; accents, ayn and hamza signs, direction marks and signs of honour are passed over.
    for (const std::u16string_view digits : {u"12", u"\u0661\u0662", u"\u06F1\u06F2"})
        for (const std::u16string_view page : {u"p. 12", u"\u0635 \u0661\u0662", u"\u0635 \u06F1\u06F2"}) require(findMatches(page, digits, any).size() == 1, "Any digits find any.");
    require(findMatches(u"\u1E62a\u1E25\u012B\u1E25 al-Bukh\u0101r\u012B", u"sahih al-bukhari", any).size() == 1, "Letters without their accents find them.");
    require(findMatches(u"Shu\u02BFab, Shu'ab, Shu\u2019ab, Shuab", u"shuab", any).size() == 4 && findMatches(u"Shuab", u"Shu\u02BFab", any).size() == 1, "Ayn may be left out.");
    require(findMatches(u"\u0627\u0644\u0628\u062E\u0627\u0631\u064A \uFD40 \u0642\u0627\u0644", u"\u0627\u0644\u0628\u062E\u0627\u0631\u064A \u0642\u0627\u0644", any).size() == 1, "A sign of honour between.");
    require(findMatches(u"\u0642\u200F\u0627\u202B\u0644", u"\u0642\u0627\u0644", any).size() == 1, "Direction marks inside.");
    require(findMatches(u"o\uFB03ce of\uFB01cer", u"office", any).size() == 2, "Joined letters of print.");
    SearchOptions strict;
    strict.matchDiacritics = true;
    require(findMatches(u"r\u00E9sum\u00E9 resume", u"resume", strict).size() == 1 && findMatches(u"r\u00E9sum\u00E9 resume", u"resume", any).size() == 2, "Match diacritics.");
    require(findMatches(u"\u0642\u064E\u0627\u0644 \u0642\u0627\u0644", u"\u0642\u064E\u0627\u0644", strict).size() == 1
                && findMatches(u"\u0623\u0645\u0631 \u0627\u0645\u0631", u"\u0627\u0645\u0631", strict).size() == 1, "Vowel marks and hamzas as typed.");
    require(findMatches(u"\u06A9\u06CC", u"\u0643\u064A", strict).size() == 1, "But a letter is the same from either keyboard.");
    require(findMatches(u"a \u064E b", u"\u064E", any).size() == 1 && findMatches(u"it's", u"'", any).size() == 1, "A mark alone is looked for itself.");
    // All of the words, or any.
    SearchOptions all;
    all.match = SearchMatch::allWords;
    require(findMatches(u"a fox and a dog, a fox", u"dog fox", all).size() == 3 && findMatches(u"a fox and a cat", u"dog fox", all).empty(), "All of the words.");
    all.match = SearchMatch::anyWord;
    require(findMatches(u"a fox and a cat", u"dog fox", all).size() == 1 && findMatches(u"foxes", u"fox foxes", all).size() == 1, "Any of the words, one place once.");
    // All of them within ten words.
    all.match = SearchMatch::nearWords;
    require(findMatches(u"the fox saw a dog", u"dog fox", all).size() == 2, "Near, in any order.");
    require(findMatches(u"fox 1 2 3 4 5 6 7 8 dog", u"dog fox", all).size() == 2 && findMatches(u"fox 1 2 3 4 5 6 7 8 9 dog", u"dog fox", all).empty(), "Ten words, no more.");
    require(findMatches(u"fox 1 2 3 4 5 6 7 8 9 10 fox and dog 1 2 3 4 5 6 7 8 9 10 dog", u"fox dog", all).size() == 2, "Only the pair that is near.");
    require(findMatches(u"fox  \r\n dog fox", u"fox fox dog", all).size() == 3, "A word typed twice is one word.");
    require(searchOptions(32).match == SearchMatch::nearWords, "Its number.");
    // Copied without the breaks of the page.
    require(joinLines(u"The first line of it\r\ngoes on and ends.\r\nThe second is new and long\r\nalso.") ==
                u"The first line of it goes on and ends.\nThe second is new and long also.", "Paragraphs.");
    require(joinLines(u"a divi\uFFFE\r\nded word, well-\nknown, 5 -\n6") == u"a divided word, well-known, 5 - 6", "Divided words.");
    require(joinLines(u"\n one\n\n\ntwo \n") == u"one\ntwo" && joinLines(u"").empty() && joinLines(u"x") == u"x", "Empty lines.");
    require(joinLines(u"\u0642\u0627\u0644 \u0627\u0644\u0631\u062C\u0644 \u0644\u0647\n\u0646\u0639\u0645\u06D4\n\u062B\u0645") ==
                u"\u0642\u0627\u0644 \u0627\u0644\u0631\u062C\u0644 \u0644\u0647 \u0646\u0639\u0645\u06D4\n\u062B\u0645", "Urdu full stop.");
    require(searchOptions(1 | 4 | 8) == SearchOptions{true, false, true, SearchMatch::allWords} && searchOptions(0) == SearchOptions{}, "One number for all.");
    // A phrase goes on over the end of a printed line, and over a word divided there.
    const std::u16string lines = u"the end\r\nof the  line and a divi\uFFFE\r\nded word";
    const auto over = findMatches(lines, u"end of the line", any);
    require(over.size() == 1 && over[0].start == 4 && lines.substr(over[0].start, over[0].length) == u"end\r\nof the  line",
            "A phrase over a line end is found, and all of it is marked.");
    require(findMatches(lines, u"divided word", any).size() == 1, "A word divided at a line end is found whole.");
    require(findMatches(u"\u0642\u0627\u0644\r\n\u0627\u0644\u0644\u0647", u"\u0642\u0627\u0644 \u0627\u0644\u0644\u0647", any).size() == 1, "In Arabic too.");
    // Over the end of a page, with its number between; a running title stands in the way.
    using atlas::reader::findOverPages;
    const std::u16string first = u"It was the end\r\nof the \r\n- 12 -\r\n";
    const auto on = findOverPages(first, u"\r\n13\r\nlong road home", u"of the long road", any);
    require(on.size() == 1 && first.substr(on[0].onFirst.start, on[0].onFirst.length) == u"of the " && on[0].onNext == atlas::reader::TextMatch{6, 9}, "A phrase over two pages.");
    require(findOverPages(first, u"long road home", u"long road", any).empty() && findOverPages(first, u"long road", u"of the", any).empty(), "One page has these alone.");
    require(findOverPages(first, u"CHAPTER ONE\r\nlong road", u"of the long road", any).empty(), "Not over a title.");
    require(findOverPages(u"a divi\uFFFE\r\n7", u"8\r\nded word", u"divided word", any).size() == 1, "A word divided between two pages.");
    require(findOverPages(u"\u0642\u064E\u0627\u0644\u064E\r\n\u0661\u0662", u"\u06F1\u06F3\r\n\u0627\u0644\u0644\u0651\u0647\u064F", u"\u0642\u0627\u0644 \u0627\u0644\u0644\u0647", any).size() == 1, "In Arabic, with vowel marks.");
    require(findOverPages(u"one", u"two", u"one two", all).empty() && findOverPages(u"12", u"two", u"one two", any).empty(), "Only a phrase, and only from words.");

    // What Arabic and Urdu search takes for the same, and what it does not.
    const std::pair<std::u16string_view, std::u16string_view> same[] = {
        {u"مسؤول", u"مسوول"}, {u"قائم", u"قايم"}, {u"آیا", u"ایا"}, {u"ٱلرحمن", u"الرحمن"}, {u"الرَّحْمٰن", u"الرحمن"}, {u"على", u"علي"}, {u"صلاة", u"صلاه"},
        {u"کتابِ خدا", u"کتاب خدا"}, {u"خانۂ خدا", u"خانہ خدا"}, {u"بھی", u"بهی"}, {u"محـــمد", u"محمد"}, {u"می\u200Cخواہم", u"میخواہم"}, {u"ﷲ", u"الله"}, {u"صفحہ ۲۵", u"صفحہ 25"}};
    for (const auto& [page, typed] : same) require(findMatches(page, typed, any).size() == 1 && findMatches(typed, page, any).size() == 1, "The same in Arabic script.");
    const std::pair<std::u16string_view, std::u16string_view> other[] = {
        {u"میں", u"مین"}, {u"ہے", u"ہی"}, {u"سڑک", u"سرک"}, {u"ٹھیک", u"تھیک"}, {u"ضلال", u"ظلال"}, {u"شيء", u"شي ا"}, {u"بے شک", u"بیشک"}, {u"الكتاب", u"كتاب ا"}};
    for (const auto& [page, typed] : other) require(findMatches(page, typed, any).empty(), "Another word in Arabic script.");
    require(atlas::reader::countText(u" one  two \r\n\r\n\u0642\u0627\u0644.") .withSpaces == 12 && atlas::reader::countText(u" one  two \r\n\r\n\u0642\u0627\u0644.").lines == 2, "Lines, and spaces inside them.");
    // Letters of transliteration, Greek and Cyrillic have capitals as well.
    require(findMatches(u"\u1E24ad\u012Bth, \u1E62a\u1E25\u012B\u1E25, \u0100", u"\u1E25ad\u012Bth", any).size() == 1, "Hadith with a dotted capital.");
    require(findMatches(u"\u0100l \u015Aiva \u0391\u0392 \u0416", u"\u0101l", any).size() == 1
                && findMatches(u"\u0391\u0392", u"\u03B1\u03B2", any).size() == 1 && findMatches(u"\u0416", u"\u0436", any).size() == 1,
            "Macrons, Greek and Cyrillic.");
    require(findMatches(u"\u1E24", u"\u1E25", exact).empty(), "Match Case still tells them apart.");
    const auto word = [](std::u16string_view text, std::size_t at) {
        const auto found = atlas::reader::wordAt(text, at);
        return std::u16string{text.substr(found.start, found.length)};
    };
    require(word(u"a well-known don't.", 3) == u"well" && word(u"a well-known don't.", 15) == u"don't", "The word under the pointer.");
    require(word(u"\u0642\u064E\u0627\u0644\u064E \u0647\u0648", 2) == u"\u0642\u064E\u0627\u0644\u064E", "With its harakat.");
    require(word(u"one two", 3).empty() && word(u"one", 9).empty(), "Nothing between words or past the end.");
}

void testSpreads() {
    LayoutSettings settings;
    settings.display = PageDisplay::continuousFacing;
    ViewportLayout layout{uniform(5), settings};
    require(layout.rows().size() == 3, "Five pages in facing mode make three rows.");
    const auto a = layout.pageRect(0);
    const auto b = layout.pageRect(1);
    require(approx(a.y, b.y) && b.x > a.x + a.width, "A spread shows its two pages side by side, left to right.");
    require(layout.pageAt(b.y + 5.0) == 0u, "The current page of a spread is its first page.");
    require(layout.rowOf(1) == 0 && layout.rowOf(2) == 1, "Pages map to their spread.");
    const auto band = layout.pagesInBand(a.y, 10.0);
    require(band && band->first == 0 && band->last == 1, "A band through a spread covers both pages.");

    settings.coverPage = true;
    layout.setSettings(settings);
    require(layout.rows().size() == 3 && layout.rows()[0].first == 0 && layout.rows()[0].last == 0,
            "With a cover page, page 1 stands alone.");
    require(layout.rows()[1].first == 1 && layout.rows()[1].last == 2, "Then pages 2-3 form a spread.");

    settings.coverPage = false;
    settings.rightToLeft = true;
    layout.setSettings(settings);
    require(layout.pageRect(0).x > layout.pageRect(1).x, "Reverse View puts the first page of a spread on the right.");

    settings.rightToLeft = false;
    settings.display = PageDisplay::continuous;
    layout.setSettings(settings);
    const double single = layout.fitWidthZoom(1000.0);
    settings.display = PageDisplay::facing;
    layout.setSettings(settings);
    require(layout.fitWidthZoom(1000.0) < single * 0.6, "Fit width in facing mode fits the whole spread.");
}

void testViewHistory() {
    ViewHistory history;
    require(!history.canGoBack() && !history.canGoForward(), "New history must be empty.");
    history.recordJump({0, 0.0});
    history.recordJump({9, 0.5});
    const ViewPosition at{40, 0.0};
    auto back = history.back(at);
    require(back && back->page == 9 && history.canGoForward(), "Back must return the last place before a jump.");
    auto again = history.back(*back);
    require(again && again->page == 0, "Back twice must reach the first place.");
    auto forward = history.forward(*again);
    require(forward && forward->page == 9, "Forward must undo Back.");
    history.recordJump(*forward);
    require(!history.canGoForward(), "A new jump must clear Forward.");
    ViewHistory dedupe;
    dedupe.recordJump({3, 0.10});
    dedupe.recordJump({3, 0.11});
    require(dedupe.back({50, 0.0}) && !dedupe.canGoBack(), "Nearby positions must collapse into one entry.");
    ViewHistory zoomed;
    zoomed.recordJump({3, 0.10, 0.2, 3.0});
    zoomed.recordJump({3, 0.10, 0.0, 1.0});
    const auto place = zoomed.back({9, 0.0, 0.0, 1.0});
    require(place && place->zoom == 1.0, "The zoom belongs to the place.");
    const auto older = zoomed.back(*place);
    require(older && older->zoom == 3.0 && older->across == 0.2, "The same spot at another zoom is another place.");
    ViewHistory capped;
    for (std::size_t i = 0; i < ViewHistory::kMaxEntries + 20; ++i) capped.recordJump({i, 0.0});
    std::size_t steps = 0;
    ViewPosition cursor{100000, 0.0};
    while (auto p = capped.back(cursor)) { cursor = *p; ++steps; }
    require(steps == ViewHistory::kMaxEntries, "History must be capped.");
}

int main() {
    try {
        testRotationAndSizes();
        testContinuousLayout();
        testBandQueries();
        testFitZoom();
        testScale();
        testPrefetchBudget();
        testPlanning();
        testSchedulerSupersedesStaleWork();
        testCacheBudget();
        testTwoThousandPageMemorySeries();
        testViewHistory();
        testSpreads();
        testTextSearch();
        testTextCaret();
    } catch (const std::exception& error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        return 1;
    }
    std::cout << "viewport tests passed\n";
    return 0;
}
