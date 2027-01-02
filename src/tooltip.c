/* Skippy-xd
 *
 * Copyright (C) 2004 Hyriand <hyriand@thegraveyard.org>
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 59 Temple Place, Suite 330, Boston, MA  02111-1307  USA
 */

#include "skippy.h"
#include <X11/extensions/shape.h>
#include <math.h>

void
tooltip_destroy(Tooltip *tt)
{
	session_t * const ps = tt->mainwin->ps;

	if(tt->text)
		free(tt->text);
	if(tt->font)
		XftFontClose(ps->dpy, tt->font);
	if(tt->draw)
		XftDrawDestroy(tt->draw);
	if(tt->color.pixel != None)
		XftColorFree(ps->dpy,
		             tt->mainwin->visual,
		             tt->mainwin->colormap,
		             &tt->color);
	if(tt->background.pixel != None)
		XftColorFree(ps->dpy,
		             tt->mainwin->visual,
		             tt->mainwin->colormap,
		             &tt->background);
	if(tt->border.pixel != None)
		XftColorFree(ps->dpy,
		             tt->mainwin->visual,
		             tt->mainwin->colormap,
		             &tt->border);
	if(tt->outline.pixel != None)
		XftColorFree(ps->dpy,
		             tt->mainwin->visual,
		             tt->mainwin->colormap,
		             &tt->outline);
	if (tt->pixels) XFreePixmap(ps->dpy, tt->pixels);
	if(tt->window != None)
		XDestroyWindow(ps->dpy, tt->window);
	
	free(tt);
}

Tooltip *
tooltip_create(MainWin *mw) {
	session_t * const ps = mw->ps;
	const char *tmp;
	long int tmp_l;
	
	Tooltip *tt = allocchk(calloc(1, sizeof(Tooltip)));
	
	tt->mainwin = mw;
	tt->window = None;
	tt->font = 0;
	tt->draw = 0;
	tt->text = 0;
	tt->color.pixel = tt->background.pixel = tt->border.pixel = tt->outline.pixel = None;
	
	{
		XSetWindowAttributes attr = {
			.override_redirect = True,
			.border_pixel = None,
			.background_pixel = None,
			.event_mask = ExposureMask,
			.colormap = mw->colormap,
		};
		
		tt->window = XCreateWindow(ps->dpy,
				ps->o.pseudoTrans ? mw->window : ps->root,
				ps->o.pseudoTrans ? mw->x : 0, ps->o.pseudoTrans ? mw->y : 0,
				1, 1, 0,
				mw->depth, InputOutput, mw->visual,
				CWBorderPixel|CWBackPixel|CWOverrideRedirect|CWEventMask|CWColormap,
				&attr);
	}

	if (!tt->window) {
		printfef(false, "(): WARNING: Couldn't create tooltip window.");
		tooltip_destroy(tt);
		return 0;
	}
	wm_wid_set_info(ps, tt->window, "skippy-xd label", _NET_WM_WINDOW_TYPE_TOOLTIP);

	tmp = ps->o.tooltip_border;
	if(! XftColorAllocName(ps->dpy, mw->visual, mw->colormap, tmp, &tt->border))
	{
		printfef(false, "(): WARNING: Invalid color '%s'.\n", tmp);
		tooltip_destroy(tt);
		return 0;
	}

	tmp = ps->o.tooltip_background;
	if(! XftColorAllocName(ps->dpy, mw->visual, mw->colormap, tmp, &tt->background))
	{
		printfef(false, "(): WARNING: Invalid color '%s'.\n", tmp);
		tooltip_destroy(tt);
		return 0;
	}

	tmp = ps->o.tooltip_backgroundHighlight;
	if(! XftColorAllocName(ps->dpy, mw->visual, mw->colormap, tmp, &tt->backgroundHighlight))
	{
		printfef(false, "(): WARNING: Invalid color '%s'.\n", tmp);
		tooltip_destroy(tt);
		return 0;
	}

	tmp_l = alphaconv(ps->o.tooltip_opacity);
	tt->background.color.alpha = tmp_l;
	tt->backgroundHighlight.color.alpha = tmp_l;
	tt->border.color.alpha = tmp_l;
	
	tmp = ps->o.tooltip_text;
	if(! XftColorAllocName(ps->dpy, mw->visual, mw->colormap, tmp, &tt->color))
	{
		printfef(false, "(): WARNING: Couldn't allocate color '%s'.\n", tmp);
		tooltip_destroy(tt);
		return 0;
	}
	
	tmp = ps->o.tooltip_textOutline;
	if(strcasecmp(tmp, "none") != 0)
	{
		if(! XftColorAllocName(ps->dpy, mw->visual, mw->colormap, tmp, &tt->outline))
		{
			printfef(false, "(): WARNING: Couldn't allocate color '%s'.\n", tmp);
			tooltip_destroy(tt);
			return 0;
		}
	}
	
	tt->draw = XftDrawCreate(ps->dpy, tt->window, mw->visual, mw->colormap);
	if(! tt->draw)
	{
		printfef(false, "(): WARNING: Couldn't create Xft draw surface.\n");
		tooltip_destroy(tt);
		return 0;
	}
	
	if (!mw->label_font)
		mw->label_font = XftFontOpenName(ps->dpy, ps->screen, ps->o.tooltip_font);
	if (mw->label_font)
		tt->font = XftFontCopy(ps->dpy, mw->label_font);
	if(! tt->font)
	{
		printfef(false, "(): WARNING: Couldn't open Xft font.\n");
		tooltip_destroy(tt);
		return 0;
	}
	
	tt->font_height = tt->font->ascent + tt->font->descent;
	
	// Set tooltip window input region to empty to prevent disgusting
	// racing situations
	{
		XserverRegion region = XFixesCreateRegion(ps->dpy, NULL, 0);
		XFixesSetWindowShapeRegion(ps->dpy, tt->window, ShapeInput, 0, 0, region);
		XFixesDestroyRegion(ps->dpy, region);
	}

	return tt;
}

// Use the same pixel-centred curve for the window shape and its inset.
// A real bounding shape also works on opaque, non-composited X11 screens.
enum { LABEL_RADIUS = 7, LABEL_ROWS = 2 * LABEL_RADIUS + 1 };

static int label_rows(Tooltip *tt, int inset, XRectangle *rows)
{
	int w = tt->width - 2*inset, h = tt->height - 2*inset;
	int r = MIN(LABEL_RADIUS - inset, MIN(w,h)/2);
	int n = 0;
	for (int y = 0; y < r; ++y) {
		double dy = r - y - 0.5;
		int x = (int)lround(r - sqrt(r*r - dy*dy));
		rows[n++] = (XRectangle){inset+x, inset+y, w-2*x, 1};
		rows[n++] = (XRectangle){inset+x, inset+h-1-y, w-2*x, 1};
	}
	if (h > 2*r) rows[n++] = (XRectangle){inset, inset+r, w, h-2*r};
	return n;
}

void
tooltip_map(Tooltip *tt, ClientWin *cw, FcChar8 *text, int len)
{
	session_t * const ps = tt->mainwin->ps;
	unsigned int max_width = cw->mini.width * ps->o.tooltip_width;
	FcChar8 *ptr;

	//if (tt->window)
		//XUnmapWindow(ps->dpy, tt->window);
	
	XftTextExtentsUtf8(ps->dpy, tt->font, text, len, &tt->extents);
	
	while (tt->extents.width > max_width && len > 3) {
		ptr = text + len - 1;
		*ptr-- = '\0';
		*ptr-- = '.';
		*ptr-- = '.';
		*ptr-- = '.';
		len--;
		XftTextExtentsUtf8(ps->dpy, tt->font, text, len, &tt->extents);
	}

	tt->width = tt->extents.width + 14;
	tt->height = tt->font_height + 5;
		Pixmap pixels = XCreatePixmap(ps->dpy, tt->window, tt->width, tt->height, tt->mainwin->depth);
	XftDrawChange(tt->draw, pixels);
	if (tt->pixels) XFreePixmap(ps->dpy, tt->pixels);
	tt->pixels = pixels;
	tt->valid = false;
	XResizeWindow(ps->dpy, tt->window, tt->width, tt->height);
	XRectangle shape[LABEL_ROWS];
	int count = label_rows(tt, 0, shape);
	XShapeCombineRectangles(ps->dpy, tt->window, ShapeBounding, 0, 0,
			shape, count, ShapeSet, Unsorted);
	if (!tt->mainwin->animation_buffer) tooltip_move(tt, cw);
	
	if(tt->text)
		free(tt->text);
	
	tt->text = (FcChar8 *)malloc(len);
	memcpy(tt->text, text, len);
	
	tt->text_len = len;
	
	tooltip_draw(tt, ps->o.multiselect ? cw->multiselect : cw->focused);
	if (!tt->mainwin->animation_buffer) mainwin_show_child(tt->mainwin, tt->window);
}

void
tooltip_move(Tooltip *tt, ClientWin *cw) {

	session_t *ps = tt->mainwin->ps;
	int x = ps->o.tooltip_offsetX,
		y = ps->o.tooltip_offsetY;

    x += cw->mini.x + cw->mini.width/2 - tt->width / 2;
    y += cw->mini.y + cw->mini.height;

	x = MIN(MAX(0, x), tt->mainwin->x + tt->mainwin->width - tt->width);
	y = MIN(MAX(0, y), tt->mainwin->y + tt->mainwin->height - tt->height);
	
	// Keep the configured gap unless the next row would cover the label.
	if (cw->paneltype == WINTYPE_WINDOW && ps->o.mode != PROGMODE_PAGING) {
		foreach_dlist (tt->mainwin->clientondesktop) {
			ClientWin *other = iter->data;
			if (other == cw) continue;
			if (x < other->mini.x + (int)other->mini.width &&
					x + (int)tt->width > other->mini.x &&
					y < other->mini.y + (int)other->mini.height &&
					y + (int)tt->height > other->mini.y) {
				y = MAX(cw->mini.y, cw->mini.y + (int)cw->mini.height - (int)tt->height - 5);
				break;
			}
		}
	}
	if (getenv("SKIPPY_TIMING") && cw->mapped)
		fprintf(stderr, "caption %lx bottom=%d top=%d\n", cw->wid_client,
				cw->mini.y + (int)cw->mini.height, y);
	XMoveWindow(tt->mainwin->ps->dpy, tt->window, x, y);
}

void
tooltip_unmap(Tooltip *tt)
{
	XUnmapWindow(tt->mainwin->ps->dpy, tt->window);
	if(tt->text)
		free(tt->text);
	tt->text = 0;
	tt->text_len = 0;
}

void
tooltip_draw(Tooltip *tt, bool focused)
{
	if (!tt || !tt->text || !tt->pixels || (tt->valid && tt->focused == focused))
		return;

	Display *dpy = tt->mainwin->ps->dpy;
	// Never blend translucent text backgrounds over a previous glyph.
	XRenderColor clear = {0};
	XRenderFillRectangle(dpy, PictOpSrc, XftDrawPicture(tt->draw), &clear,
			0, 0, tt->width, tt->height);

	XRectangle inside[LABEL_ROWS];
	int count = label_rows(tt, 1, inside);
	Picture dst = XftDrawPicture(tt->draw);
	XftDrawRect(tt->draw, &tt->border, 0, 0, tt->width, tt->height);
	XRenderFillRectangles(dpy, PictOpSrc, dst, &clear, inside, count);
	XRenderColor *fill = focused ? &tt->backgroundHighlight.color : &tt->background.color;
	XRenderFillRectangles(dpy, PictOpOver, dst, fill, inside, count);

	int base_x = 7;
	int base_y = 1 + tt->extents.y + (tt->font_height - tt->extents.y)/2;

	if (tt->outline.pixel != None) {
		for (int dx = -1; dx <= 1; dx++) {
			for (int dy = -1; dy <= 1; dy++) {
				if (dx == 0 && dy == 0)
					continue;
				XftDrawStringUtf8(tt->draw, &tt->outline, tt->font,
						base_x + dx, base_y + dy,
						tt->text, tt->text_len);
			}
		}
	}

	XftDrawStringUtf8(tt->draw, &tt->color, tt->font,
			base_x, base_y,
			tt->text, tt->text_len);
	tt->valid = true;
	tt->focused = focused;
	XSetWindowBackgroundPixmap(dpy, tt->window, tt->pixels);
	XClearWindow(dpy, tt->window);
}
