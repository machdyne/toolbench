/*
 * Toolbench's tests: a VT100 as Toolbelt's test/vt.h, that also takes any
 * UTF-8 character as one cell (scope's Braille plot, usbhost's typing).
 * Copied from the toolbelt submodule's test/vt.h; that one stays Toolbelt's.
 */
/*
 * Toolbelt tests: a small VT100 screen, enough to check what the full-screen
 * menu draws: cursor moves (CUP), erase (ED 2, EL), SGR (16 and 256
 * colours, bold), the DEC line-drawing set and the cursor's visibility.
 * Anything else it is sent is counted in `bad`, as is a line that runs past
 * the right edge.
 *
 * Erasing the screen leaves cells "unpainted" (bg -2) so a test can see that
 * the menu paints every cell itself.
 */

#ifndef VT_H
#define VT_H

#include <string.h>
#include <stdlib.h>

#define VT_ROWS 24
#define VT_COLS 80

struct vt_cell { char ch; int fg, bg, bold, acs; int cp; };   /* cp: a non-ASCII character's code point, else 0 */

struct vt {
	struct vt_cell c[VT_ROWS][VT_COLS];
	int row, col, wrap;         /* 0-based; wrap: the last column was written */
	int fg, bg, bold, acs;
	int cursor;                 /* shown */
	int bad;                    /* sequences it does not know, runs past the edge */
	int used256, esc_seen;
	int st, np, p[8];           /* parser: 0 text, 1 ESC, 2 CSI, 3 ESC (, 4 CSI ? */
	int u8, u8n;                /* a UTF-8 character: so far, bytes to come */
	int used_utf8;
	int asked;                  /* questions to the terminal (CPR, DA1, DA2) */
};

static void vt_init(struct vt *v) {
	memset(v, 0, sizeof *v);
	for (int r = 0; r < VT_ROWS; r++)
		for (int c = 0; c < VT_COLS; c++) v->c[r][c] = (struct vt_cell){ ' ', -1, -2, 0, 0, 0 };
	v->fg = v->bg = -1;
	v->cursor = 1;
}

static void vt_sgr(struct vt *v) {
	if (!v->np) { v->np = 1; v->p[0] = 0; }
	for (int i = 0; i < v->np; i++) {
		int a = v->p[i];
		if (a == 0) { v->fg = v->bg = -1; v->bold = 0; }
		else if (a == 1) v->bold = 1;
		else if (a == 22) v->bold = 0;
		else if (a == 24 || a == 25) ;           /* underline, blink off */
		else if (a >= 30 && a <= 37) v->fg = a - 30;
		else if (a >= 90 && a <= 97) v->fg = a - 90 + 8;
		else if (a >= 40 && a <= 47) v->bg = a - 40;
		else if (a >= 100 && a <= 107) v->bg = a - 100 + 8;
		else if (a == 39) v->fg = -1;
		else if (a == 49) v->bg = -1;
		else if ((a == 38 || a == 48) && i + 2 < v->np && v->p[i + 1] == 5) {
			if (a == 38) v->fg = v->p[i + 2]; else v->bg = v->p[i + 2];
			v->used256 = 1;
			i += 2;
		} else v->bad++;
	}
}

static void vt_put(struct vt *v, char ch) {
	if (v->wrap) {             /* a character past the right edge */
		v->bad++;
		v->wrap = 0;
		v->col = 0;
		if (v->row < VT_ROWS - 1) v->row++;
	}
	v->c[v->row][v->col] = (struct vt_cell){ ch, v->fg, v->bg, v->bold, v->acs, 0 };
	if (v->col == VT_COLS - 1) v->wrap = 1;
	else v->col++;
}

static void vt_feed(struct vt *v, const char *s) {
	for (; *s; s++) {
		unsigned char ch = (unsigned char)*s;
		switch (v->st) {
		case 0:
			if (ch == 27) { v->st = 1; v->esc_seen = 1; }
			else if (ch == '\r') { v->col = 0; v->wrap = 0; }
			else if (ch == '\n') { if (v->row < VT_ROWS - 1) v->row++; else v->bad++; v->wrap = 0; }
			else if (ch == '\b') { if (v->col) v->col--; v->wrap = 0; }
			else if (ch >= 32 && ch < 127) { if (v->u8n) v->bad++; v->u8n = 0; vt_put(v, (char)ch); }
			else if (ch >= 0xC0 && ch < 0xF8) { v->u8 = ch & (ch >= 0xF0 ? 7 : ch >= 0xE0 ? 15 : 31); v->u8n = ch >= 0xF0 ? 3 : ch >= 0xE0 ? 2 : 1; }
			else if (ch >= 0x80 && ch < 0xC0 && v->u8n) {
				v->u8 = v->u8 << 6 | (ch & 63);
				if (--v->u8n == 0) {
					/* the box-drawing characters the menu uses, as their DEC letters */
					static const int cp[] = { 0x250C, 0x2510, 0x2514, 0x2518, 0x2500, 0x2502, 0x00B7 };
					int k = -1;
					for (int i = 0; i < 7; i++) if (cp[i] == v->u8) k = i;
					if (k < 0 && v->u8 >= 0xA0) {
						/* any other character (scope's Braille plot, usbhost's typing):
						 * one cell, shown as '*' (Braille blank: ' '), its code point kept */
						v->used_utf8 = 1;
						int r = v->row, c = v->col;
						vt_put(v, v->u8 == 0x2800 ? ' ' : '*');
						v->c[r][c].cp = v->u8;
						break;
					}
					if (k < 0) { v->bad++; break; }
					v->used_utf8 = 1;
					int acs = v->acs;
					v->acs = 1;
					vt_put(v, "lkmjqx~"[k]);
					v->acs = acs;
				}
			}
			else v->bad++;
			break;
		case 1:
			if (ch == '[') { v->st = 2; v->np = 0; memset(v->p, 0, sizeof v->p); }
			else if (ch == '(') v->st = 3;
			else { v->bad++; v->st = 0; }
			break;
		case 3:
			if (ch == '0') v->acs = 1;
			else if (ch == 'B') v->acs = 0;
			else v->bad++;
			v->st = 0;
			break;
		case 5:                 /* CSI > ... c: the secondary device attributes, asked */
			if (ch == 'c') v->asked++;
			else if (!(ch >= '0' && ch <= '9') && ch != ';') v->bad++;
			if (ch == 'c' || !((ch >= '0' && ch <= '9') || ch == ';')) v->st = 0;
			break;
		case 2: case 4:
			if (ch == '?' && v->st == 2 && !v->np) { v->st = 4; break; }
			if (ch == '>' && v->st == 2 && !v->np) { v->st = 5; break; }
			if (ch >= '0' && ch <= '9') {
				if (!v->np) v->np = 1;
				v->p[v->np - 1] = v->p[v->np - 1] * 10 + (ch - '0');
				break;
			}
			if (ch == ';') { if (!v->np) v->np = 1; if (v->np < 8) v->np++; break; }
			if (v->st == 4) {
				if (v->np == 1 && v->p[0] == 25 && (ch == 'h' || ch == 'l')) v->cursor = ch == 'h';
				else v->bad++;
			} else if (ch == 'H') {
				int r = v->np >= 1 && v->p[0] ? v->p[0] : 1, c = v->np >= 2 && v->p[1] ? v->p[1] : 1;
				if (r > VT_ROWS || c > VT_COLS) v->bad++;
				v->row = (r > VT_ROWS ? VT_ROWS : r) - 1;
				v->col = (c > VT_COLS ? VT_COLS : c) - 1;
				v->wrap = 0;
			} else if (ch == 'J' && v->np == 1 && v->p[0] == 2) {
				for (int r = 0; r < VT_ROWS; r++)
					for (int c = 0; c < VT_COLS; c++) v->c[r][c] = (struct vt_cell){ ' ', -1, -2, 0, 0, 0 };
			} else if (ch == 'K' && (v->np == 0 || v->p[0] == 0)) {
				for (int c = v->col; c < VT_COLS; c++) v->c[v->row][c] = (struct vt_cell){ ' ', v->fg, v->bg, 0, 0, 0 };
			} else if ((ch == 'n' && v->np == 1 && v->p[0] == 6) || (ch == 'c' && v->np <= 1 && !v->p[0])) {
				v->asked++;     /* the cursor position, the device attributes */
			} else if (ch == 'm') {
				vt_sgr(v);
			} else v->bad++;
			v->st = 0;
			break;
		}
	}
}

/* row r (1-based) as text, line-drawing characters as they are sent (q, x, ...) */
static const char *vt_row(const struct vt *v, int r) {
	static char s[VT_COLS + 1];
	for (int c = 0; c < VT_COLS; c++) s[c] = v->c[r - 1][c].ch;
	s[VT_COLS] = 0;
	return s;
}

static const struct vt_cell *vt_at(const struct vt *v, int r, int c) { return &v->c[r - 1][c - 1]; }

/* cells in row r (1-based) with background bg */
static int vt_count_bg(const struct vt *v, int r, int bg) {
	int n = 0;
	for (int c = 0; c < VT_COLS; c++) n += v->c[r - 1][c].bg == bg;
	return n;
}

/* cells nothing painted since the last erase */
static int vt_unpainted(const struct vt *v) {
	int n = 0;
	for (int r = 0; r < VT_ROWS; r++)
		for (int c = 0; c < VT_COLS; c++) n += v->c[r][c].bg == -2;
	return n;
}

#endif
