#ifndef BEAMPSP_UI_THEME_H
#define BEAMPSP_UI_THEME_H

/* Colors (0xAABBGGRR) and layout of the UI, 480x272. */
#define C_BG        0xFF201A17
#define C_PANEL     0xFF302824
#define C_SELECTED  0xFF4A3A30
#define C_ACCENT    0xFF3D8AFF  /* orange, like an IR beam on a camera */
#define C_TEXT      0xFFF2F2F2
#define C_TEXT_SOFT 0xFFC8C2BE
#define C_DIM       0xFF9A928C
#define C_OK        0xFF7AD65C
#define C_WARN      0xFF4DD2FF
#define C_ERROR     0xFF5C5CFF

#define HEADER_H    30
#define LIST_Y      38
#define ROW_H       18
#define LIST_ROWS   9
#define LIST_W      456              /* selection bar width */
#define LIST_RIGHT  456.0f           /* right edge of right-aligned row text */
#define DETAIL_BASE 218              /* baseline of the line under the list */
#define STATUS_BASE 238
#define FOOTER_Y    248

#endif
