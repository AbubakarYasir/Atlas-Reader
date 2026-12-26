# Icons

Outline icons from **Fluent UI System Icons** (Microsoft, MIT licence; see [LICENSE.txt](LICENSE.txt)), 20 px "regular" style, plus `star_filled.svg` (20 px "filled").

- Source: <https://github.com/microsoft/fluentui-system-icons>
- Pinned commit: `9eb184e96268d3293462f9d9d19225b4c7b07774` (fetched 2026-11-01), path `assets/<Name>/SVG/ic_fluent_<name>_20_regular.svg`, renamed to `<name>.svg`.
- Files are unmodified. They are tinted at runtime through the control's `icon.color`, so one file serves every theme.
- N5.3 added `bookmark_add`, `delete`, `edit`, `eye` and `eye_off` from the same commit for the Bookmarks panel, then `signature`, `arrow_undo` and `arrow_redo` for the Signatures panel and the Quick Access Undo/Redo, and `save` (N5.4) for Quick Access Save.
- N6 added the comment tools and panel icons from the same commit: `arrow_reply`, `arrow_sort`, `arrow_up_right`, `color_fill`, `comment`, `comment_multiple`, `cut`, `eraser`, `filter`, `highlight`, `inking_tool`, `lasso`, `line`, `note`, `oval`, `pen`, `rectangle_landscape`, `select_object`, `shapes`, `text_strikethrough`, `text_t`, `text_underline` and `textbox`.
- N6 then added `align_*` (six), `arrow_autofit_height`, `arrow_collapse_all`, `arrow_expand_all`, `arrow_import`, `arrow_next`, `arrow_previous`, `cloud`, `data_line`, `lock_open`, `pentagon`, `text_align_*` (four), `text_bold`, `text_italic` and `tooltip_quote` for the new comment tools and the Comments panel.
- N6 also added `my_location` (Find Current Bookmark), `eyedropper` (a colour from the page), `ruler` (Reading Ruler), `arrow_bidirectional_up_down` (Lock Vertical Scrolling), `text_indent_increase` and `text_indent_decrease` (the level of a bookmark).
- N6 also added `send`, `group`, `group_dismiss`, `shape_union` (Combine Drawings), `align_space_evenly_*` (two) and `text_direction_horizontal_*` (two).
- `arc.svg`, `text_insert.svg` and `text_replace.svg` are drawn for Atlas in the same line, because the family has none of them.
- N6 also added `keyboard` (Keyboard Shortcuts) and `local_language` (the language rows of the command search).
- One file is changed: `text_underline_squiggly.svg` is `text_underline` with a wavy line in place of the straight one, because the family has no icon for a squiggly underline.
- Add a new icon only from the same pinned commit (or update the pin for all of them) and list why in the CHANGELOG. Do not mix icon families.
