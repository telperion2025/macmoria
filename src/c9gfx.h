/*
 * c9gfx.h - tile and text screen for Umoria, after the C900 hi-res
 * display: 1024 x 800, one bit per pixel. Layout:
 *   map      24 x 19 tiles of 16x16 art drawn at 2x (768 x 608 pixels)
 *   panel    30 text columns at x = 784, 30 rows of 20 pixels
 *   messages 128 text columns under the map, 9 rows of 20 pixels
 *   page     instead of the map, an 80 x 24 text page (menus, stores,
 *            the character sheet), rows 24 pixels apart
 * The desktop build adds a toolbar strip under the C900 screen
 * (see gui.c) and shows the whole canvas in an SDL2 window.
 *
 * Copyright (C) 2026; GPL-3.0-or-later, like the Umoria sources.
 */
#ifndef C9GFX_H
#define C9GFX_H

#define GX_MAPW		24
#define GX_MAPH		19
#define GX_PCOLS	30
#define GX_PROWS	30
#define GX_MCOLS	128
#define GX_MROWS	9
#define GX_PGCOLS	80
#define GX_PGROWS	24
#define GX_INVERSE	0x80	/* or into a text char for inverse video */

/* the C900 screen geometry, in canvas pixels */
#define GX_W		1024
#define GX_C900_H	800
#define GX_BAR_H	80	/* desktop toolbar under the C900 screen */
#define GX_H		(GX_C900_H + GX_BAR_H)
#define GX_TILE		32	/* map tile size on screen */
#define GX_MAP_PX_H	(GX_MAPH * GX_TILE)	/* 608 */
#define GX_PANEL_X	784
#define GX_PANEL_Y	8
#define GX_MSG_Y	(GX_MAP_PX_H + 12)	/* 620 */
#define GX_ROW_PITCH	20
#define GX_PG_X		64
#define GX_PG_Y		16
#define GX_PG_PITCH	24

/* the C900 interface, unchanged */
int gx_open(void);
void gx_close(void);
void gx_tile(int x, int y, int tile);
void gx_panel(int row, int col, const char *s);
void gx_msg(int row, int col, const char *s);
void gx_clrpanel(void);
void gx_clrmsg(void);
void gx_flush(void);
void gx_redraw(void);
void gx_page(int on);
void gx_ptext(int row, int col, const char *s);

/* desktop additions: drawing on the canvas, for the GUI overlay */
void gx_fill(int x, int y, int w, int h, int v);
void gx_xor(int x, int y, int w, int h);
void gx_frame(int x, int y, int w, int h);
void gx_text(int x, int y, const char *s, int inverse);
void gx_toggle_fullscreen(void);
void gx_present(void);
int gx_save(const char *path);	/* PGM of the canvas, for tests */		/* repaint canvas + overlay, no game change */

#endif
