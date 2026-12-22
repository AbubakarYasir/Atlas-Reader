#include "app/platform/ShortcutKeys.h"

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace atlas::app {

QStringList shortcutKeys(const QString& sequence, [[maybe_unused]] void* layout) {
    QStringList keys{sequence};
#ifdef Q_OS_WIN
    if (sequence.isEmpty()) return keys;
    const QChar sign = sequence.back();
    const QStringView before = QStringView{sequence}.chopped(1);
    if (!before.isEmpty() && !before.endsWith(u'+')) return keys; // F3, Home, Num+
    const UINT key = sign >= u'A' && sign <= u'Z' ? sign.unicode()
        : sign == u'=' ? VK_OEM_PLUS : sign == u'-' ? VK_OEM_MINUS : 0;
    if (key == 0) return keys;
    const auto keyboard = static_cast<HKL>(layout);
    const BYTE nothingHeld[256]{};
    wchar_t typed[8]{};
    // 4: leave the state of the keyboard alone, so an accent being typed is not lost.
    const int count = ToUnicodeEx(key, MapVirtualKeyExW(key, MAPVK_VK_TO_VSC, keyboard), nothingHeld, typed, 8, 4, keyboard);
    const QChar own = QChar{typed[0]}.toUpper();
    if (count == 1 && own.unicode() > 0x7f) keys.append(before + own);
#endif
    return keys;
}

} // namespace atlas::app
