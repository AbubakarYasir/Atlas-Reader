#pragma once

// CI diagnostics for the startup font check (ATLAS_FONT_TRACE=1): the first
// time Qt looks up fallback fonts, lists every on-screen text item that holds
// characters beyond ASCII, so the item that made Qt read every installed font
// can be named. Off unless the variable is set; prints only to stderr.

namespace atlas::diagnostics {

void installFontFallbackTrace();

} // namespace atlas::diagnostics
