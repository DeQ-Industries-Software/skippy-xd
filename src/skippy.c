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
#include <errno.h>
#include <X11/Xlib-xcb.h>
#include <locale.h>
#include <getopt.h>
#include <strings.h>
#include <limits.h>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>
#include <libgen.h>
#include <dirent.h>
#include <regex.h>
#include <X11/extensions/Xpresent.h>

bool debuglog = false;

enum pipe_cmd_t {
	PIPECMD_EXIT_DAEMON = 1,
	PIPECMD_SWITCH = 4,
	PIPECMD_EXPOSE = 8,
	PIPECMD_PAGING = 16,
	PIPECMD_PREV = 32,
	PIPECMD_NEXT = 64,
	PIPECMD_MULTI_BYTE = 128,
};

enum pipe_param_t {
	PIPEPRM_RELOAD_CONFIG_PATH = 1,
	PIPEPRM_RELOAD_CONFIG = 2,
	PIPEPRM_MULTI_SELECT = 4,
	PIPEPRM_WM_CLASS = 8,
	PIPEPRM_WM_TITLE = 16,
	PIPEPRM_WM_STATUS = 32,
	PIPEPRM_DESKTOPS = 64,
	PIPEPRM_PIVOTING = 128,
};

session_t *ps_g = NULL;

Picture XRoundedRectMask(session_t *ps,
		int w, int h,
		int radius,
		Pixmap *out_pix)
{
	/* Create 8-bit alpha pixmap */
	Pixmap pm = XCreatePixmap(ps->dpy, RootWindow(ps->dpy, ps->screen), w, h, 8);

	/* Clear to alpha = 0 */
	XGCValues gcv;
	gcv.foreground = 0; /* transparent */
	GC gc = XCreateGC(ps->dpy, pm, GCForeground, &gcv);
	XFillRectangle(ps->dpy, pm, gc, 0, 0, w, h);

	/* Set drawing alpha = 255 */
	gcv.foreground = 0xFF;
	XChangeGC(ps->dpy, gc, GCForeground, &gcv);

	int dia = radius * 2;
    if (radius > 0) {
		XFillArc(ps->dpy, pm, gc, 0,       0,       dia, dia,  90*64, 90*64);
		XFillArc(ps->dpy, pm, gc, w - dia, 0,       dia, dia,   0*64, 90*64);
		XFillArc(ps->dpy, pm, gc, w - dia, h - dia, dia, dia, 270*64, 90*64);
		XFillArc(ps->dpy, pm, gc, 0,       h - dia, dia, dia, 180*64, 90*64);
	}
	XFillRectangle(ps->dpy, pm, gc, radius, 0,          w - 2*radius, radius);
	XFillRectangle(ps->dpy, pm, gc, radius, h - radius, w - 2*radius, radius);
	XFillRectangle(ps->dpy, pm, gc, 0,       radius,    w, h - 2*radius);

	XFreeGC(ps->dpy, gc);

	XRenderPictFormat *fmt = XRenderFindStandardFormat(ps->dpy, PictStandardA8);
	Picture mask = XRenderCreatePicture(ps->dpy, pm, fmt, 0, NULL);

	if (out_pix) *out_pix = pm;
	else XFreePixmap(ps->dpy, pm);

	return mask;
}

void XRoundedRectComposite(session_t *ps,
		Picture src,
		Picture dst,
		int src_x, int src_y,
		int dst_x, int dst_y,
		int w, int h,
		int radius)
{
	if (radius == 0)
		return XRenderComposite(ps->dpy,
				PictOpSrc, src,
				None, dst,
				src_x, src_y,
				0, 0,
				dst_x, dst_y,
				w, h);

	Pixmap pm;
	Picture mask = XRoundedRectMask(ps, w, h, radius, &pm);

	XRenderComposite(ps->dpy, PictOpOver,
			src, mask, dst,
			src_x, src_y, 0, 0, dst_x, dst_y, w, h);

    XRenderFreePicture(ps->dpy, mask);
    XFreePixmap(ps->dpy, pm);
}

/**
 * @brief Parse a string representation of enum cliop.
 */
static bool
parse_cliop(session_t *ps, const char *str, enum cliop *dest) {
	static const char * const STRS_CLIENTOP[] = {
		[	CLIENTOP_NO					] = "no",
		[	CLIENTOP_FOCUS				] = "focus",
		[	CLIENTOP_ICONIFY			] = "iconify",
		[	CLIENTOP_SHADE_EWMH			] = "shade-ewmh",
		[	CLIENTOP_CLOSE_ICCCM		] = "close-icccm",
		[	CLIENTOP_CLOSE_EWMH			] = "close-ewmh",
		[	CLIENTOP_DESTROY			] = "destroy",
		[	CLIENTOP_PREV				] = "keysPrev",
		[	CLIENTOP_NEXT				] = "keysNext",
	};
	for (int i = 0; i < sizeof(STRS_CLIENTOP) / sizeof(STRS_CLIENTOP[0]); ++i)
		if (!strcmp(STRS_CLIENTOP[i], str)) {
			*dest = i;
			return true;
		}

	printfef(true, "() (\"%s\"): Unrecognized operation.", str);
	return false;
}

/**
 * @brief Parse a string representation of enum align.
 */
static int
parse_align(session_t *ps, const char *str, enum align *dest) {
	static const char * const STRS_ALIGN[] = {
		[ ALIGN_LEFT  ] = "left",
		[ ALIGN_MID   ] = "mid",
		[ ALIGN_RIGHT ] = "right",
	};
	for (int i = 0; i < CARR_LEN(STRS_ALIGN); ++i)
		if (str_startswithword(str, STRS_ALIGN[i])) {
			*dest = i;
			return strlen(STRS_ALIGN[i]);
		}

	printfef(true, "() (\"%s\"): Unrecognized operation.", str);
	return 0;
}

/**
 * @brief Parse a string representation of enum align.
 */
static int
parse_alignv(session_t *ps, const char *str, enum align *dest) {
	static const char * const STRS_ALIGN[] = {
		[ ALIGN_LEFT  ] = "top",
		[ ALIGN_MID   ] = "mid",
		[ ALIGN_RIGHT ] = "bottom",
	};
	for (int i = 0; i < CARR_LEN(STRS_ALIGN); ++i)
		if (str_startswithword(str, STRS_ALIGN[i])) {
			*dest = i;
			return strlen(STRS_ALIGN[i]);
		}

	printfef(true, "() (\"%s\"): Unrecognized operation.", str);
	return 0;
}

/**
 * @brief Parse a string representation of picture positioning mode.
 */
static int
parse_pict_posp_mode(session_t *ps, const char *str, enum pict_posp_mode *dest) {
	static const char * const STRS_PICTPOSP[] = {
		[ PICTPOSP_ORIG			] = "orig",
		[ PICTPOSP_SCALE		] = "scale",
		[ PICTPOSP_SCALEK		] = "scalek",
		[ PICTPOSP_SCALEE		] = "scalee",
		[ PICTPOSP_SCALEEK		] = "scaleek",
		[ PICTPOSP_TILE	 		] = "tile",
	};
	for (int i = 0; i < CARR_LEN(STRS_PICTPOSP); ++i)
		if (str_startswithword(str, STRS_PICTPOSP[i])) {
			*dest = i;
			return strlen(STRS_PICTPOSP[i]);
		}

	printfef(true, "() (\"%s\"): Unrecognized operation.", str);
	return 0;
}

static inline int
parse_color_sub(const char *s, unsigned short *dest) {
	static const int SEG = 2;

	char *endptr = NULL;
	long v = 0L;
	char *s2 = mstrncpy(s, SEG);
	v = strtol(s2, &endptr, 16);
	int ret = 0;
	if (endptr && s2 + strlen(s2) == endptr)
		ret = endptr - s2;
	free(s2);
	if (!ret) return ret;
	*dest = (double) v / 0xff * 0xffff;
	return ret;
}

/**
 * @brief Parse an option string into XRenderColor.
 */
static int
parse_color(session_t *ps, const char *s, XRenderColor *pc) {
	const char * const sorig = s;
	static const struct {
		const char *name;
		XRenderColor c;
	} PREDEF_COLORS[] = {
		{ "black", { 0x0000, 0x0000, 0x0000, 0xFFFF } },
		{ "red", { 0xffff, 0x0000, 0x0000, 0xFFFF } },
	};

	// Predefined color names
	for (int i = 0; i < CARR_LEN(PREDEF_COLORS); ++i)
		if (str_startswithwordi(s, PREDEF_COLORS[i].name)) {
			*pc = PREDEF_COLORS[i].c;
			return strlen(PREDEF_COLORS[i].name);
		}

	// RRGGBBAA color
	if ('#' == s[0]) {
		++s;
		int next = 0;
		if (!((next = parse_color_sub(s, &pc->red))
					&& (next = parse_color_sub((s += next), &pc->green))
					&& (next = parse_color_sub((s += next), &pc->blue)))) {
			printfef(true, "() (\"%s\"): Failed to read color segment.", s);
			return 0;
		}
		if (!(next = parse_color_sub((s += next), &pc->alpha)))
			pc->alpha = 0xffff;
		s += next;
		return s - sorig;
	}

	printfef(true, "(\"%s\"): Unrecognized color format.", s);
	return 0;
}

/**
 * @brief Parse a size string.
 */
static int
parse_size(const char *s, int *px, int *py) {
	const char * const sorig = s;
	long val = 0L;
	char *endptr = NULL;
	bool hasdata = false;

#define T_NEXTFIELD() do { \
	hasdata = true; \
	if (isspace0(*s)) goto parse_size_end; \
} while(0)

	// Parse width
	// Must be base 10, because "0x0..." may appear
	val = strtol(s, &endptr, 10);
	if (endptr && s != endptr) {
		*px = val;
		assert(*px >= 0);
		s = endptr;
		T_NEXTFIELD();
	}

	// Parse height
	if ('x' == *s) {
		++s;
		val = strtol(s, &endptr, 10);
		if (endptr && s != endptr) {
			*py = val;
			if (*py < 0) {
				printfef(true, "() (\"%s\"): Invalid height.", s);
				return 0;
			}
			s = endptr;
		}
		T_NEXTFIELD();
	}

#undef T_NEXTFIELD

	if (!hasdata)
		return 0;

	if (!isspace0(*s)) {
		printfef(true, "() (\"%s\"): Trailing characters.", s);
		return 0;
	}

parse_size_end:
	return s - sorig;
}

/**
 * @brief Parse an image specification.
 */
static bool
parse_pictspec(session_t *ps, const char *s, pictspec_t *dest) {
#define T_NEXTFIELD() do { \
	s += next; \
	while (isspace(*s)) ++s; \
	if (!*s) goto parse_pictspec_end; \
} while (0)

	int next = 0;
	T_NEXTFIELD();
	if (!(next = parse_size(s, &dest->twidth, &dest->theight)))
		dest->twidth = dest->theight = 0;
	T_NEXTFIELD();
	if (!(next = parse_pict_posp_mode(ps, s, &dest->mode)))
		dest->mode = PICTPOSP_ORIG;
	T_NEXTFIELD();
	if (!(next = parse_alignv(ps, s, &dest->valg))) {
		dest->valg = ALIGN_LEFT;
		// set next increment to next space separated word
		while (!isspace(*(s + next)))
			next++;
		while (isspace(*(s + next)))
			next++;
	}
	T_NEXTFIELD();
	if (!(next = parse_align(ps, s, &dest->alg))) {
		dest->alg = ALIGN_LEFT;
		// set next increment to next space separated word
		while (!isspace(*(s + next)))
			next++;
		while (isspace(*(s + next)))
			next++;
	}
	T_NEXTFIELD();
	if (*s == '#') {
		next = parse_color(ps, s, &dest->c);
		T_NEXTFIELD();
	}
	if (*s)
		dest->path = mstrdup(s);
#undef T_NEXTFIELD

parse_pictspec_end:
	return true;
}

static inline const char *
ev_dumpstr_type(const XEvent *ev) {
	switch (ev->type) {
		CASESTRRET(KeyPress);
		CASESTRRET(KeyRelease);
		CASESTRRET(ButtonPress);
		CASESTRRET(ButtonRelease);
		CASESTRRET(MotionNotify);
		CASESTRRET(EnterNotify);
		CASESTRRET(LeaveNotify);
		CASESTRRET(FocusIn);
		CASESTRRET(FocusOut);
		CASESTRRET(KeymapNotify);
		CASESTRRET(Expose);
		CASESTRRET(GraphicsExpose);
		CASESTRRET(NoExpose);
		CASESTRRET(CirculateRequest);
		CASESTRRET(ConfigureRequest);
		CASESTRRET(MapRequest);
		CASESTRRET(ResizeRequest);
		CASESTRRET(CirculateNotify);
		CASESTRRET(ConfigureNotify);
		CASESTRRET(CreateNotify);
		CASESTRRET(DestroyNotify);
		CASESTRRET(GravityNotify);
		CASESTRRET(MapNotify);
		CASESTRRET(MappingNotify);
		CASESTRRET(ReparentNotify);
		CASESTRRET(UnmapNotify);
		CASESTRRET(VisibilityNotify);
		CASESTRRET(ColormapNotify);
		CASESTRRET(ClientMessage);
		CASESTRRET(PropertyNotify);
		CASESTRRET(SelectionClear);
		CASESTRRET(SelectionNotify);
		CASESTRRET(SelectionRequest);
	}

	return "Unknown";
}

static inline Window
ev_window(session_t *ps, const XEvent *ev) {
#define T_SETWID(type, ele) case type: return ev->ele.window
	switch (ev->type) {
		case KeyPress:
		T_SETWID(KeyRelease, xkey);
		case ButtonPress:
		T_SETWID(ButtonRelease, xbutton);
		T_SETWID(MotionNotify, xmotion);
		case EnterNotify:
		T_SETWID(LeaveNotify, xcrossing);
		case FocusIn:
		T_SETWID(FocusOut, xfocus);
		T_SETWID(KeymapNotify, xkeymap);
		T_SETWID(Expose, xexpose);
		case GraphicsExpose: return ev->xgraphicsexpose.drawable;
		case NoExpose: return ev->xnoexpose.drawable;
		T_SETWID(CirculateNotify, xcirculate);
		T_SETWID(ConfigureNotify, xconfigure);
		T_SETWID(CreateNotify, xcreatewindow);
		T_SETWID(DestroyNotify, xdestroywindow);
		T_SETWID(GravityNotify, xgravity);
		T_SETWID(MapNotify, xmap);
		T_SETWID(MappingNotify, xmapping);
		T_SETWID(ReparentNotify, xreparent);
		T_SETWID(UnmapNotify, xunmap);
		T_SETWID(VisibilityNotify, xvisibility);
		T_SETWID(ColormapNotify, xcolormap);
		T_SETWID(ClientMessage, xclient);
		T_SETWID(PropertyNotify, xproperty);
		T_SETWID(SelectionClear, xselectionclear);
		case SelectionNotify: return ev->xselection.requestor;
	}
#undef T_SETWID
	if (ps->xinfo.damage_ev_base + XDamageNotify == ev->type)
	  return ((XDamageNotifyEvent *) ev)->drawable;

	printfef(false, "(): Failed to find window for event type %d. Troubles ahead.",
			ev->type);

	return ev->xany.window;
}

static inline void
ev_dump(session_t *ps, const MainWin *mw, const XEvent *ev) {
	if (!ev || (ps->xinfo.damage_ev_base + XDamageNotify) == ev->type) return;
	// if (MotionNotify == ev->type) return;

	const char *name = ev_dumpstr_type(ev);

	Window wid = ev_window(ps, ev);
	const char *wextra = "";
	if (ps->root == wid) wextra = "(Root)";
	if (mw && mw->window == wid) wextra = "(Main)";

	print_timestamp(ps);
	printfdf(false, "(): Event %-13.13s wid %#010lx %s", name, wid, wextra);
}

static char *
DaemonToClientPipeName(session_t *ps, pid_t pid) {
	int pipeStrLen = strlen(ps->o.pipePath2) + 1 +10 + 1;
	char* daemon2client_pipe = malloc(pipeStrLen);
	sprintf(daemon2client_pipe, "%s-%010i", ps->o.pipePath2, pid);
	return daemon2client_pipe;
}

static void returnToClient(session_t *ps, pid_t pid, char *pipe_return)
{
	char *daemon2clientpipe = DaemonToClientPipeName(ps, pid);
	int fd = open(daemon2clientpipe, O_WRONLY | O_NONBLOCK);
	int bytes_written = write(fd, pipe_return, strlen(pipe_return));
	if (bytes_written < strlen(pipe_return)) {
		printfef(true, "(): daemon-to-client packet incomplete!");
	}
	close(fd);
	free(daemon2clientpipe);
}

static inline bool
open_pipe(session_t *ps, struct pollfd *r_fd) {
	if (ps->fd_pipe >= 0) {
		close(ps->fd_pipe);
		ps->fd_pipe = -1;
		if (r_fd)
			r_fd[1].fd = ps->fd_pipe;
	}
	ps->fd_pipe = open(ps->o.pipePath, O_RDONLY | O_NONBLOCK);
	if (ps->fd_pipe >= 0) {
		if (r_fd)
			r_fd[1].fd = ps->fd_pipe;
		return true;
	}
	else {
		printfef(true, "(): Failed to open pipe \"%s\": %d", ps->o.pipePath, errno);
		perror("open");
	}

	return false;
}

static inline int
read_pipe(session_t *ps, struct pollfd *r_fd, char *piped_input) {
	int read_ret = read(ps->fd_pipe, piped_input, BUF_LEN);
	if (0 == read_ret) {
		printfef(true, "(): EOF reached on pipe \"%s\".", ps->o.pipePath);
		open_pipe(ps, r_fd);
	}
	else if (-1 == read_ret) {
		if (EAGAIN != errno)
			printfef(true, "(): Reading pipe \"%s\" failed: %d", ps->o.pipePath, errno);
		//exit(1);
	}

	return read_ret;
}

static void
flush_clients(session_t *ps) {
	// most if not all function calls in this function is POSIX only,
	// which is fair enough

	char *fullname = strdup(ps->o.pipePath2);
	char *dirpath = dirname(fullname);
	printfdf(false, "(): looking for client pipes in %s", dirpath);

	DIR *dirp = opendir(dirpath);
	if (dirp == NULL) {
		printfef(false, "Unable to read %s", dirpath);
		return;
	}

	regex_t regex;
	regcomp(&regex, ps->o.pipePath2, REG_EXTENDED);

	struct dirent* dr;
	while ((dr = readdir(dirp)))
	{
		if (dr->d_type == DT_FIFO) {
			char pipePath[strlen(dirpath) + 1 + strlen(dr->d_name) + 1];
			sprintf(pipePath, "%s/%s", dirpath, dr->d_name);
			if (regexec(&regex, pipePath, 0, NULL, 0) == 0) {
				printfdf(false, "(): flushing client pipe %s", pipePath);
				int fd = open(pipePath, O_WRONLY | O_NONBLOCK);
				int pipe_return = -1;
				int bytes_written = write(fd, &pipe_return, sizeof(int));
				if (bytes_written < sizeof(int)) {
					printfef(true, "(): cannot flush client pipe %s", pipePath);
				}
				close(fd);
			}
		}
	}
	closedir(dirp);
	regfree(&regex);
	free(fullname);
}

static void
send_string_command_to_daemon_via_fifo(
		const char *pipePath, char* command) {
	{
		int access_ret = 0;
		if ((access_ret = access(pipePath, W_OK))) {
			printfef(true, "(): Failed to access() pipe \"%s\": %d", pipePath, access_ret);
			perror("access");
			exit(1);
		}
	}

	// reserve space for first char and null terminator
	int command_len = strlen(command) + 2 + 10;
	if (command_len > BUF_LEN) {
		printfef(true, "(): attempting to send %d character commands, exceeding %d limit",
				command_len, BUF_LEN);
		exit(1);
	}
	printfdf(false, "(): sending string command to pipe of length %d", command_len);

	char final_cmd[command_len];
	sprintf(final_cmd, "%010i%c%s", getpid(), (char)strlen(command), command);
	printfdf(false, "(): string command: %s", final_cmd);

	int fp = open(pipePath, O_WRONLY);
	int bytes_written = write(fp, final_cmd, command_len);
	if (bytes_written < strlen(command))
		printfef(true, "(): incomplete command sent!");
	close(fp);
}

static void
send_command_to_daemon_via_fifo(char command, const char *pipePath) {
	// single character command is NOT NULL terminated
	char str[2];
	sprintf(str, "%c", command);
	send_string_command_to_daemon_via_fifo(pipePath, str);
}

static char*
receive_string_in_daemon_via_fifo(session_t *ps, struct pollfd *r_fd,
		int *pcmdlen) {
	char buffer[BUF_LEN];
	int ret_read = read_pipe(ps, r_fd, &buffer[0]);

	char cmdlen = 0;
	if (ret_read < 1 || (cmdlen = buffer[10]+2+10) > ret_read) {
		printfef(true, "(): stubbed command received");
		*pcmdlen = 0;
		return NULL;
	}

	*pcmdlen = ret_read;
	char *pbuffer = malloc(ret_read);
	memcpy(pbuffer, buffer, ret_read);
	return pbuffer;
}

static char
read_fifo_command(char *buffer, int cmdlen, int *increment,
		pid_t *pid, char *nparams, char **param, char ***str) {
	char pidbuffer[11];
	memcpy(pidbuffer, buffer, 10);
	pidbuffer[10] = '\0';
	*pid = atoi(pidbuffer);

	char *pbuffer = &buffer[11];
	char master_command = pbuffer[0];

	if ((master_command & PIPECMD_MULTI_BYTE) == 0) {
		printfdf(false, "(): received single byte command %d", master_command);
		*nparams = 0;
		param = NULL;
		str = NULL;
		*increment = 11 + 2;
	}
	else {
		if (cmdlen <= 1) {
			printfef(true, "(): multi-byte command stubbed");
			exit(1);
		}

		*nparams = pbuffer[1];
		printfdf(false, "(): received multi-byte command %d of %d parameters",
				master_command, *nparams);
		*param = malloc(*nparams * sizeof(char*));
		*str = malloc(*nparams * sizeof(char*));

		int k=2;
		*increment = 12 + 2;
		for (int i=0; i < *nparams; i++) {
			(*param)[i] = pbuffer[k];
			k++;
			(*increment)++;

			char nchar = pbuffer[k];
			printfdf(false, "(): parameter %d takes %d bytes...",
					(*param)[i], nchar);
			k++;
			(*increment)++;

			(*str)[i] = malloc(nchar+1);
			strncpy((*str)[i], pbuffer + k, nchar);
			(*str)[i][(int)nchar] = '\0';
			k += nchar;
			(*increment) += nchar;

			printfdf(false, "(): received parameter %d%s", (*param)[i], (*str)[i]);
		}
	}

	return master_command;
}

static inline void
exit_daemon(const char *pipePath) {
	printfdf(false, "(): Killing daemon...");
	send_command_to_daemon_via_fifo(PIPECMD_EXIT_DAEMON, pipePath);
}

static void
activate_via_fifo(session_t *ps, const char *pipePath) {
	char master_command = 0;
	if (ps->o.mode == PROGMODE_SWITCH)
		master_command |= PIPECMD_SWITCH;
	if (ps->o.mode == PROGMODE_EXPOSE)
		master_command |= PIPECMD_EXPOSE;
	if (ps->o.mode == PROGMODE_PAGING)
		master_command |= PIPECMD_PAGING;

	if (ps->o.focus_initial > 0)
		master_command |= PIPECMD_NEXT;
	else if (ps->o.focus_initial < 0)
		master_command |= PIPECMD_PREV;

	char command[BUF_LEN*2];
	char nparams = ps->o.multiselect
		+ (ps->o.wm_class != NULL) + (ps->o.wm_title != NULL)
		+ (ps->o.wm_status != NULL)
		+ (ps->o.desktops != NULL)
		+ (ps->o.pivotkey != 0);
	if (ps->o.config_reload_path || ps->o.config_reload)
		nparams++;

	int cmd_len = 1;
	if (nparams > 0) {
		master_command |= PIPECMD_MULTI_BYTE;
		sprintf(command, "%c%c", master_command, nparams);
		cmd_len++;
	}
	else
		sprintf(command, "%c", master_command);

	if (ps->o.config_reload_path) {
		printfef(true, "(): loading new config file path \"%s\"", ps->o.config_path);
		cmd_len += 1+1+strlen(ps->o.config_path)+1;
		char cfg_cmd[1+1+strlen(ps->o.config_path)+1];
		sprintf(cfg_cmd, "%c%c%s",
				PIPEPRM_RELOAD_CONFIG_PATH,
				(char)strlen(ps->o.config_path), ps->o.config_path);
		strcat(command, cfg_cmd);
	}
	else if (ps->o.config_reload) {
		printfef(true, "(): reloading existing config file");
		cmd_len += 2;
		char cfg_cmd[2];
		sprintf(cfg_cmd, "%c", PIPEPRM_RELOAD_CONFIG);
		strcat(command, cfg_cmd);
	}

	if (ps->o.multiselect) {
		cmd_len += 2;
		char pivot_cmd[2];
		sprintf(pivot_cmd, "%c", PIPEPRM_MULTI_SELECT);
		strcat(command, pivot_cmd);
	}

	if (ps->o.wm_class) {
		cmd_len += 1+1+strlen(ps->o.wm_class)+1;
		char wm_cmd[1+1+strlen(ps->o.wm_class)+1];
		sprintf(wm_cmd, "%c%c%s",
				PIPEPRM_WM_CLASS, (char)strlen(ps->o.wm_class), ps->o.wm_class);
		strcat(command, wm_cmd);
	}

	if (ps->o.wm_title) {
		cmd_len += 1+1+strlen(ps->o.wm_title)+1;
		char wm_cmd[1+1+strlen(ps->o.wm_title)+1];
		sprintf(wm_cmd, "%c%c%s",
				PIPEPRM_WM_TITLE, (char)strlen(ps->o.wm_title), ps->o.wm_title);
		strcat(command, wm_cmd);
	}

	if (ps->o.wm_status) {
		cmd_len += 1+1+strlen(ps->o.wm_status)+1;
		char status[1+1+strlen(ps->o.wm_status)+1];
		sprintf(status, "%c%c%s",
				PIPEPRM_WM_STATUS, (char)strlen(ps->o.wm_status), ps->o.wm_status);
		strcat(command, status);
	}

	if (ps->o.desktops) {
		cmd_len += 1+1+strlen(ps->o.desktops)+1;
		char wm_cmd[1+1+strlen(ps->o.desktops)+1];
		sprintf(wm_cmd, "%c%c%s",
				PIPEPRM_DESKTOPS, (char)strlen(ps->o.desktops), ps->o.desktops);
		strcat(command, wm_cmd);
	}

	if (ps->o.pivotkey) {
		char pivot_cmd[4];
		sprintf(pivot_cmd, "%c%c%c", PIPEPRM_PIVOTING, 1, ps->o.pivotkey);
		strcat(command, pivot_cmd);
		cmd_len += 4;
	}

	if (cmd_len > BUF_LEN) {
		printfef(true, "(): attempting to send %d character commands, exceeding %d limit",
				cmd_len, BUF_LEN);
		exit(1);
	}
	send_string_command_to_daemon_via_fifo(pipePath, command);
}

static long launch_us;
static bool preparing_click;
static long click_ready_us;
// Never map or raise anything until the mouse listener confirms the click.
static void check_click(bool wait) {
    if (!preparing_click) return;
    struct pollfd fd = { .fd=7, .events=POLLIN };
    if (!wait && poll(&fd,1,0)==0) return;
    char decision;
    if (read(7,&decision,1)!=1 || decision!='y') _exit(0);
    close(7);
    preparing_click=false;
}
static long frame_us(void)
{
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return ts.tv_sec * 1000000L + ts.tv_nsec / 1000;
}

static Bool is_completion(Display *d, XEvent *ev, XPointer arg)
{
	MainWin *mw = (MainWin *)arg;
	return ev->type == GenericEvent && ev->xcookie.extension == mw->present_opcode
		&& ev->xcookie.evtype == PresentCompleteNotify;
}

static Window frame_target(MainWin *mw)
{
	if (!mw->exit_layer) return mw->window;
	if (!mw->exit_visible) {
		Display *d = mw->ps->dpy;
		XSetWindowBackgroundPixmap(d, mw->exit_layer, mw->frame_pixmap);
		XMapRaised(d, mw->exit_layer);
		mw->exit_visible = true;
	}
	return mw->exit_layer;
}

static void stage_next(MainWin *mw);

static bool present_frame(MainWin *mw)
{
	Display *d = mw->ps->dpy;
	static uint32_t serial;
	if (!mw->present_id) return false;
	// Queue both directions on the actual drawable. The first exit frame
	// maps the layer with its complete background before Present takes over.
	Window target = mw->exit_layer ? mw->exit_layer : mw->window;
	bool queued = !mw->transition_cover && mw->refresh_start;
	if (queued)
		XPresentPixmap(d, target, mw->frame_pixmap, ++serial, None, None,
				0, 0, None, None, None, PresentOptionCopy, 0, 0, 0, NULL, 0);
	else {
		if (mw->exit_layer) frame_target(mw);
		XPresentNotifyMSC(d, target, ++serial, 0, 1, 0);
	}
	XFlush(d);
	stage_next(mw);
	// The frame is already queued. Use a short slice of the Present wait
	// to fetch icons. Mapping handles any remainder or a missing Present.
	if (!mw->exit_layer && !mw->transition_cover && mw->refresh_last) {
		// Leave room for the next submission. Never hold the first Present
		// notification up with synchronous icon or glyph requests.
		long now = frame_us();
		long interval = lround(1000000.0 / mw->ps->o.animationRefresh);
		long remaining = (long)mw->refresh_last + interval - now;
		if (remaining > interval || remaining < -interval) remaining = interval / 2;
		long limit = now + MIN(2200L, (remaining - 1500L) / 3);
		foreach_dlist (mw->clientondesktop) {
			ClientWin *cw = iter->data;
			if (frame_us() >= limit) break;
			if (cw->icon_pending) clientwin_finish_icon(cw);
			else if (mw->animation_buffer && cw->tooltip && !cw->tooltip->text &&
					cw->paneltype == WINTYPE_WINDOW && cw->mode && mw->ps->o.tooltip_show &&
					mw->ps->o.mode == PROGMODE_EXPOSE && !mw->ps->o.runAsDaemon) {
				// Prepare glyphs offscreen at the exact final width. Placement
				// waits until every preview has its final coordinates.
				int width = cw->mini.width;
				cw->mini.width = cw->src.width * mw->multiplier;
				clientwin_tooltip(cw);
				cw->mini.width = width;
			} else continue;
		}
	}
	// The first reverse fence also waits for all full-size snapshots.
	// Allow that one batch extra time before abandoning Present.
	const bool capture = mw->exit_layer && mw->exit_start && !mw->refresh_start;
	long deadline = frame_us() + (capture ? 90000 : 45000);
	struct pollfd fd = { .fd = ConnectionNumber(d), .events = POLLIN };
	while (frame_us() < deadline) {
		XEvent ev;
		if (XCheckIfEvent(d, &ev, is_completion, (XPointer)mw)) {
			if (!XGetEventData(d, &ev.xcookie)) continue;
			XPresentCompleteNotifyEvent *done = ev.xcookie.data;
			bool match = done->eid == mw->present_id && done->serial_number == serial;
			if (match && !mw->refresh_start && !mw->exit_layer && getenv("SKIPPY_TIMING"))
				fprintf(stderr, "startup %ld us\n", frame_us() - launch_us);
			if (match && done->ust) {
				if (!mw->refresh_start) mw->refresh_start = done->ust;
				mw->refresh_last = done->ust;
			}
			if (match && queued && mw->exit_layer && getenv("SKIPPY_TIMING"))
				fprintf(stderr, "exit completion kind=%u mode=%u\n", done->kind, done->mode);
			if (match && getenv("SKIPPY_TIMING"))
				fprintf(stderr, "MSC %llu UST %llu\n", (unsigned long long)done->msc,
						(unsigned long long)done->ust);
			XFreeEventData(d, &ev.xcookie);
			if (match) {
				if (queued || mw->transition_cover || !mw->exit_layer) return true;
				XGCValues values = { .graphics_exposures = False };
				if (!mw->frame_gc) mw->frame_gc = XCreateGC(d, mw->window, GCGraphicsExposures, &values);
				XCopyArea(d, mw->frame_pixmap, frame_target(mw), mw->frame_gc,
						0, 0, mw->width, mw->height, 0, 0);
				XFlush(d);
				return true;
			}
		} else if (poll(&fd, 1, 2) > 0) {
			XEventsQueued(d, QueuedAfterReading);
		}
	}
	XPresentFreeInput(d, target, mw->present_id);
	mw->present_id = None;
	return false;
}

// A client may supply an opaque interior even with a translucent frame.
// Accept only a single rectangle entirely inside the captured surface.
static void cache_opaque_core(MainWin *mw)
{
	Display *d = mw->ps->dpy;
	Atom atom = XInternAtom(d, "_NET_WM_OPAQUE_REGION", True);
	// Queue geometry and opacity queries together, then drain every reply.
	struct query {
		ClientWin *cw;
		xcb_get_property_cookie_t prop;
		xcb_translate_coordinates_cookie_t pos;
	};
	xcb_connection_t *c = XGetXCBConnection(d);
	struct query *q = calloc(dlist_len(mw->clientondesktop), sizeof(*q));
	size_t n = 0;
	foreach_dlist (mw->clientondesktop) {
		ClientWin *cw = iter->data;
		cw->opaque_core = (XRectangle){0};
		if (!atom || !c || !q || cw->zombie || !cw->origin ||
				(cw->mode != CLIDISP_THUMBNAIL && cw->mode != CLIDISP_THUMBNAIL_ICON)) continue;
		q[n].cw = cw;
		q[n].prop = xcb_get_property(c, 0, cw->wid_client, atom, XA_CARDINAL, 0, 5);
		if (cw->src.window != cw->wid_client)
			q[n].pos = xcb_translate_coordinates(c, cw->wid_client, cw->src.window, 0, 0);
		n++;
	}
	for (size_t i = 0; i < n; i++) {
		ClientWin *cw = q[i].cw;
		bool same = cw->src.window == cw->wid_client;
		xcb_get_property_reply_t *p = xcb_get_property_reply(c, q[i].prop, NULL);
		xcb_translate_coordinates_reply_t *pos = same ? NULL :
			xcb_translate_coordinates_reply(c, q[i].pos, NULL);
		if ((same || (pos && pos->same_screen)) && p && p->type == XA_CARDINAL &&
				p->format == 32 && p->value_len == 4 && !p->bytes_after) {
			uint32_t *r = xcb_get_property_value(p);
			int64_t x = (int32_t)r[0] + (int64_t)(pos ? pos->dst_x : 0);
			int64_t y = (int32_t)r[1] + (int64_t)(pos ? pos->dst_y : 0);
			if (x >= 0 && y >= 0 && x <= SHRT_MAX && y <= SHRT_MAX &&
					r[2] && r[3] && x+r[2] <= cw->src.width && y+r[3] <= cw->src.height)
				cw->opaque_core = (XRectangle){x, y, r[2], r[3]};
		}
		free(pos);
		free(p);
	}
	free(q);
}

// Exclude only the interiors covered by higher layers. Keep two pixels
// around each edge for subpixel placement and bilinear sampling.
static void update_scaled_core(ClientWin *cw)
{
	XRectangle r = cw->opaque_core;
	cw->scaled_core = (XRectangle){0};
	if (!r.width) return;
	int w = (int)(cw->factor * r.width) - 4;
	int h = (int)(cw->factor * r.height) - 4;
	if (w <= 0 || h <= 0) return;
	int x = cw->mini.x + (int)(cw->factor * r.x) + 2;
	int y = cw->mini.y + (int)(cw->factor * r.y) + 2;
	if (x < SHRT_MIN || x > SHRT_MAX || y < SHRT_MIN || y > SHRT_MAX) return;
	cw->scaled_core = (XRectangle){x, y, w, h};
}

static bool clip_visible(MainWin *mw, dlist *layer, XRectangle *rects)
{
	ClientWin *cw = layer->data;
	int n = 0;
	for (dlist *it = layer->next; it; it = it->next) {
		ClientWin *above = it->data;
		XRectangle r = above->scaled_core;
		if (!r.width || r.x >= cw->mini.x + cw->mini.width ||
				r.y >= cw->mini.y + cw->mini.height || r.x+r.width <= cw->mini.x ||
				r.y+r.height <= cw->mini.y) continue;
		if (n >= mw->clip_capacity) return false;
		rects[n++] = r;
	}
	if (!n) return false;
	Display *d = mw->ps->dpy;
	XRectangle full = {cw->mini.x, cw->mini.y, cw->mini.width, cw->mini.height};
	if (!mw->clip_visible) {
		mw->clip_visible = XFixesCreateRegion(d, &full, 1);
		mw->clip_hidden = XFixesCreateRegion(d, rects, n);
	} else {
		XFixesSetRegion(d, mw->clip_visible, &full, 1);
		XFixesSetRegion(d, mw->clip_hidden, rects, n);
	}
	XFixesSubtractRegion(d, mw->clip_visible, mw->clip_visible, mw->clip_hidden);
	XFixesSetPictureClipRegion(d, mw->animation_buffer, 0, 0, mw->clip_visible);
	return true;
}

static void paint_clients(MainWin *mw, dlist *clients, float multiplier, float timeslice)
{
	Display *display = mw->ps->dpy;
	XRectangle *clips = NULL;
	dlist *layers = mw->exit_layer ? clients : mw->clientondesktop;
	if (mw->animation_buffer && mw->ps->o.normal_opacity == 255 &&
			timeslice < 0.65f && layers) {
		// Use the actual stacking order for each direction.
		if (!mw->clip_rects) {
			mw->clip_capacity = dlist_len(layers);
			mw->clip_rects = calloc(mw->clip_capacity, sizeof(*clips));
		}
		clips = mw->clip_rects;
	}
	if (clips) {
		foreach_dlist (layers) {
			clientwin_move(iter->data, multiplier, mw->xoff, mw->yoff, timeslice);
			update_scaled_core(iter->data);
		}
	}
	int clipped = 0;
	foreach_dlist (layers) {
		ClientWin *cw = (ClientWin *) iter->data;
		if (!clips) clientwin_move(cw, multiplier, mw->xoff, mw->yoff, timeslice);
		if (mw->exit_layer && !mw->exit_visible && getenv("SKIPPY_GEOMETRY"))
			fprintf(stderr, "after %lx frame %d %d %d %d\n",
				cw->mini.window, cw->mini.x, cw->mini.y, cw->mini.width, cw->mini.height);
		clientwin_update2(cw);
		if (mw->animation_buffer) {
			bool limited = clips && clip_visible(mw, iter, clips);
			if (!mw->exit_layer && cw->zombie && cw->paneltype == WINTYPE_WINDOW)
				clientwin_fade_minimized(cw, timeslice);
			else
				clientwin_render(cw);
			if (limited) {
				++clipped;
				XFixesSetPictureClipRegion(display, mw->animation_buffer, 0, 0, None);
			}
		} else if (timeslice >= 1.0f) {
			clientwin_map(cw);
		} else if (cw->mode) {
			// Defer damage registration, stacking and labels until settled.
			Display *dpy = mw->ps->dpy;
			if (cw->origin)
				XRenderSetPictureTransform(dpy, cw->origin, &mw->transform);
			if (cw->shadow)
				XRenderSetPictureTransform(dpy, cw->shadow, &mw->transform);
			clientwin_render(cw);
			if (!cw->mapped) {
				XMapRaised(dpy, cw->mini.window);
				cw->mapped = true;
			}
		}
	}
	// The last client now has its final geometry. Stack all labels above
	// previews but below the transition cover until presentation.
	if (!mw->animation_buffer && timeslice >= 1.0f && mw->ps->o.tooltip_show &&
			mw->ps->o.mode != PROGMODE_PAGING) {
		foreach_dlist (layers) {
			ClientWin *cw = iter->data;
			if (!cw->mapped || !cw->tooltip || !cw->tooltip->text) continue;
			tooltip_move(cw->tooltip, cw);
			mainwin_show_child(mw, cw->tooltip->window);
		}
	}
	if (getenv("SKIPPY_TIMING") && clipped) fprintf(stderr, "clipped %d layers\n", clipped);
}

static void swap_buffers(MainWin *mw)
{
	Pixmap pix = mw->frame_pixmap;
	Picture pic = mw->animation_buffer;
	mw->frame_pixmap = mw->spare_pixmap;
	mw->animation_buffer = mw->spare_picture;
	mw->spare_pixmap = pix;
	mw->spare_picture = pic;
}

static float entrance_curve(float t)
{
	return t * t * (3.0f - 2.0f * t);
}

// Render into a separate surface after submitting the current frame.
// Never write into a surface still being read by Present.
static void stage_next(MainWin *mw)
{
	if (!mw->animation_buffer || mw->transition_cover ||
			mw->ps->o.mode != PROGMODE_EXPOSE || getenv("SKIPPY_SERIAL")) return;
	float t;
	if (mw->exit_layer) {
		if (!mw->exit_order || mw->exit_alpha) return;
		t = mw->staged_position = mw->next_exit_position;
	} else {
		long count = lround(mw->ps->o.animationDuration * mw->ps->o.animationRefresh / 1000.0);
		if (count < 2) return;
		int index = (int)(mw->current_position * count + 0.5f) + 1;
		if (index >= count) return;
		mw->staged_position = (float)index / count;
		t = entrance_curve(mw->staged_position);
	}
	Display *d = mw->ps->dpy;
	if (!mw->spare_pixmap) {
		mw->spare_pixmap = XCreatePixmap(d, mw->window, mw->width, mw->height, mw->depth);
		mw->spare_picture = XRenderCreatePicture(d, mw->spare_pixmap, mw->format, 0, NULL);
	}
	swap_buffers(mw);
	XRenderComposite(d, PictOpSrc, mw->animation_base, None, mw->animation_buffer,
			0, 0, 0, 0, 0, 0, mw->width, mw->height);
	float scale = 1.0f + t * (mw->multiplier - 1.0f);
	mainwin_transform(mw, scale);
	paint_clients(mw, mw->exit_layer ? mw->exit_order : mw->clientondesktop, scale, t);
	swap_buffers(mw);
	mw->staged = true;
	XFlush(d);
}

static void
anime(
	MainWin *mw,
	dlist *clients,
	float timeslice
)
{
	mw->current_position = timeslice;
	bool reuse = mw->staged && timeslice < 1.0f &&
			fabsf(mw->staged_position - timeslice) < 0.003f;
	if (getenv("SKIPPY_TIMING") && timeslice < 1.0f)
		fprintf(stderr, "%s %.4f cached %d\n", mw->exit_layer ? "return" : "entry", timeslice, reuse);
	long begin = frame_us();
	if (!mw->exit_layer && mw->ps->o.mode == PROGMODE_EXPOSE && timeslice < 1.0f)
		timeslice = entrance_curve(timeslice);
	float multiplier = 1.0 + timeslice * (mw->multiplier - 1.0);
	mainwin_transform(mw, multiplier);

	Display *display = mw->ps->dpy;
	bool buffered = mw->ps->o.pseudoTrans && mw->ps->o.mode == PROGMODE_EXPOSE;
	// The first return frame is exactly the captured overview on RGB
	// displays. Keep snapshot creation but avoid painting underneath it.
	bool covered = mw->exit_layer && mw->exit_start && mw->exit_alpha == 65535 &&
			!mw->format->direct.alphaMask;
	if (buffered && (mw->exit_layer || timeslice < 1.0f)) {
		if (!mw->animation_buffer) {
			Pixmap pix = XCreatePixmap(display, mw->window, mw->width, mw->height, mw->depth);
			mw->animation_buffer = XRenderCreatePicture(display, pix, mw->format, 0, NULL);
			mw->frame_pixmap = pix;
			Pixmap base = XCreatePixmap(display, mw->window, mw->width, mw->height, mw->depth);
			mw->animation_base = XRenderCreatePicture(display, base, mw->format, 0, NULL);
			XFreePixmap(display, base);
			XRenderComposite(display, PictOpSrc, mw->background, None, mw->animation_base,
					0, 0, 0, 0, 0, 0, mw->width, mw->height);
			// Cache desktop and panel pixels once, in stacking order.
			foreach_dlist (mw->panels) {
				ClientWin *cover = iter->data;
				if (!cover->mode || !cover->destination || !cover->origin) continue;
				if (!mw->exit_layer) clientwin_render(cover);
				XRenderComposite(display, PictOpSrc, cover->destination, None,
						mw->animation_base, 0, 0, 0, 0, cover->mini.x, cover->mini.y,
						cover->mini.width, cover->mini.height);
			}
			int event, error;
			if (getenv("SKIPPY_PRESENT") && XPresentQueryExtension(display, &mw->present_opcode, &event, &error))
				mw->present_id = XPresentSelectInput(display, mw->exit_layer ? mw->exit_layer : mw->window, PresentCompleteNotifyMask);
		}
		if (!reuse && !covered)
			XRenderComposite(display, PictOpSrc, mw->animation_base, None, mw->animation_buffer,
					0, 0, 0, 0, 0, 0, mw->width, mw->height);
	} else if (mw->animation_buffer) {
		XSetWindowAttributes attr = {
			.background_pixmap = mw->frame_pixmap,
			.override_redirect = True,
			.colormap = mw->colormap,
		};
		mw->transition_cover = XCreateWindow(display, mw->window, 0, 0,
				mw->width, mw->height, 0, mw->depth, InputOutput, mw->visual,
				CWBackPixmap | CWOverrideRedirect | CWColormap, &attr);
		XMapRaised(display, mw->transition_cover);
		XRenderFreePicture(display, mw->animation_buffer);
		mw->animation_buffer = None;
		foreach_dlist (mw->panels)
			clientwin_map(iter->data);
	}

	if (reuse) {
		swap_buffers(mw);
	} else {
		paint_clients(mw, clients, multiplier, timeslice);
	}
	mw->staged = false;
	if (mw->animation_buffer) {
		if (!mw->mapped) {
			if (getenv("SKIPPY_COMPOSITE")) {
				Atom bypass = XInternAtom(display, "_NET_WM_BYPASS_COMPOSITOR", False);
				unsigned long value = 2;
				XChangeProperty(display, mw->window, bypass, XA_CARDINAL, 32,
						PropModeReplace, (unsigned char *)&value, 1);
			}
			XSetWindowBackgroundPixmap(display, mw->window, mw->frame_pixmap);
            if (preparing_click) {
                // Submit the offscreen frame while held. Never map before release.
                XFlush(display);
                check_click(true);
                click_ready_us = frame_us();
            }
			mainwin_map(mw);
			XSetWindowBackgroundPixmap(display, mw->window, mw->bg_pixmap);
		}
		if (covered) {
			XRenderComposite(display, PictOpSrc, mw->exit_start, None, mw->animation_buffer,
					0, 0, 0, 0, 0, 0, mw->width, mw->height);
		} else if (mw->exit_start && mw->exit_alpha) {
			XRenderColor opacity = {0, 0, 0, mw->exit_alpha};
			Picture mask = XRenderCreateSolidFill(display, &opacity);
			XRenderComposite(display, PictOpOver, mw->exit_start, mask, mw->animation_buffer,
					0, 0, 0, 0, 0, 0, mw->width, mw->height);
			XRenderFreePicture(display, mask);
		}
		if (!mw->exit_layer && getenv("SKIPPY_PROFILE_DRAW")) {
			XSync(display, False);
			fprintf(stderr, "prepare %ld us\n", frame_us() - begin);
		}
		mw->presented = present_frame(mw);
		if (mw->presented) return;
		Picture dst = XRenderCreatePicture(display, frame_target(mw), mw->format, 0, NULL);
		XRenderComposite(display, PictOpSrc, mw->animation_buffer, None, dst,
				0, 0, 0, 0, 0, 0, mw->width, mw->height);
		XRenderFreePicture(display, dst);
	} else if (mw->transition_cover) {
		// All children have their own populated background pixmaps.
		// The parent already uses bg_pixmap for newly exposed regions.
		// Reveal the ready interactive view on the next refresh.
		if (mw->present_id) present_frame(mw);
		XDestroyWindow(display, mw->transition_cover);
		release_frames(mw);
		mw->transition_cover = None;
		XFlush(display);
	} else if (buffered) {
		mainwin_restore_background(mw);
	}
}

static dlist *paint_order(MainWin *mw, ClientWin *chosen)
{
	Display *d = mw->ps->dpy;
	// The client list follows creation order. To uncover the same regions
	// as the WM, paint background clients in their actual bottom-to-top order.
	Atom stacking = XInternAtom(d, "_NET_CLIENT_LIST_STACKING", True);
	dlist *order = NULL;
	if (stacking != None) {
		winprop_t stack = wid_get_prop(mw->ps, mw->ps->root, stacking, 8192, XA_WINDOW, 32);
		for (unsigned long i = 0; i < stack.nitems; ++i) {
			dlist *item = dlist_find(mw->clientondesktop, clientwin_cmp_func,
					(void *)(uintptr_t)stack.data32[i]);
			if (!item) continue;
			ClientWin *cw = item->data;
			if (cw != chosen && (!chosen || (cw->mapped && !cw->zombie)))
				order = dlist_add(order, cw);
		}
		free_winprop(&stack);
	}
	foreach_dlist (mw->clientondesktop) {
		ClientWin *cw = iter->data;
		if (cw != chosen && (!chosen || (cw->mapped && !cw->zombie)) &&
				!dlist_find_data(dlist_first(order), cw))
			order = dlist_add(order, cw);
	}
	if (chosen) order = dlist_add(order, chosen);
	order = dlist_first(order);
	if (getenv("SKIPPY_GEOMETRY")) {
		foreach_dlist (order)
			fprintf(stderr, "layer %#lx\n", ((ClientWin *)iter->data)->wid_client);
	}
	return order;
}

// GTK may route keyboard input through a child of the active client.
// Ignore a destroyed, hidden or reparented target when the overview ends.
static void restore_child_focus(session_t *ps, Window client, Window target, int revert)
{
	if (!target || target == PointerRoot || target == client) return;
	Display *d = ps->dpy;
	Window current;
	int policy;
	if (!XGetInputFocus(d, &current, &policy) || current != client) return;
	XWindowAttributes attr;
	if (!XGetWindowAttributes(d, target, &attr) || attr.map_state != IsViewable) return;
	Window w = target;
	while (w && w != ps->root && w != client) {
		Window root, parent, *children = NULL;
		unsigned count;
		if (!XQueryTree(d, w, &root, &parent, &children, &count)) return;
		if (children) XFree(children);
		w = parent;
	}
	if (w == client) XSetInputFocus(d, target, revert, CurrentTime);
}

static void restore_input_focus(Display *d, ClientWin *chosen)
{
	XWindowAttributes attr;
	XWMHints *hints = XGetWMHints(d, chosen->wid_client);
	bool accepts = !hints || !(hints->flags & InputHint) || hints->input;
	if (hints) XFree(hints);
	if (accepts && XGetWindowAttributes(d, chosen->wid_client, &attr)
			&& attr.map_state == IsViewable) {
		XSetInputFocus(d, chosen->wid_client, RevertToParent, CurrentTime);
		XFlush(d);
	}
}

static float return_curve(double t)
{
	double u = 1.0 - t;
	double smooth = u*u*(3.0 - 2.0*u);
	double smoother = u*u*u*(10.0 + u*(6.0*u - 15.0));
	return (float)(0.65*smooth + 0.35*smoother);
}

// Keep the interactive windows mapped underneath until the desktop takes over.
static bool animate_selection(MainWin *mw)
{
	Display *d = mw->ps->dpy;
	ClientWin *chosen = mw->client_to_focus;
	if (!chosen || !mw->mapped || mw->animation_buffer ||
			!dlist_find(mw->clientondesktop, clientwin_cmp_func, chosen)) return false;
	dlist *order = paint_order(mw, chosen);
	foreach_dlist (order) {
		ClientWin *cw = iter->data;
		// The root event handlers can refresh cw->x/y after layout.
		// Preserve the actual interactive geometry before rendering any frame.
		cw->exit_from = cw->mini;
		if (getenv("SKIPPY_GEOMETRY")) {
			XWindowAttributes attr;
			if (XGetWindowAttributes(d, cw->mini.window, &attr))
				fprintf(stderr, "before %lx server %d %d %d %d old %d %d\n",
					cw->mini.window, attr.x, attr.y, attr.width, attr.height,
					cw->x + mw->xoff, cw->y + mw->yoff);
		}
	}
	XSetWindowAttributes attr = { .override_redirect = True, .colormap = mw->colormap };
	mw->exit_layer = XCreateWindow(d, mw->window, 0, 0, mw->width, mw->height,
			0, mw->depth, InputOutput, mw->visual, CWOverrideRedirect | CWColormap, &attr);
	// Snapshot preparation must not consume the first part of the motion.
	const bool switching = chosen != mw->client_to_focus_on_cancel;
	// Even reselecting the original client requires handing focus back
	// from its preview. Do this before motion, not at the 80% mark.
	const bool early = !chosen->zombie && !getenv("SKIPPY_INSPECT_EXIT");
	bool requested = false, ready = false;
	long prep_start = 0;
	const bool inspect = getenv("SKIPPY_INSPECT_EXIT") != NULL;
	const long duration = inspect ? 2000000L : mw->ps->o.returnMs ? mw->ps->o.returnMs * 1000L : mw->ps->o.animationDuration * 3500L / 3;
	if (inspect) {
		usleep(600000);
	} else {
		// Copy the actual preview tree, including labels, icons and focus ring.
		// This server-side pixmap lives only for the transition.
		Pixmap pix = XCreatePixmap(d, mw->window, mw->width, mw->height, mw->depth);
		XGCValues values = { .subwindow_mode = IncludeInferiors, .graphics_exposures = False };
		GC gc = XCreateGC(d, pix, GCSubwindowMode | GCGraphicsExposures, &values);
		XCopyArea(d, mw->window, pix, gc, 0, 0, mw->width, mw->height, 0, 0);
		XFreeGC(d, gc);
		mw->exit_start = XRenderCreatePicture(d, pix, mw->format, 0, NULL);
		if (early) {
			// Cover the live previews before XFWM changes stacking and
			// decorations. Spend the existing lead-in on this handover.
			prep_start = frame_us();
			XSetWindowBackgroundPixmap(d, mw->exit_layer, pix);
			XMapRaised(d, mw->exit_layer);
			mw->exit_visible = true;
			wm_activate_window_ewmh(mw->ps, chosen->wid_client);
			XFlush(d);
			requested = true;
			// The cover is already mapped. Wait for XFWM, not a full
			// display refresh, before capturing the new decorations.
			const long limit = prep_start + 4000;
			for (;;) {
				ready = wm_get_focused(mw->ps) == chosen->wid_client;
				if (ready || frame_us() >= limit) break;
				usleep(1000);
			}
			if (!ready) {
				restore_input_focus(d, chosen);
				ready = wm_get_focused(mw->ps) == chosen->wid_client;
			}
			if (getenv("SKIPPY_TIMING"))
				fprintf(stderr, "switch under cover %ld us, focused %d\n", frame_us()-prep_start, ready);
		}
		XFreePixmap(d, pix);
		// The mapped cover already shows the fully opaque frame.
		// Start the dissolve on the first rendered frame.
		mw->exit_alpha = early ? 32767 : 65535;
	}
	const long step = lround(1000000.0 / mw->ps->o.animationRefresh);
	if (getenv("SKIPPY_TIMING")) fprintf(stderr, "reverse start\n");
	anime(mw, order, 1.0f);
	if (!mw->presented) XSync(d, False);
	if (inspect) usleep(950000);
	if (early) {
		ready = wm_get_focused(mw->ps) == chosen->wid_client;
		if (getenv("SKIPPY_TIMING")) fprintf(stderr, "focus before motion %d\n", ready);
	}
	const long start = frame_us();
	const long original_lead = inspect ? 0 : MIN(33000L, mw->ps->o.animationDuration * 110L);
	// On a switch, dissolve the labels while the thumbnails are still.
	// Use a refresh-aligned lead independent of the WM's response time.
	const long lead = early ? MIN(step, duration / 4) : original_lead;
	const long fade_duration = early ? lead : MIN(83000L, mw->ps->o.animationDuration * 277L);
	const double activate_at = switching ? 0.35 : 0.72;
	bool retried = false;
	Atom opacity = mw->ps->o.fadeEnabled && getenv("SKIPPY_EXIT_FADE") ?
			XInternAtom(d, "_NET_WM_WINDOW_OPACITY", False) : None;
	for (;;) {
		long now = frame_us();
		// Prepare the position for the upcoming refresh, not the previous one.
		long elapsed = now - start + step;
		if (mw->presented && !inspect && mw->refresh_start && mw->refresh_last >= mw->refresh_start &&
				now - start < duration + 2 * step)
			elapsed = (long)(mw->refresh_last - mw->refresh_start) + step;
		if (!mw->presented) {
			usleep(step);
			elapsed = frame_us() - start;
		}
		if (mw->exit_start) {
			double fade = MIN(1.0, (double)elapsed / MAX(1L, fade_duration));
			mw->exit_alpha = (unsigned short)(65535.0 * (1.0 - fade*fade*(3.0 - 2.0*fade)));
		}
		elapsed = MAX(0L, elapsed - lead);
		if (early && elapsed < 500) elapsed = 0;
		if (early && getenv("SKIPPY_TIMING") && elapsed < 51000)
			fprintf(stderr, "motion %ld us overlay %u\n", elapsed, mw->exit_alpha);
		double t = MIN(1.0, (double)(elapsed + 500 > duration ? duration : elapsed) / duration);
		// Let the WM restack the actual client under our opaque animation.
		if (!requested && t >= activate_at) {
			wm_activate_window_ewmh(mw->ps, chosen->wid_client);
			XFlush(d);
			requested = true;
		} else if (!early && requested && !ready && t >= (switching ? 0.60 : 0.80)) {
			ready = wm_get_focused(mw->ps) == chosen->wid_client;
			if (!ready && !retried) {
				// XFWM can leave focus on the preview even after the
				// activation request. Finish focus while still covered.
				retried = true;
				restore_input_focus(d, chosen);
			}
			if (ready && getenv("SKIPPY_TIMING"))
				fprintf(stderr, "focus ready at %.2f\n", t);
		}
		// During Present's wait, paint the next position into the spare
		// buffer. A late refresh invalidates the prediction in anime().
		if (mw->presented && !inspect && t < 1.0 && !mw->exit_alpha) {
			mw->exit_order = order;
			mw->next_exit_position = return_curve(MIN(1.0, (double)(elapsed + step) / duration));
		}
		anime(mw, order, return_curve(t));
		mw->exit_order = NULL;
		if (opacity && ready && t > 0.88) {
			double fraction = (1.0-t)/0.12;
			unsigned long alpha = 4294967295.0 * fraction * fraction * (3.0 - 2.0*fraction);
			XChangeProperty(d, mw->window, opacity, XA_CARDINAL, 32,
					PropModeReplace, (unsigned char *)&alpha, 1);
			XFlush(d);
		}
		if (t >= 1.0) break;
	}
	ready = wm_get_focused(mw->ps) == chosen->wid_client;
	if (getenv("SKIPPY_TIMING"))
		fprintf(stderr, "focus before unmap: %s\n", ready ? "ready" : "fallback");
	free_picture(mw->ps, &mw->exit_start);
	XFlush(d);
	dlist_free(order);
	return ready;
}

// Walk all frame hierarchies breadth first. Fall back to the ordinary
// lookup for clients that disappear or are reparented during discovery.
struct frame_query {
	Window id;
	xcb_query_tree_cookie_t cookie;
	bool done;
};

static struct frame_query *query_frames(MainWin *mw, dlist *stack)
{
	if (!stack || !mw->ps->o.includeFrame || mw->clients) return NULL;
	xcb_connection_t *c = XGetXCBConnection(mw->ps->dpy);
	size_t n = dlist_len(stack), i = 0;
	struct frame_query *q = calloc(n, sizeof(*q));
	if (!q || !c) { free(q); return NULL; }
	foreach_dlist (stack) q[i++].id = (Window)iter->data;
	for (int depth = 0; depth < 8; depth++) {
		bool more = false;
		for (i = 0; i < n; i++)
			if (!q[i].done) q[i].cookie = xcb_query_tree(c, q[i].id);
		for (i = 0; i < n; i++) {
			if (q[i].done) continue;
			xcb_query_tree_reply_t *r = xcb_query_tree_reply(c, q[i].cookie, NULL);
			if (!r || !r->parent) q[i].id = None;
			else if (r->parent == mw->ps->root) q[i].done = true;
			else { q[i].id = r->parent; more = true; }
			if (!q[i].id) q[i].done = true;
			free(r);
		}
		if (!more) break;
	}
	return q;
}

static void update_geometry(MainWin *mw)
{
	xcb_connection_t *c = XGetXCBConnection(mw->ps->dpy);
	xcb_get_geometry_cookie_t *q = c && mw->ps->o.includeFrame ?
		calloc(dlist_len(mw->clients), sizeof(*q)) : NULL;
	size_t i = 0;
	if (q) {
		foreach_dlist (mw->clients) {
			ClientWin *cw = iter->data;
			q[i++] = xcb_get_geometry(c, cw->src.window);
		}
	}
	i = 0;
	foreach_dlist (mw->clients) {
		ClientWin *cw = iter->data;
		xcb_get_geometry_reply_t *r = q ? xcb_get_geometry_reply(c, q[i++], NULL) : NULL;
		if (r && r->root == mw->ps->root && r->width && r->height) {
			cw->x = cw->src0.x = cw->src.x = r->x;
			cw->y = cw->src0.y = cw->src.y = r->y;
			cw->src0.width = cw->src.width = r->width;
			cw->src0.height = cw->src.height = r->height;
		} else clientwin_update(cw);
		free(r);
	}
	free(q);
}

static void
count_clients(MainWin *mw)
{
	// Update the list of windows with correct z-ordering
	dlist *stack = dlist_first(wm_get_stack(mw->ps));
	mw->clients = dlist_first(mw->clients);

	// Terminate mw->clients that are no longer managed
	for (dlist *iter = mw->clients; iter; ) {
		ClientWin *cw = (ClientWin *) iter->data;
		if (dlist_find_data(stack, (void *) cw->wid_client)) {
			iter = iter->next;
		}
		else {
			dlist *tmp = iter->next;
			clientwin_destroy((ClientWin *) iter->data, True);
			mw->clients = dlist_remove(iter);
			iter = tmp;
		}
	}
	XFlush(mw->ps->dpy);

	// Add new mw->clients
	// This algorithm preserves correct z-order:
	// stack is ordered by correct z-order
	// and we re-order existing or new ClientWin to match that in stack
	// yes, it is O(n^2) complexity
	dlist *new_clients = NULL;

	struct frame_query *frames = query_frames(mw, stack);
	size_t index = 0;
	foreach_dlist (stack) {
		Window frame = frames && frames[index].done ? frames[index].id : None;
		index++;
		if ((Window)iter->data == mw->window) continue;
		dlist *insert_point = dlist_find(mw->clients, clientwin_cmp_func, iter->data);
		if (!insert_point && ((Window) iter->data) != mw->window) {
			ClientWin *cw = clientwin_create(mw, (Window)iter->data, frame);
			if (!cw) continue;
			new_clients = dlist_add(new_clients, cw);
		}
		else {
			ClientWin *cw = (ClientWin *) insert_point->data;
			new_clients = dlist_add(new_clients, cw);
		}
	}

	free(frames);
	dlist_free(stack);
	dlist_free(mw->clients);
	mw->clients = dlist_first(new_clients);
}

static void
count_and_filter_clients(MainWin *mw)
{
	count_clients(mw);

	update_geometry(mw);

	// update mw->clientondesktop
	long desktop = wm_get_current_desktop(mw->ps);
	printfdf(false, "(): on desktop %d", (int) desktop);

	// given the client table, update the clientondesktop
	// the difference between mw->clients and mw->clientondesktop
	// is that mw->clients is all the client windows 
	// while mw->clientondesktop is only those in current virtual desktop
	// if that option is user supplied
	if (mw->clientondesktop) {
		dlist_free(mw->clientondesktop);
		mw->clientondesktop = NULL;
	}
	{
		dlist *tmp = dlist_first(dlist_find_all(mw->clients,
				(dlist_match_func) clientwin_filter_func, &desktop));
		mw->clientondesktop = tmp;
	}

	// update window panel list
	if (mw->panels) {
		dlist_free(mw->panels);
		mw->panels = NULL;
	}
	{
		dlist *tmp = dlist_first(dlist_find_all(mw->clients,
				(dlist_match_func) clientwin_validate_panel, &desktop));
		mw->panels = tmp;
	}

	return;
}

static void
init_focus(MainWin *mw, enum layoutmode layout, Window leader) {
	session_t *ps = mw->ps;

	// ordering of client windows list
	// is important for prev/next window selection
	mw->focuslist = dlist_dup(mw->clientondesktop);

	if (layout == LAYOUTMODE_EXPOSE && ps->o.exposeLayout != LAYOUT_XD)
		dlist_sort(mw->focuslist, sort_cw_by_column, 0);
	else
		dlist_reverse(mw->focuslist);

	dlist *iter = dlist_find(mw->focuslist, clientwin_cmp_func, (void *) leader);

	if (iter) {
		mw->client_to_focus_on_cancel = (ClientWin *) iter->data;
		mw->focuslist = dlist_cycle(mw->focuslist,
				dlist_index_of(mw->focuslist, iter));
		if (ps->o.focus_initial != 0 && iter)
		{
			if (ps->o.focus_initial < 0)
				ps->o.focus_initial = ps->o.focus_initial % dlist_len(mw->focuslist);

			mw->focuslist = dlist_cycle(mw->focuslist, ps->o.focus_initial);
		}
	}
	else {
		mw->client_to_focus_on_cancel = NULL;
	}

	dlist *first = dlist_first(mw->focuslist);
	if (first) {
		mw->client_to_focus = first->data;
		mw->client_to_focus->focused = 1;
		if (!preparing_click && iter && !mw->mapped &&
				(ps->o.switchCycleDuringWait || ps->o.switchWaitDuration == 0)) {
			Window wid = mw->client_to_focus->wid_client;
			XRaiseWindow(ps->dpy, wid);
			XSetInputFocus(ps->dpy, wid, RevertToParent, CurrentTime);
			XFlush(ps->dpy);
		}
	}

	if (layout == LAYOUTMODE_SWITCH && ps->o.switchLayout == LAYOUT_COSMOS)
		dlist_sort(mw->focuslist, sort_cw_by_column, 0);
}

static void
calculatePanelBorders(MainWin *mw,
		int *x1, int *y1, int *x2, int *y2) {
	if (!mw->ps->o.panel_reserveSpace)
		return;

	// use heuristics to find panel borders
	// e.g. a panel on the bottom
	*x1 = 0;
	*y1 = 0;
	*x2 = mw->width;
	*y2 = mw->height;

	foreach_dlist(mw->panels) {
		ClientWin *cw = iter->data;
		if (cw->paneltype != WINTYPE_PANEL)
			continue;

#ifdef CFG_XINERAMA
			int midx = cw->src.x + cw->src.width / 2;
			int midy = cw->src.y + cw->src.height / 2;

			XineramaScreenInfo *xiter = mw->xin_info;
			for (int i=0; i<mw->xin_screens; i++)
			{
				if(xiter->x_org <= midx && midx < xiter->x_org + xiter->width &&
				   xiter->y_org <= midy && midy < xiter->y_org + xiter->height)
				{
					cw->src.x -= xiter->x_org;
					cw->src.y -= xiter->y_org;
				}
				xiter++;
			}
#endif /* CFG_XINERAMA */

		// assumed horizontal panel
		if (cw->src.width >= cw->src.height) {
			// assumed top panel
			if (cw->src.y < mw->height / 2.0) {
				*y1 = MAX(*y1, cw->src.y + cw->src.height);
			}
			// assumed bottom panel
			else {
				*y2 = MIN(*y2, cw->src.y);
			}
		}
		// assumed vertical panel
		else {
			// assumed left panel
			if (cw->src.x < mw->width / 2.0) {
				*x1 = MAX(*x1, cw->src.x + cw->src.width);
			}
			// assumed right panel
			else {
				*x2 = MIN(*x2, cw->src.x);
			}
		}
	}

	*x2 = mw->width - *x2;
	*y2 = mw->height - *y2;

	printfdf(false,"(): panel framing calculations: (%d,%d) (%d,%d)", *x1, *y1, *x2, *y2);
}

static void
transportPanelToActiveMonitor(ClientWin *cw)
{
#ifdef CFG_XINERAMA
	int midx = cw->src.x + cw->src.width / 2;
	int midy = cw->src.y + cw->src.height / 2;
	MainWin *mw = cw->mainwin;
	XineramaScreenInfo *xiter = mw->xin_info;

	for (int i = 0; i < mw->xin_screens; ++i) {
		if (xiter->x_org <= midx && midx < xiter->x_org + xiter->width
				&& xiter->y_org <= midy && midy < xiter->y_org + xiter->height) {
			break;
		}
		xiter++;
	}

	if (xiter < mw->xin_info + mw->xin_screens) {
		cw->src.x -= xiter->x_org;
		cw->src.y -= xiter->y_org;
	}

	if (xiter < mw->xin_info + mw->xin_screens
			&& xiter->x_org == mw->x && xiter->y_org == mw->y)
		return;

	if (cw->src.width >= cw->src.height) {
		switch (mw->ps->o.horizontalPanelAlignment) {
			case ALIGN_LEFT:
				break;
			case ALIGN_RIGHT:
				cw->src.x = mw->width - cw->src.width - cw->src.x;
				break;
			case ALIGN_MID:
				cw->src.x = (mw->width - cw->src.width) / 2;
				break;
		}
	}
	else {
		switch (mw->ps->o.verticalPanelAlignment) {
			case ALIGN_LEFT:
				break;
			case ALIGN_RIGHT:
				cw->src.y = mw->height - cw->src.height - cw->src.y;
				break;
			case ALIGN_MID:
				cw->src.y = (mw->height - cw->src.height) / 2;
				break;
		}
	}
#endif /* CFG_XINERAMA */
}

// Captions are in screen pixels while the layout uses unscaled window
// coordinates. Separate vertically adjacent tiles before the first frame.
static void reserve_captions(MainWin *mw, int width, int height, int origin)
{
	if (!mw->clientondesktop || !mw->label_font || !mw->ps->o.tooltip_show ||
			mw->ps->o.mode != PROGMODE_EXPOSE || !mw->ps->o.pseudoTrans) return;
	int gap = mw->label_font->ascent + mw->label_font->descent + 5 +
			MAX(0, mw->ps->o.tooltip_offsetY) + 10;
	dlist *rows = dlist_first(dlist_dup(mw->clientondesktop));
	dlist_sort(rows, sort_cw_by_row, NULL);
	int *top = calloc(dlist_len(rows), sizeof(*top));
	if (!top) { dlist_free(rows); return; }
	float scale = mw->multiplier;
	for (int pass = 0; pass < 12 && scale > 0; ++pass) {
		int bottom = 0, i = 0;
		foreach_dlist (rows) {
			ClientWin *cw = iter->data;
			top[i] = (int)(cw->y * scale);
			int j = 0;
			for (dlist *p = rows; p != iter; p = p->next, ++j) {
				ClientWin *above = p->data;
				if (above->x >= cw->x + (int)cw->src.width ||
						cw->x >= above->x + (int)above->src.width) continue;
				int next = top[j] + (int)(above->src.height * scale) + gap;
				top[i] = MAX(top[i], next);
			}
			int edge = top[i] + (int)(cw->src.height * scale) + gap;
			bottom = MAX(bottom, edge);
			++i;
		}
		if (bottom <= height - 8) {
			i = 0;
			foreach_dlist (rows) {
				ClientWin *cw = iter->data;
				cw->y = (int)lround(top[i++] / scale);
			}
			mw->xoff += (int)(width * (mw->multiplier - scale) / 2);
			mw->yoff = origin + (height - bottom)/2;
			mw->multiplier = scale;
			break;
		}
		scale *= (height - 10.0f) / bottom;
	}
	free(top);
	dlist_free(rows);
}

static void
init_multiplier(MainWin *mw, unsigned int newwidth, unsigned int newheight,
		bool upscaleWindows, int gap)
{
	int x1=0, y1=0, x2=0, y2=0;
	calculatePanelBorders(mw, &x1, &y1, &x2, &y2);
	newwidth += x1 + x2;
	newheight += y1 + y2;

	float multiplier = (float) (mw->width - gap * mw->distance
			- x1 - x2) / newwidth;
	if (multiplier * newheight > mw->height - gap * mw->distance)
		multiplier = (float) (mw->height - gap * mw->distance
				- y1 - y2) / newheight;

	if (!upscaleWindows)
		multiplier = MIN(multiplier, 1.0f);

	int xoff = (mw->width - x1 - x2 - (float)(newwidth
				- x1 - x2) * multiplier) / 2;
	int yoff = (mw->height - y1 - y2 - (float)(newheight
				- y1 - y2) * multiplier) / 2;

	mw->multiplier = multiplier;
	mw->xoff = xoff + x1;
	mw->yoff = yoff + y1;
	if (gap == 2) reserve_captions(mw, newwidth - x1 - x2, mw->height - y1 - y2, y1);
}

static void
init_layout(MainWin *mw, enum layoutmode layout, Window leader)
{
	unsigned int newwidth = 100, newheight = 100;
	if (mw->clientondesktop) {
		long layout_start = frame_us();
		layout_run(mw, mw->clientondesktop, &newwidth, &newheight, layout);
		if (getenv("SKIPPY_TIMING"))
			fprintf(stderr, "layout %ld us\n", frame_us() - layout_start);
	}

	init_multiplier(mw, newwidth, newheight, mw->ps->o.upscaleWindows, 2);
	init_focus(mw, layout, leader);
}

static void
init_paging_layout(MainWin *mw, enum layoutmode layout, Window leader)
{
	int screencount = wm_get_desktops(mw->ps);
	if (screencount == -1)
		screencount = 1;
	int desktop_dim = ceil(sqrt(screencount));

	int desktop_width = mw->width;
	int desktop_height = mw->height;

#ifdef CFG_XINERAMA
	printfdf(false,"(): detecting %d screens and %d virtual desktops",
			mw->xin_screens, screencount);

	int minx = INT_MAX;
	int miny = INT_MAX;
	int maxx = INT_MIN;
	int maxy = INT_MIN;

	{
		XineramaScreenInfo *iter = mw->xin_info;
		for (int i = 0; i < mw->xin_screens; ++i)
		{
			minx = MIN(minx, iter->x_org);
			miny = MIN(miny, iter->y_org);
			maxx = MAX(maxx, iter->x_org + iter->width);
			maxy = MAX(maxy,  iter->y_org +iter->height);

			iter++;
		}
	}

	desktop_width = maxx - minx;
	desktop_height = maxy - miny;
#endif /* CFG_XINERAMA */

	// the paging layout is rectangular
	// such that screenwidth == ceil(sqrt(screencount))
	// and the screenheight == ceil(screencount / screenwidth)
	int screenwidth = desktop_dim;
	int screenheight = ceil((float)screencount / (float)screenwidth);

	foreach_dlist (mw->clientondesktop) {
		ClientWin *cw = (ClientWin *) iter->data;
		int win_desktop = wm_get_window_desktop(mw->ps, cw->wid_client);
		int current_desktop = wm_get_current_desktop(mw->ps);
		if (win_desktop == -1)
			win_desktop = current_desktop;

		int win_desktop_x = win_desktop % screenwidth;
		int win_desktop_y = win_desktop / screenwidth;

		int current_desktop_x = current_desktop % screenwidth;
		int current_desktop_y = current_desktop / screenwidth;

		cw->x = cw->src.x + win_desktop_x * (desktop_width + mw->distance);
		cw->y = cw->src.y + win_desktop_y * (desktop_height + mw->distance);

		cw->src.x += (win_desktop_x - current_desktop_x) * (desktop_width + mw->distance);
		cw->src.y += (win_desktop_y - current_desktop_y) * (desktop_height + mw->distance);
	}


	unsigned int totalwidth = screenwidth * (desktop_width + mw->distance) - mw->distance;
	unsigned int totalheight = screenheight * (desktop_height + mw->distance) - mw->distance;
	init_multiplier(mw, totalwidth, totalheight, false, 1);
	mw->desktoptransform.matrix[0][0] = 1.0;
	mw->desktoptransform.matrix[0][1] = 0.0;
	mw->desktoptransform.matrix[0][2] = mw->xoff;
	mw->desktoptransform.matrix[1][0] = 0.0;
	mw->desktoptransform.matrix[1][1] = 1.0;
	mw->desktoptransform.matrix[1][2] = mw->yoff;
	mw->desktoptransform.matrix[2][0] = 0.0;
	mw->desktoptransform.matrix[2][1] = 0.0;
	mw->desktoptransform.matrix[2][2] = 1.0;

	// create windows which represent each virtual desktop
	int current_desktop = wm_get_current_desktop(mw->ps);
	for (int j=0, k=0; j<screenheight; j++) {
		for (int i=0; i<screenwidth && k<screencount; i++) {
			int desktop_idx = screenwidth * j + i;
			XSetWindowAttributes sattr = {
				.event_mask = ButtonPressMask | ButtonReleaseMask | KeyPressMask
					| KeyReleaseMask | PointerMotionMask | FocusChangeMask,
				//.override_redirect = false,
                // exclude window frame
			};
			Window desktopwin = XCreateWindow(mw->ps->dpy,
					mw->window,
					0, 0, 1, 1,
					0, 0, InputOnly, CopyFromParent,
					CWEventMask, &sattr);
			if (!desktopwin) {
				printfef(true, "(): X11 window creation failed");
				exit(1);
			}

			if (!mw->desktopwins)
				mw->desktopwins = dlist_add(NULL, (void*)desktopwin);
			else
				mw->desktopwins = dlist_add(mw->desktopwins, (void*)desktopwin);

			ClientWin *cw = clientwin_create(mw, desktopwin, None);
			if (!cw) {
				printfef(true, "(): X11 window creation failed");
				exit(1);
			}

			cw->slots = desktop_idx;
			cw->mode = CLIDISP_DESKTOP;

			{
				unsigned char *str = wm_get_desktop_name(mw->ps, desktop_idx);
				char *str1 = "skippy-xd page ";
				char *str2 = malloc(sizeof(char)
						* (strlen(str1) + strlen((char*) str) + 1));
				strcpy(str2, str1);
				strcat(str2, (char*) str);
				wm_wid_set_info(cw->mainwin->ps, cw->mini.window, (char *) str2, None);
				free(str);
				free(str2);
			}

			cw->zombie = false;

			cw->x = cw->src.x = (i * (desktop_width + mw->distance)) * mw->multiplier;
			cw->y = cw->src.y = (j * (desktop_height + mw->distance)) * mw->multiplier;
			cw->src.width = desktop_width;
			cw->src.height = desktop_height;

			clientwin_prepmove(cw);
			clientwin_move(cw, mw->multiplier, mw->xoff, mw->yoff, 1);

			if (mw->ps->o.tooltip_show) {
				if (cw->tooltip)
					tooltip_destroy(cw->tooltip);
				cw->tooltip = tooltip_create(cw->mainwin);
			}

			if (!mw->dminis)
				mw->dminis = dlist_add(NULL, cw);
			else
				dlist_add(mw->dminis, cw);

			XRaiseWindow(mw->ps->dpy, cw->mini.window);

			if (cw->slots == current_desktop) {
				mw->client_to_focus = cw;
				mw->client_to_focus->focused = 1;

				{
					dlist *iter = dlist_find(mw->clientondesktop, clientwin_cmp_func, (void *) leader);
					if (!iter) {
						mw->client_to_focus_on_cancel = NULL;
					}
					else {
						mw->client_to_focus_on_cancel = (ClientWin *) iter->data;
					}
				}
			}
			k++;
		}
	}

	mw->focuslist = dlist_dup(mw->dminis);
}

static void
desktopwin_map(ClientWin *cw)
{
	MainWin *mw = cw->mainwin;
	session_t *ps = mw->ps;

	free_damage(ps, &cw->damage);
	free_pixmap(ps, &cw->pixmap);

	if (ps->o.pseudoTrans) {
		mainwin_restore_background(mw);
		XUnmapWindow(ps->dpy, cw->mini.window);
	}

	if (cw->origin)
		free_picture(ps, &cw->origin);
	if (ps->o.pseudoTrans) {
		XRenderPictureAttributes pa = { };
		cw->origin = XRenderCreatePicture(ps->dpy,
				mw->window, mw->format, CPSubwindowMode, &pa);
	}
	else {
		cw->origin = cw->pict_filled->pict;
	}
	XRenderSetPictureFilter(ps->dpy, cw->origin, FilterBest, 0, 0);

	if (ps->o.pseudoTrans)
	{
		mw->desktoptransform.matrix[0][2] += cw->mini.x - mw->xoff;
		mw->desktoptransform.matrix[1][2] += cw->mini.y - mw->yoff;
		XRenderSetPictureTransform(ps->dpy, cw->origin, &mw->desktoptransform);
		mw->desktoptransform.matrix[0][2] -= cw->mini.x - mw->xoff;
		mw->desktoptransform.matrix[1][2] -= cw->mini.y - mw->yoff;
	}

	cw->focused = cw == mw->client_to_focus;
	
	clientwin_render(cw);

	XMapWindow(ps->dpy, cw->mini.window);
	XRaiseWindow(ps->dpy, cw->mini.window);
	cw->mapped = true;

	if (ps->o.pseudoTrans)
		mainwin_render_borders(mw);

	if (ps->o.tooltip_show)
		clientwin_tooltip(cw);
}

// Batch the viewability queries for one-shot Expose. For hidden clients
// retain XGetWindowAttributes so the cached frame dimensions are checked.
static void prefetch_visible(MainWin *mw)
{
	xcb_connection_t *c = XGetXCBConnection(mw->ps->dpy);
	if (!c || !mw->clientondesktop) return;
	xcb_get_window_attributes_cookie_t *q = calloc(dlist_len(mw->clientondesktop), sizeof(*q));
	if (!q) return;
	size_t i = 0;
	foreach_dlist (mw->clientondesktop) {
		ClientWin *cw = iter->data;
		q[i++] = xcb_get_window_attributes(c, cw->src.window);
	}
	Screen *screen = ScreenOfDisplay(mw->ps->dpy, mw->ps->screen);
	i = 0;
	foreach_dlist (mw->clientondesktop) {
		ClientWin *cw = iter->data;
		xcb_get_window_attributes_reply_t *r = xcb_get_window_attributes_reply(c, q[i++], NULL);
		if (r && r->map_state == XCB_MAP_STATE_VIEWABLE) {
			for (int k = 0; k < screen->ndepths && !cw->visible_visual; ++k) {
				Depth *depth = &screen->depths[k];
				for (int j = 0; j < depth->nvisuals; ++j) {
					if (depth->visuals[j].visualid == r->visual) {
						cw->visible_visual = &depth->visuals[j];
						break;
					}
				}
			}
		}
		free(r);
	}
	free(q);
}

static void
skippy_activate(MainWin *mw, enum layoutmode layout, Window leader)
{
	check_click(false);
	mainwin_update(mw);

	mw->client_to_focus = NULL;

	count_and_filter_clients(mw);
	if (layout == LAYOUTMODE_EXPOSE && !mw->ps->o.runAsDaemon)
		prefetch_visible(mw);
	foreach_dlist(mw->clients) {
		ClientWin *cw = iter->data;
		check_click(false);
		// One-shot Expose never displays filtered clients.
		if (layout == LAYOUTMODE_EXPOSE && !mw->ps->o.runAsDaemon &&
				!dlist_find(mw->clientondesktop, clientwin_cmp_func, cw) &&
				!dlist_find(mw->panels, clientwin_cmp_func, cw))
			continue;
		clientwin_update3(cw);
		// clientwin_validate_panel already classified every client.
		if (cw->paneltype == WINTYPE_PANEL || cw->paneltype == WINTYPE_DESKTOP)
			clientwin_update2(cw);
	}

	if (layout == LAYOUTMODE_PAGING)
		init_paging_layout(mw, layout, leader);
	else
		init_layout(mw, layout, leader);

	// Preserve the layout and keyboard order. Only change the paint order.
	if (layout == LAYOUTMODE_EXPOSE && mw->ps->o.pseudoTrans) {
		dlist *layers = paint_order(mw, NULL);
		dlist_free(mw->clientondesktop);
		mw->clientondesktop = layers;
		mw->fixed_size = getenv("SKIPPY_FIXED_SIZE") != NULL;
		cache_opaque_core(mw);
	}

	foreach_dlist(mw->clientondesktop) {
		ClientWin *cw = iter->data;
		cw->src.x -= mw->x;
		cw->src.y -= mw->y;
		cw->x *= mw->multiplier;
		cw->y *= mw->multiplier;
		if (cw->paneltype != WINTYPE_PANEL && cw->paneltype != WINTYPE_DESKTOP)
			clientwin_update2(cw);
	}

	foreach_dlist(mw->panels) {
		ClientWin *cw = iter->data;
		if (cw->paneltype == WINTYPE_PANEL)
			transportPanelToActiveMonitor(cw);
		if (cw->paneltype == WINTYPE_DESKTOP) {
			cw->src.x -= mw->x;
			cw->src.y -= mw->y;
		}
		clientwin_prepmove(cw);
		clientwin_move(cw, 1, 0, 0, 0);
	}
}

static void
mainloop(session_t *ps, bool activate_on_start) {
	MainWin *mw = NULL;
	bool die = false;
	bool activate = activate_on_start;
	bool pending_damage = false;
	long last_rendered = 0L;
	long animation_epoch = 0, next_frame = 0;
	enum layoutmode layout = LAYOUTMODE_EXPOSE;
	bool toggling = !ps->o.pivotkey;
	bool animating = activate;
	long first_animated = 0L;
	bool first_animating = false;
	pid_t trigger_client = 0;
	bool switchdesktop = false;

	switch (ps->o.mode) {
		case PROGMODE_SWITCH:
			layout = LAYOUTMODE_SWITCH;
		case PROGMODE_EXPOSE:
			layout = LAYOUTMODE_EXPOSE;
			break;
		case PROGMODE_PAGING:
			layout = LAYOUTMODE_PAGING;
			break;
		default:
			ps->o.mode = PROGMODE_EXPOSE;
			layout = LAYOUTMODE_EXPOSE;
			break;
	}

	// The standalone launcher holds a private FIFO open on descriptor 9.
	// A second shortcut invocation writes one byte, waking poll without
	// sending a synthetic key to the application that happens to have focus.
	int toggle_fd = activate_on_start && getenv("SKIPPY_TOGGLE_FD9") ? 9 : -1;
	Window original = None, original_input = None;
	int original_revert = RevertToParent;
	if (toggle_fd >= 0) {
		XGetInputFocus(ps->dpy, &original_input, &original_revert);
		winprop_t active = wid_get_prop(ps, ps->root, _NET_ACTIVE_WINDOW, 1, XA_WINDOW, 32);
		original = winprop_get_int(&active);
		free_winprop(&active);
		if (!original) original = wm_get_focused(ps);
	}
	struct pollfd r_fd[3] = {
		{
			.fd = ConnectionNumber(ps->dpy),
			.events = POLLIN,
		},
		{
			.fd = ps->fd_pipe,
			.events = POLLIN,
		},
		{ .fd = toggle_fd, .events = POLLIN },
	};

	// Standalone Expose immediately populates all clients in skippy_activate.
	// Keep the daemon warm-up, as it also tracks hidden windows.
	if (!activate_on_start || layout != LAYOUTMODE_EXPOSE) {
		count_and_filter_clients(ps->mainwin);
		foreach_dlist(ps->mainwin->clients) {
			clientwin_update3((ClientWin *) iter->data);
			clientwin_update2((ClientWin *) iter->data);
		}
	}

	while (true) {
		// Clear revents in pollfd
		for (int i = 0; i < CARR_LEN(r_fd); ++i)
			r_fd[i].revents = 0;

		// Activation goes first, so that it won't be delayed by poll()
		if (!mw && activate) {
			assert(ps->mainwin);
			activate = false;

			ps->mainwin->exit_selected = false;
			skippy_activate(ps->mainwin, layout, original ? original : wm_get_focused(ps));
			if (layout != LAYOUTMODE_EXPOSE || !ps->o.pseudoTrans ||
                    ps->o.mode != PROGMODE_EXPOSE || ps->o.animationDuration <= 0)
                check_click(true);
			last_rendered = time_in_millis();
			mw = ps->mainwin;
			pending_damage = false;
			first_animated = time_in_millis();
			animation_epoch = next_frame = frame_us();
			if (getenv("SKIPPY_TIMING"))
				fprintf(stderr, "setup %ld us\n", animation_epoch - launch_us);
			first_animating = true;
		}
		if (mw)
			activate = false;

		// Main window destruction, before poll()
		if (mw && die) {
			printfdf(false,"(): selecting/canceling and returning to background");

			animating = false;

			// Resolve cancellation at exit, after the last hover event. Escape,
			// a background click and the launcher toggle share this path.
			if (mw->refocus && toggle_fd >= 0 && layout == LAYOUTMODE_EXPOSE) {
				dlist *item = original ? dlist_find(mw->clientondesktop,
						clientwin_cmp_func, (void *)original) : NULL;
				if (item) {
					mw->client_to_focus = item->data;
					mw->exit_selected = true;
					mw->refocus = false;
				} else {
					// The initial client may have closed during the overview.
					mw->client_to_focus_on_cancel = NULL;
					mw->refocus = true;
				}
			}

			bool focus_ready = false;
			if (mw->exit_selected && !mw->refocus && layout == LAYOUTMODE_EXPOSE &&
					ps->o.pseudoTrans && ps->o.animationDuration > 0 && ps->o.reverseEnabled && getenv("SKIPPY_REVERSE"))
				focus_ready = animate_selection(mw);
			mainwin_unmap(mw);
			if (mw->exit_layer) {
				XDestroyWindow(ps->dpy, mw->exit_layer);
				mw->exit_layer = None;
				mw->exit_visible = false;
				if (ps->o.fadeEnabled && getenv("SKIPPY_EXIT_FADE"))
					XDeleteProperty(ps->dpy, mw->window, XInternAtom(ps->dpy, "_NET_WM_WINDOW_OPACITY", False));
			}
			foreach_dlist(mw->clientondesktop) { clientwin_unmap((ClientWin *) iter->data); }
			XSync(ps->dpy, False);

			// Fall back to the original activation path if the WM declined.

			int selected = -1;
			if (mw->client_to_focus && layout != LAYOUTMODE_PAGING) {
				if (!mw->refocus) {
					dlist *iter = dlist_find(ps->mainwin->clients,
							clientwin_cmp_func,
							(void *) mw->client_to_focus);
					if (iter) {
						ClientWin *chosen = mw->client_to_focus;
						if (!focus_ready || wm_get_focused(ps) != chosen->wid_client)
							childwin_focus(chosen);
						else if (ps->o.moveMouse)
							XWarpPointer(ps->dpy, None, chosen->wid_client, 0, 0, 0, 0,
									chosen->src.width / 2, chosen->src.height / 2);
						if (chosen->wid_client == original)
							restore_child_focus(ps, original, original_input, original_revert);
						selected = chosen->wid_client;
					}
				}
				else {
					dlist *iter = dlist_find(ps->mainwin->clients,
							clientwin_cmp_func,
							(void *) mw->client_to_focus_on_cancel);
					if (iter) {
						childwin_focus(mw->client_to_focus_on_cancel);
						selected = mw->client_to_focus_on_cancel->wid_client;
					}
				}
			}

			if (mw->client_to_focus && layout == LAYOUTMODE_PAGING ) {
				if (!mw->refocus &&
						mw->client_to_focus->slots
						!= wm_get_current_desktop(ps)) {
					wm_set_desktop_ewmh(ps, mw->client_to_focus->slots);
					selected = mw->client_to_focus->slots;
				}
				else {
					if (mw->client_to_focus_on_cancel){
						childwin_focus(mw->client_to_focus_on_cancel);
					}
					else {
						// this trick does not work
						// when there is only one virtual desktop
						wm_set_desktop_ewmh(ps,
								(wm_get_current_desktop(ps)+1)
								% wm_get_desktops(mw->ps));
						wm_set_desktop_ewmh(ps, wm_get_current_desktop(ps));
					}
					selected = wm_get_current_desktop(ps);
				}
			}

			char pipe_return[1024];
			sprintf(pipe_return, "%i", selected);

			if (ps->o.multiselect)
			{
				pipe_return[0] = '\0';
				bool firstprint = true;
				dlist *iter = mw->clientondesktop;
				if (layout == LAYOUTMODE_PAGING)
					iter = mw->dminis;
				for (; iter; iter = iter->next) {
					ClientWin *cw = iter->data;
					unsigned long client = cw->wid_client;
					if (layout == LAYOUTMODE_PAGING)
						client = cw->slots;
					if (cw->multiselect) {
						char wid[1024];
						if (firstprint) {
							sprintf(pipe_return, "%lu", client);
							firstprint = false;
						}
						else {
							sprintf(wid, " %lu", client);
							strcat(pipe_return, wid);
						}
					}
				}
			}

			if (trigger_client != 0)
				returnToClient(ps, trigger_client, pipe_return);
			else
				printf("%s\n", pipe_return);

			ps->o.multiselect = false;
			mw->refocus = false;
			mw->client_to_focus = NULL;
			pending_damage = false;

			// Cleanup
			foreach_dlist (mw->clientondesktop) {
				ClientWin *cw = iter->data;
				cw->multiselect = false;
			}
			foreach_dlist (mw->dminis) {
				ClientWin *cw = iter->data;
				cw->multiselect = false;
			}

			dlist_free(mw->clientondesktop);
			mw->clientondesktop = 0;
			dlist_free(mw->focuslist);

			// free all mini desktop representations
			dlist_free_with_func(mw->dminis, (dlist_free_func) clientwin_destroy);
			mw->dminis = NULL;

			foreach_dlist (mw->desktopwins) {
				XDestroyWindow(ps->dpy, (Window) (iter->data));
			}
			dlist_free(mw->desktopwins);
			mw->desktopwins = NULL;

			foreach_dlist(mw->panels) {
				clientwin_unmap(iter->data);
			}

			// Catch all errors, but remove all events
			XSync(ps->dpy, False);
			XSync(ps->dpy, True);

			if (switchdesktop) {
				wm_set_desktop_ewmh(ps,
						(wm_get_current_desktop(ps) + ps->o.focus_initial)
						% wm_get_desktops(mw->ps));
				animating = activate = true;
				switchdesktop = false;
			}

			mw = NULL;
		}
		if (!mw)
			die = false;
		if (activate_on_start && !mw)
			return;

		// poll whether pivoting key is being pressed
		// if not, then die
		// the placement of this code allows MainWin not to map
		// so that previews may not show for switch
		// when the pivot key is held for only short time
		if (mw && !toggling)
		{
			bool pivotTerminate = false;
			char keys[32];
			XQueryKeymap(ps->dpy, keys);
			int slot = ps->o.pivotkey / 8;
			char mask = 1 << (ps->o.pivotkey % 8);
			pivotTerminate = !(keys[slot] & mask);

			if (pivotTerminate)
				die = true;
		}

		// animation!
		if (mw && animating) {
			long now = frame_us();
			long motion_us = now - animation_epoch;
			if (layout == LAYOUTMODE_EXPOSE && mw->presented && mw->refresh_start &&
					mw->refresh_last >= mw->refresh_start && motion_us < ps->o.animationDuration * 1000L + 50000)
			{
				// Fit the interpolation to whole refresh intervals, including
				// the final handoff, without rounding each step to milliseconds.
				const double fps = ps->o.animationRefresh;
				long duration = ps->o.animationDuration * 1000L;
				long intervals = MAX(1L, lround(duration * fps / 1000000.0));
				long elapsed = (long)(mw->refresh_last - mw->refresh_start);
				motion_us = lround((elapsed * fps / 1000000.0 + 1.0) * duration / intervals);
			}
			int timeslice = (motion_us + 100) / 1000;
			int starttime = 0;
			int stabletime = ps->o.animationDuration;
			if (layout == LAYOUTMODE_SWITCH) {
				if (ps->o.switchWaitDuration == 0) {
					starttime = stabletime = timeslice + 1;
				}
				else if (ps->o.switchLayout == LAYOUT_XD) {
					starttime = ps->o.switchWaitDuration + 1;
					stabletime = ps->o.switchWaitDuration;
				}
				else if (ps->o.switchLayout == LAYOUT_COSMOS) {
					starttime += ps->o.switchWaitDuration;
					stabletime += ps->o.switchWaitDuration;
				}
			}
			if (now >= next_frame && starttime <= timeslice && timeslice < stabletime) {
				if (!mw->mapped && !(ps->o.pseudoTrans && ps->o.mode == PROGMODE_EXPOSE))
					mainwin_map(mw);

				if (first_animating) {
					foreach_dlist (mw->clientondesktop) {
						ClientWin *cw = iter->data;
						clientwin_prepmove(cw);
					}
					if (!(ps->o.pseudoTrans && ps->o.mode == PROGMODE_EXPOSE))
						foreach_dlist (mw->panels) {
						ClientWin *cw = iter->data;
						clientwin_map(cw);
					}

					first_animating = false;
				}

				if (layout == LAYOUTMODE_SWITCH
				&& ps->o.switchLayout == LAYOUT_COSMOS)
					timeslice -= ps->o.switchWaitDuration;

				anime(ps->mainwin, ps->mainwin->clients,
					(layout == LAYOUTMODE_EXPOSE ? motion_us / 1000.0f : (float)timeslice) / ps->o.animationDuration);
				if (click_ready_us) {
                    now = animation_epoch = click_ready_us;
                    first_animated = time_in_millis();
                    click_ready_us = 0;
                }
				// Bound X11 backlog and schedule against the original timeline.
				if (!mw->presented) XSync(ps->dpy, False);
				last_rendered = time_in_millis();
				const double fps = ps->o.animationRefresh;
				long tick = (long)((now - animation_epoch) * fps / 1000000.0) + 1;
				next_frame = mw->presented ? now : animation_epoch + (long)ceil(tick * 1000000.0 / fps);
				if (getenv("SKIPPY_TIMING"))
					fprintf(stderr, "frame %ld us, X11 %ld us\n", now - animation_epoch, frame_us() - now);
			}
			else if (timeslice >= stabletime) {
                check_click(true);
				if (!mw->mapped)
					mainwin_map(mw);

				if (first_animating) {
					foreach_dlist (mw->clientondesktop) {
						ClientWin *cw = iter->data;
						clientwin_prepmove(cw);
					}
					foreach_dlist (mw->panels) {
						ClientWin *cw = iter->data;
						clientwin_map(cw);
					}

					first_animating = false;
				}

				if (layout == LAYOUTMODE_PAGING && mw->ps->o.preservePages) {
					foreach_dlist (mw->dminis) {
						ClientWin *cw = (ClientWin *) iter->data;
#ifdef CFG_XINERAMA
						XineramaScreenInfo *iter = mw->xin_info;
						for (int i = 0; i < mw->xin_screens; ++i)
						{
							int s_x = iter->x_org * mw->multiplier + cw->x;
							int s_y = iter->y_org * mw->multiplier + cw->y;
							int s_w = iter->width * mw->multiplier - ps->o.leftFrameBorder;
							int s_h = iter->height * mw->multiplier - ps->o.topFrameBorder;

							XRoundedRectComposite(mw->ps,
									mw->ps->o.from, mw->background,
									s_x + mw->xoff + mw->x + ps->o.leftFrameBorder,
									s_y + mw->yoff + mw->y + ps->o.topFrameBorder,
									s_x + mw->xoff + ps->o.leftFrameBorder,
									s_y + mw->yoff + ps->o.topFrameBorder,
									s_w,
									s_h,
									ps->o.cornerRadius * mw->multiplier);
							iter++;
						}
#else
						XRoundedRectComposite(mw->ps,
								mw->ps->o.from, mw->background,
								cw->x + mw->xoff + mw->x + ps->o.leftFrameBorder,
								cw->y + mw->yoff + mw->y + ps->o.topFrameBorder,
								cw->x + mw->xoff + ps->o.leftFrameBorder,
								cw->y + mw->yoff + ps->o.topFrameBorder,
								cw->src.width * mw->multiplier,
								cw->src.height * mw->multiplier,
								ps->o.cornerRadius * mw->multiplier);
#endif /* CFG_XINERAMA */
						XClearWindow(ps->dpy, mw->window);
					}
				}

				anime(ps->mainwin, ps->mainwin->clients, 1);
				mainwin_render_borders(mw);
				animating = false;
				last_rendered = time_in_millis();

				if (layout == LAYOUTMODE_PAGING) {
					foreach_dlist (mw->dminis) {
						clientwin_update2(iter->data);
						desktopwin_map(((ClientWin *) iter->data));
					}
					if (!ps->o.pseudoTrans)
						mainwin_render_borders(mw);
				}

				XFlush(ps->dpy);

				focus_miniw_adv(ps, mw->client_to_focus,
						ps->o.moveMouse);
			}

			if (layout != LAYOUTMODE_SWITCH ||
					!(ps->o.switchCycleDuringWait || ps->o.switchWaitDuration == 0))
				{
					if (animating) {
						long due = MIN(next_frame, animation_epoch + stabletime * 1000L);
						long wait_us = due - frame_us();
						if (wait_us > 0) {
							struct timespec delay = {0, wait_us * 1000L};
							nanosleep(&delay, NULL);
						}
					}
					continue;
				}
		}

		if (layout != LAYOUTMODE_SWITCH
				&& !toggling && ps->o.pivotLockingTime > 0
				&& time_in_millis() >= first_animated + ps->o.pivotLockingTime) {
			printfdf(false, "(): pivot locking at %d", ps->o.pivotLockingTime);
			toggling = true;
		}

		// Process X events
		int num_events = 0;
		XEvent ev = { };
		while ((num_events = XEventsQueued(ps->dpy, QueuedAfterReading)))
		{
			XNextEvent(ps->dpy, &ev);

#ifdef DEBUG_EVENTS
			ev_dump(ps, mw, &ev);
#endif
			Window wid = ev_window(ps, &ev);

			if (mw && MotionNotify == ev.type)
			{
				// when mouse move within a client window, focus on it
				if (wid) {
					dlist *iter = mw->clientondesktop;
					if (layout == LAYOUTMODE_PAGING)
						iter = mw->dminis;
					for (; iter; iter = iter->next) {
						ClientWin *cw = (ClientWin *) iter->data;
						if (cw->mini.window == wid) {
							if (!(POLLIN & r_fd[1].revents)) {
								die = clientwin_handle(cw, &ev);
							}
						}
					}
				}

				// Speed up responsiveness when the user is moving the mouse around
				// The queue gets filled up with consquetive MotionNotify events
				// discard all except the last MotionNotify event in a contiguous block of MotionNotify events

				num_events--;
				XEvent ev_next = { };
				while(num_events > 0)
				{
					XPeekEvent(ps->dpy, &ev_next);

					if(ev_next.type != MotionNotify)
						break;

					XNextEvent(ps->dpy, &ev);
					wid = ev_window(ps, &ev);

					num_events--;
				}
			}
			else if (mw && ev.type == DestroyNotify) {
				printfdf(false, "(): else if (ev.type == DestroyNotify) {");
				count_and_filter_clients(ps->mainwin);
				if (!mw->clientondesktop) {
					printfdf(false, "(): Last client window destroyed/unmapped, "
							"exiting.");
					die = true;
					mw->client_to_focus = NULL;
				}
			}
			else if (!mw && (ev.type == ConfigureNotify || ev.type == PropertyNotify)) {
				printfdf(false,
						"(): else if (ev.type == ConfigureNotify || ev.type == PropertyNotify) {");
				dlist *iter = (wid ? dlist_find(ps->mainwin->clients, clientwin_cmp_func, (void *) wid): NULL);
				ClientWin *cw = NULL;
				if (iter)
					cw = (ClientWin *) iter->data;
				if (cw) {
					clientwin_update(cw);
					if (ev.type == PropertyNotify) {
						clientwin_update3(cw);
						clientwin_update2(cw);
					}
				}
				num_events--;
				XEvent ev_next = { };
				while (num_events > 0)
				{
					XPeekEvent(ps->dpy, &ev_next);
					if (ev_next.type != ConfigureNotify
							&& ev_next.type != PropertyNotify)
						break;
					XNextEvent(ps->dpy, &ev);
					num_events--;
				}
            }
			else if (ev.type == CreateNotify || ev.type == MapNotify) {
				printfdf(false, "(): else if (ev.type == CreateNotify || ev.type == MapNotify) {");
				count_and_filter_clients(ps->mainwin);
				dlist *iter = (wid ? dlist_find(ps->mainwin->clients, clientwin_cmp_func, (void *) wid): NULL);

				if (iter) {
					ClientWin *cw = (ClientWin *) iter->data;
					clientwin_update3(cw);
					clientwin_update2(cw);
					cw->damaged = true;
				}
				num_events--;

				{
					XEvent ev_next = { };
					while(num_events > 0)
					{
						XPeekEvent(ps->dpy, &ev_next);
						if (ev_next.type != CreateNotify && ev_next.type != MapNotify
						 && ev_next.type != VisibilityNotify && ev_next.type != ConfigureNotify
						 && ev_next.type != PropertyNotify && ev_next.type != Expose
						 && ev_next.type != FocusIn && ev_next.type != FocusOut
						 && ev_next.type != UnmapNotify && ev_next.type != ReparentNotify
						 && ev_next.type != ps->xinfo.damage_ev_base + XDamageNotify)
							break;

						XNextEvent(ps->dpy, &ev);
						wid = ev_window(ps, &ev);
						num_events--;

						dlist *iter = (wid ? dlist_find(ps->mainwin->clients,
								clientwin_cmp_func, (void *) wid): NULL);
						if (iter) {
							ClientWin *cw = (ClientWin *) iter->data;
							cw->damaged = true;
						}
					}
				}

				pending_damage = true;
			}
			else if (mw && (ps->xinfo.damage_ev_base + XDamageNotify == ev.type)) {
				//printfdf(false, "(): else if (ev.type == XDamageNotify) {");
				pending_damage = true;
				dlist *iter = dlist_find(ps->mainwin->clients,
						clientwin_cmp_func, (void *) wid);
				if (iter) {
					((ClientWin *)iter->data)->damaged = true;
				}
				num_events--;

				{
					int ev_prev = ev.type;
					XEvent ev_next = { };
					while (num_events > 0)
					{
						XPeekEvent(ps->dpy, &ev_next);
						Window wid2 = ev_window(ps, &ev_next);

						if(ev_next.type != ev_prev || wid2 != wid)
							break;

						XNextEvent(ps->dpy, &ev);
						num_events--;
					}
				}
			}
			else if (mw && wid == mw->window && !die) {
				die = mainwin_handle(mw, &ev);
			}
			else if (mw && wid) {
				bool processing = true;
				dlist *iter = mw->clientondesktop;
				if (layout == LAYOUTMODE_PAGING)
					iter = mw->dminis;
				for (; iter && processing; iter = iter->next) {
					ClientWin *cw = (ClientWin *) iter->data;
					if (cw->mini.window == wid) {
						if (!(POLLIN & r_fd[1].revents)
								&& ((layout != LAYOUTMODE_PAGING)
								// do not process these excessive paging events
								|| (ev.type != Expose
								 && ev.type != GraphicsExpose
								 && ev.type != MotionNotify
								 && ev.type != EnterNotify
								 && ev.type != LeaveNotify
								 && ev.type != CreateNotify
								 && ev.type != CirculateNotify
								 && ev.type != ConfigureNotify
								 && ev.type != GravityNotify
								 && ev.type != ReparentNotify
								))) {

							die = clientwin_handle(cw, &ev);
							if (layout == LAYOUTMODE_PAGING) {
								cw->damaged = true;
								pending_damage = true;
							}
						}
						processing = false;
					}
				}
				for (iter = mw->panels; iter && processing; iter = iter->next) {
					ClientWin *cw = (ClientWin *) iter->data;
					if (cw->mini.window == wid) {
						die = mainwin_handle(mw, &ev);
						processing = false;
					}
				}
			}
		}

		if (mw && ps->o.enforceFocus) {
			Window focus;
			int revert;
			XGetInputFocus(ps->dpy, &focus, &revert);

			if (mw->client_to_focus) {
				if (focus != mw->window
				 && focus != mw->client_to_focus->mini.window) {
					printfdf(false, "(): skippy-xd focus stolen... take back focus");
					XSetInputFocus(ps->dpy, mw->client_to_focus->mini.window,
							RevertToParent, CurrentTime);
					XSync(ps->dpy, False);
					mw->client_to_focus->focused = true;
					clientwin_render(mw->client_to_focus);
					mainwin_render_borders(mw);
				}
			}
			else {
				if (focus != mw->window) {
					printfdf(false, "(): skippy-xd focus stolen... take back focus");
					XSetInputFocus(ps->dpy, mw->window, RevertToParent, CurrentTime);
				}
			}
		}

		// Do delayed painting if it's active
		if (mw && pending_damage && !die) {
			//printfdf(false, "(): delayed painting");
			pending_damage = false;
			foreach_dlist(mw->clientondesktop) {
				if (((ClientWin *) iter->data)->damaged)
					clientwin_repair(iter->data);
			}

			foreach_dlist(mw->panels) {
				clientwin_repair((ClientWin *) iter->data);
			}

			if (layout == LAYOUTMODE_PAGING) {
				foreach_dlist (mw->dminis) {
					ClientWin *cw = (ClientWin *) iter->data;
					// with pseudo-transparency,
					// some desktops never receive refresh events
					// so we need to refresh all desktops
					if (cw->damaged || ps->o.pseudoTrans) {
						if (ps->o.pseudoTrans) {
							clientwin_update2(cw);
							desktopwin_map(cw);
						}
						if (ps->o.tooltip_show)
							tooltip_draw(cw->tooltip,
									ps->o.multiselect? cw->multiselect: cw->focused);
						cw->damaged = false;
					}
				}
			}
			last_rendered = time_in_millis();
		}

		// Discards all events so that poll() won't constantly hit data to read
		//XSync(ps->dpy, True);
		//assert(!XEventsQueued(ps->dpy, QueuedAfterReading));

		last_rendered = time_in_millis();
		XFlush(ps->dpy);

		// Poll for events
		int timeout = -1;
		if (mw && (!toggling || mw->pressed_key || mw->pressed_mouse)) {
			timeout = (1.0 / 60.0) * 1000.0 + time_in_millis() - last_rendered;
			if (timeout < 0)
				timeout = 0;
		}
		// A selection is already queued. Do not sleep before animate_selection.
		if (animating || die)
			timeout = 0;
		poll(r_fd, CARR_LEN(r_fd), timeout);
		if (r_fd[2].revents & POLLNVAL) r_fd[2].fd = -1;
		if (mw && !die && !animating && (r_fd[2].revents & POLLIN)) {
			char cmd;
			if (read(toggle_fd, &cmd, 1) == 1 && cmd == 't') {
				mw->refocus = true;
				die = true;
				continue;
			}
		}

		// Handle daemon commands
		if (POLLIN & r_fd[1].revents) {
			int cmdlen = 0, increment = 0;
			char *pipestr = receive_string_in_daemon_via_fifo(ps, r_fd, &cmdlen);
			char *pipestr2 = pipestr;

			while (cmdlen > 0) {
				char nparams=0, *param=0, **str=0;
				pid_t pid = 0;
				char piped_input = read_fifo_command(pipestr2, cmdlen, &increment,
						&pid, &nparams, &param, &str);
				printfdf(false, "(): Received pipe command: %d from %010i",
						piped_input, pid);

				if (piped_input & PIPECMD_EXIT_DAEMON) {
					printfdf(true, "(): Exit command received, killing daemon...");
					unlink(ps->o.pipePath);

					returnToClient(ps, pid, "-1");

					return;
				}

				for (int i=0; i<nparams; i++) {
					if (param[i] == PIPEPRM_RELOAD_CONFIG_PATH) {
						if (ps->o.config_path)
							free(ps->o.config_path);
						ps->o.config_path = mstrdup(str[i]);
						load_config_file(ps);
						mainwin_reload(ps, ps->mainwin);
					}
					if (param[i] == PIPEPRM_RELOAD_CONFIG) {
						load_config_file(ps);
						mainwin_reload(ps, ps->mainwin);
					}
				}

				ps->o.focus_initial = -((piped_input & PIPECMD_PREV) > 0)
					+ ((piped_input & PIPECMD_NEXT) > 0);

				if (!mw /*|| !mw->mapped*/)
				{
					bool forget_activating = false;
					if (piped_input & PIPECMD_SWITCH) {
						ps->o.mode = PROGMODE_SWITCH;
						layout = LAYOUTMODE_SWITCH;
					}
					else if (piped_input & PIPECMD_EXPOSE) {
						ps->o.mode = PROGMODE_EXPOSE;
						layout = LAYOUTMODE_EXPOSE;
					}
					else if (piped_input & PIPECMD_PAGING) {
						ps->o.mode = PROGMODE_PAGING;
						layout = LAYOUTMODE_PAGING;
					}
					else
						forget_activating = true;

					if (!forget_activating) {
						if (ps->o.wm_class) {
							free(ps->o.wm_class);
							ps->o.wm_class = NULL;
						}
						if (ps->o.wm_title) {
							free(ps->o.wm_title);
							ps->o.wm_title = NULL;
						}
						if (ps->o.wm_status) {
							free(ps->o.wm_status);
							ps->o.wm_status = NULL;
						}
						if (ps->o.desktops) {
							free(ps->o.desktops);
							ps->o.desktops = NULL;
						}

						animating = activate = true;

						toggling = true;
						for (int i=0; i<nparams; i++) {
							if (param[i] == PIPEPRM_MULTI_SELECT) {
								printfdf(false,"(): multi-select mode");
								ps->o.multiselect = true;
							}

							if (param[i] & PIPEPRM_WM_CLASS) {
								if (ps->o.wm_class)
									free(ps->o.wm_class);
								ps->o.wm_class = mstrdup(str[i]);
								printfdf(false, "(): receiving new wm_class=%s",
										ps->o.wm_class);
							}

							if (param[i] & PIPEPRM_WM_TITLE) {
								if (ps->o.wm_title)
									free(ps->o.wm_title);
								ps->o.wm_title = mstrdup(str[i]);
								printfdf(false, "(): receiving new wm_title=%s",
										ps->o.wm_title);
							}

							if (param[i] & PIPEPRM_PIVOTING) {
								ps->o.pivotkey = str[i][0];
								printfdf(false, "(): receiving new pivot key=%d",ps->o.pivotkey);
								toggling = false;
							}

							if (param[i] & PIPEPRM_WM_STATUS) {
								if (ps->o.wm_status)
									free(ps->o.wm_status);
								ps->o.wm_status = mstrdup(str[i]);
							}

							if (param[i] & PIPEPRM_DESKTOPS) {
								if (ps->o.desktops)
									free(ps->o.desktops);
								ps->o.desktops = mstrdup(str[i]);
								printfdf(false, "(): receiving new desktops=%s",
										ps->o.desktops);
							}
						}

						trigger_client = pid;
						printfdf(false, "(): skippy activating: metaphor=%d", layout);
					}
				}
				// parameter == 0, toggle
				// otherwise shift window focus
				else if (mw && ps->o.focus_initial == 0) {
					if (toggling) {
						printfdf(false, "(): toggling skippy off");
						mw->refocus = die = true;
					}
				}
				else if (mw /*&& mw->mapped*/)
				{
					printfdf(false, "(): cycling window");
					fflush(stdout);fflush(stderr);

					if ((layout == LAYOUTMODE_SWITCH && ps->o.switchCycleDesktops)
					 || (layout == LAYOUTMODE_EXPOSE && ps->o.exposeCycleDesktops))
					{
						int focusindex = 0;
						if (mw->client_to_focus) {
							dlist *search = dlist_first(mw->focuslist);
							ClientWin *searchdata = search->data;
							while (searchdata != mw->client_to_focus) {
								search = search->next;
								searchdata = search->data;
								focusindex++;
							}
						}
						if (0 > focusindex + ps->o.focus_initial
						|| focusindex + ps->o.focus_initial >= dlist_len(mw->focuslist)) {
							die = true;
							switchdesktop = true;
						}
					}

					int oldfocus = ps->o.focus_initial;
					if (ps->o.focus_initial < 0)
						ps->o.focus_initial = dlist_len(mw->focuslist) + ps->o.focus_initial;

					while (ps->o.focus_initial > 0 && mw->client_to_focus) {
						focus_miniw_next(ps, mw->client_to_focus);
						if (!mw->mapped &&
								(ps->o.switchCycleDuringWait || ps->o.switchWaitDuration == 0))
							childwin_focus(mw->client_to_focus);
						ps->o.focus_initial--;
					}
					ps->o.focus_initial = oldfocus;
				}

				// if the client did not trigger activation, return to it immediately
				if (mw) {
					returnToClient(ps, pid, "-1");
				}

				// free receive_string_in_daemon_via_fifo() paramters
				if (param)
					free(param);
				for (int i=0; i<nparams; i++)
					if (str[i])
						free(str[i]);
				if (str)
					free(str);

				pipestr2 += increment;
				cmdlen -= increment;
			}
			if (pipestr)
				free(pipestr);
		}

		if (POLLHUP & r_fd[1].revents) {
			printfdf(false, "(): PIPEHUP on pipe \"%s\".", ps->o.pipePath);
			open_pipe(ps, r_fd);
		}
	}
}

/**
 * @brief Xlib error handler function.
 */
static int
xerror(Display *dpy, XErrorEvent *ev) {
	session_t * const ps = ps_g;

	int o;
	const char *name = "Unknown";

#define CASESTRRET2(s)	 case s: name = #s; break

	o = ev->error_code - ps->xinfo.fixes_err_base;
	switch (o) {
		CASESTRRET2(BadRegion);
	}

	o = ev->error_code - ps->xinfo.damage_err_base;
	switch (o) {
		CASESTRRET2(BadDamage);
	}

	o = ev->error_code - ps->xinfo.render_err_base;
	switch (o) {
		CASESTRRET2(BadPictFormat);
		CASESTRRET2(BadPicture);
		CASESTRRET2(BadPictOp);
		CASESTRRET2(BadGlyphSet);
		CASESTRRET2(BadGlyph);
	}

	switch (ev->error_code) {
		CASESTRRET2(BadAccess);
		CASESTRRET2(BadAlloc);
		CASESTRRET2(BadAtom);
		CASESTRRET2(BadColor);
		CASESTRRET2(BadCursor);
		CASESTRRET2(BadDrawable);
		CASESTRRET2(BadFont);
		CASESTRRET2(BadGC);
		CASESTRRET2(BadIDChoice);
		CASESTRRET2(BadImplementation);
		CASESTRRET2(BadLength);
		CASESTRRET2(BadMatch);
		CASESTRRET2(BadName);
		CASESTRRET2(BadPixmap);
		CASESTRRET2(BadRequest);
		CASESTRRET2(BadValue);
		CASESTRRET2(BadWindow);
	}

#undef CASESTRRET2

	print_timestamp(ps);
	{
		char buf[128] = "";
		XGetErrorText(ps->dpy, ev->error_code, buf, 128);
		printfef(false, "(): error %d (%s) request %d minor %d serial %lu (\"%s\")",
				ev->error_code, name, ev->request_code,
				ev->minor_code, ev->serial, buf);
	}

	return 0;
}

#ifndef SKIPPYXD_VERSION
#define SKIPPYXD_VERSION "unknown"
#endif

static void
show_help() {
	fputs("skippy-xd " SKIPPYXD_VERSION "\n"
			"Usage: skippy-xd [command]\n\n"
			"The available commands are:\n"
			"\n"
			"  [no command]        - activate expose once without daemon.\n"
			"\n"
			"  --help              - show this message.\n"
			"  --debug-log         - enable debugging logs.\n"
			"\n"
			"  --config            - load/reload configuration file from specified path.\n"
			"  --config-reload     - reload configuration file without changing path.\n"
			"\n"
			"  --start-daemon      - run as daemon mode.\n"
			"  --stop-daemon       - terminate skippy-xd daemon.\n"
			"\n"
			"  --switch            - connect to daemon and activate switch.\n"
			"  --expose            - connect to daemon and activate expose.\n"
			"  --paging            - connect to daemon and activate paging.\n"
			"\n"
			"  --multi-select      - select multiple windows and return all IDs.\n"
			"\n"
			"  --wm-class          - display only windows of specific class.\n"
			"  --wm-title          - display only windows of specific title.\n"
			"  --wm-status         - display only windows with specified status:\n"
			"                          sticky, shaded, minimized, float,\n"
			"                          maximized_vert, maximized_horz, maximized\n"
			"  --desktop           - display only windows on specific virtual desktops.\n"
			"                          use '-1' to show windows from all desktops.\n"
			"\n"
			"  --toggle            - activate via toggle mode.\n"
			"  --pivot             - activate via pivot mode with specified pivot key.\n"
			"\n"
			"  --prev              - focus on the previous window.\n"
			"  --next              - focus on the next window.\n"
			"\n"
			, stdout);
#ifdef CFG_LIBPNG
	spng_about(stdout);
#endif
}

static inline bool
init_xexts(session_t *ps) {
	Display * const dpy = ps->dpy;
#ifdef CFG_XINERAMA
	ps->xinfo.xinerama_exist = XineramaQueryExtension(dpy,
			&ps->xinfo.xinerama_ev_base, &ps->xinfo.xinerama_err_base);
	if (ps->o.runAsDaemon)
		printfef(true, "(): Xinerama extension: %s",
			(ps->xinfo.xinerama_exist ? "yes": "no"));
#endif /* CFG_XINERAMA */

	if(!XDamageQueryExtension(dpy,
				&ps->xinfo.damage_ev_base, &ps->xinfo.damage_err_base)) {
		printfef(true, "(): FATAL: XDamage extension not found.");
		return false;
	}

	if(!XCompositeQueryExtension(dpy, &ps->xinfo.composite_ev_base,
				&ps->xinfo.composite_err_base)) {
		printfef(true, "(): FATAL: XComposite extension not found.");
		return false;
	}

	if(!XRenderQueryExtension(dpy,
				&ps->xinfo.render_ev_base, &ps->xinfo.render_err_base)) {
		printfef(true, "(): FATAL: XRender extension not found.");
		return false;
	}

	if(!XFixesQueryExtension(dpy,
				&ps->xinfo.fixes_ev_base, &ps->xinfo.fixes_err_base)) {
		printfef(true, "(): FATAL: XFixes extension not found.");
		return false;
	}

	return true;
}

/**
 * @brief Check if a file exists.
 *
 * access() may not actually be reliable as according to glibc manual it uses
 * real user ID instead of effective user ID, but stat() is just too costly
 * for this purpose.
 */
static inline bool
fexists(const char *path) {
	return !access(path, F_OK);
}

/**
 * @brief Find path to configuration file.
 */
static inline char *
get_cfg_path(void) {
	static const char *PATH_CONFIG_HOME_SUFFIX = "/skippy-xd/skippy-xd.rc";
	static const char *PATH_CONFIG_HOME = "/.config";
	static const char *PATH_CONFIG_SYS_SUFFIX = "/skippy-xd.rc";
	static const char *PATH_CONFIG_SYS = "/etc/xdg";

	char *path = NULL;
	const char *dir = NULL;

	// Check $XDG_CONFIG_HOME
	if ((dir = getenv("XDG_CONFIG_HOME")) && strlen(dir)) {
		path = mstrjoin(dir, PATH_CONFIG_HOME_SUFFIX);
		if (fexists(path))
			goto get_cfg_path_found;
		free(path);
		path = NULL;
	}
	// Check ~/.config
	if ((dir = getenv("HOME")) && strlen(dir)) {
		path = mstrjoin3(dir, PATH_CONFIG_HOME, PATH_CONFIG_HOME_SUFFIX);
		if (fexists(path))
			goto get_cfg_path_found;
		free(path);
		path = NULL;
	}

	// Look in env $XDG_CONFIG_DIRS
	if ((dir = getenv("XDG_CONFIG_DIRS")))
	{
		char *dir_free = mstrdup(dir);
		char *part = strtok(dir_free, ":");
		while (part) {
			path = mstrjoin(part, PATH_CONFIG_SYS_SUFFIX);
			if (fexists(path))
			{
				free(dir_free);
				goto get_cfg_path_found;
			}
			free(path);
			path = NULL;
			part = strtok(NULL, ":");
		}
		free(dir_free);
	}

	// Use the default location if env var not set
	{
		dir = PATH_CONFIG_SYS;
		path = mstrjoin(dir, PATH_CONFIG_SYS_SUFFIX);
		if (fexists(path))
			goto get_cfg_path_found;
		free(path);
		path = NULL;
	}

	return NULL;

get_cfg_path_found:
	return path;
}

static void
parse_args(session_t *ps, int argc, char **argv, bool first_pass) {
	enum options {
		OPT_CONFIG,
		OPT_CONFIG_RELOAD,
		OPT_DEBUGLOG,
		OPT_ACTV_SWITCH,
		OPT_ACTV_EXPOSE,
		OPT_ACTV_PAGING,
		OPT_DM_START,
		OPT_DM_STOP,
		OPT_MULTI_SELECT,
		OPT_WM_CLASS,
		OPT_WM_TITLE,
		OPT_WM_STATUS,
		OPT_DESKTOP,
		OPT_TOGGLE,
		OPT_PIVOTING,
		OPT_PREV,
		OPT_NEXT,
	};
	static const char * opts_short = "h";
	static const struct option opts_long[] = {
		{ "help",                     no_argument,       NULL, 'h' },
		{ "debug-log",                no_argument,       NULL, OPT_DEBUGLOG },
		{ "config",                   required_argument, NULL, OPT_CONFIG },
		{ "config-reload",            no_argument,       NULL, OPT_CONFIG_RELOAD },
		{ "switch",                   no_argument,       NULL, OPT_ACTV_SWITCH },
		{ "expose",                   no_argument,       NULL, OPT_ACTV_EXPOSE },
		{ "paging",                   no_argument,       NULL, OPT_ACTV_PAGING },
		{ "start-daemon",             no_argument,       NULL, OPT_DM_START },
		{ "stop-daemon",              no_argument,       NULL, OPT_DM_STOP },
		{ "multi-select",             no_argument,       NULL, OPT_MULTI_SELECT },
		{ "wm-class",                 required_argument, NULL, OPT_WM_CLASS },
		{ "wm-title",                 required_argument, NULL, OPT_WM_TITLE },
		{ "wm-status",                required_argument, NULL, OPT_WM_STATUS },
		{ "desktop",                  required_argument, NULL, OPT_DESKTOP },
		{ "toggle",                   no_argument,       NULL, OPT_TOGGLE },
		{ "pivot",                    required_argument, NULL, OPT_PIVOTING },
		{ "prev",                     no_argument,       NULL, OPT_PREV },
		{ "next",                     no_argument,       NULL, OPT_NEXT },
		// { "test",                     no_argument,       NULL, 't' },
		{ NULL, no_argument, NULL, 0 }
	};

	int o = 0;
	optind = 1;
	bool custom_config = false;
	bool config_reload = false;
	bool user_specified_toggle_pivot = false;

	// Only parse --config in first pass
	if (first_pass) {
		while ((o = getopt_long(argc, argv, opts_short, opts_long, NULL)) >= 0) {
			switch (o) {
				case OPT_CONFIG:
					if (ps->o.config_path)
						free(ps->o.config_path);
					ps->o.config_path = realpath(optarg, NULL);
					if (ps->o.config_path)
						custom_config = true;
					else
						ps->o.config_blank = true;
					if (ps->o.config_path &&
							strlen(ps->o.config_path) + 3 + 1 + 1 > BUF_LEN)
						printfef(true, "(): config file path exceeds %d character limit",
								BUF_LEN - 3 - 1);
					break;
				case OPT_CONFIG_RELOAD:
					config_reload = true;
					break;
				case OPT_DEBUGLOG:
					debuglog = true;
					break;
				case OPT_DM_START:
					ps->o.runAsDaemon = true;
					break;
				// case 't':
				// 	developer_tests();
				// 	exit('t' == o ? RET_SUCCESS: RET_BADARG);
				case '?':
				case 'h':
					show_help();
					// Return a non-zero value on unrecognized option
					exit('h' == o ? RET_SUCCESS: RET_BADARG);
				default:
					break;
			}
		}
		return;
	}

	while ((o = getopt_long(argc, argv, opts_short, opts_long, NULL)) >= 0) {
		switch (o) {
			case OPT_DEBUGLOG: break;
			case OPT_CONFIG:
				if (realpath(optarg, NULL))
					custom_config = true;
				else
					printfef(true, "(): config path \"%s\" not found, ignored",
							optarg);
				break;
			case OPT_CONFIG_RELOAD:
				config_reload = true;
				break;
			case OPT_ACTV_SWITCH:
				ps->o.mode = PROGMODE_SWITCH;
				break;
			case OPT_ACTV_EXPOSE:
				ps->o.mode = PROGMODE_EXPOSE;
				break;
			case OPT_ACTV_PAGING:
				ps->o.mode = PROGMODE_PAGING;
				break;
			case OPT_DM_STOP:
				ps->o.mode = PROGMODE_DM_STOP;
				break;
			case OPT_MULTI_SELECT:
				ps->o.multiselect = true;
				break;
			case OPT_WM_CLASS:
				if (ps->o.wm_class == NULL)
					ps->o.wm_class = mstrdup(optarg);
				else {
					char* newclass = malloc(
							(strlen(ps->o.wm_class) + strlen(optarg) + 2)*sizeof(char));
					newclass[0] = '\0';
					strcat(newclass, ps->o.wm_class);
					strcat(newclass, ",");
					strcat(newclass, optarg);
					free(ps->o.wm_class);
					ps->o.wm_class = newclass;
				}
				printfdf(false, "(): --wm-class=%s", ps->o.wm_class);
				break;
			case OPT_WM_TITLE:
				if (ps->o.wm_title == NULL)
					ps->o.wm_title = mstrdup(optarg);
				else {
					char* newtitle = malloc(
							(strlen(ps->o.wm_title) + strlen(optarg) + 2)*sizeof(char));
					newtitle[0] = '\0';
					strcat(newtitle, ps->o.wm_title);
					strcat(newtitle, ",");
					strcat(newtitle, optarg);
					free(ps->o.wm_title);
					ps->o.wm_title = newtitle;
				}
				printfdf(false, "(): --wm-title=%s", ps->o.wm_title);
				break;
			case OPT_WM_STATUS:
			{
				int anchor = 0;
				for (int i=0; i<strlen(optarg) + 1; i++)
					if (optarg[i] == ',' || optarg[i] == '\0') {
						if (optarg[anchor] == '!')
							anchor++;
						char *status = malloc(i - anchor);
						for (int j=anchor; j<i; j++)
							status[j-anchor] = optarg[j];
						status[i-anchor] = '\0';
						anchor = i + 1;

						int temp = wm_get_status(status);
						if (temp == 0) {
							printfef(true,
								"(): window status %s not recognized",
								status);
							exit(1);
						}
						free(status);
					}

				ps->o.wm_status = strdup(optarg);
			}
				break;
			case OPT_DESKTOP:
				for (int i=0; i<strlen(optarg); i++)
					if (optarg[i] != '-' && optarg[i] != ',' && optarg[i] != '!'
							&& !('0'<=optarg[i] && optarg[i]<='9')) {
						printfef(true,
							"(): --desktop argument accepts only numerals, comma, or exclaimation");
						exit(1);
					}

				if (ps->o.desktops)
					free(ps->o.desktops);
				ps->o.desktops = strdup(optarg);
				break;
			case OPT_TOGGLE:
				user_specified_toggle_pivot = true;
				ps->o.pivotkey = 0;
				break;
			case OPT_PIVOTING:
				user_specified_toggle_pivot = true;
				KeySym keysym = XStringToKeysym(optarg);
				if (keysym == 0) {
					printfef(true, "(): \"%s\" was not recognized as a valid KeySym. Run the program 'xev' to find the correct value.", optarg);
					exit(1);
				}

				ps->o.pivotkey = XKeysymToKeycode(ps->dpy, keysym);
				break;
			case OPT_PREV:
				ps->o.focus_initial--;
				break;
			case OPT_NEXT:
				ps->o.focus_initial++;
				break;
			case OPT_DM_START:
				ps->o.runAsDaemon = true;
				break;
			default:
				printfef(true, "(0): Unimplemented option %d.", o);
				exit(RET_UNKNOWN);
		}
	}

	if (!user_specified_toggle_pivot) {
		if (ps->o.mode == PROGMODE_SWITCH) {
			ps->o.pivotkey = 64; // switch defaults to pivot with Alt_L
		}
		if (ps->o.mode == PROGMODE_EXPOSE
				|| ps->o.mode == PROGMODE_PAGING) {
			ps->o.pivotkey = 0; // expose/paging defaults to toggle
		}
	}
	if (custom_config && !ps->o.runAsDaemon)
		ps->o.config_reload_path = true;

	if (config_reload && !ps->o.runAsDaemon)
		ps->o.config_reload = true;
}

static bool
update_and_flag(dlist *config,
		char *config_section, char *config_option, char *defaultvalue,
		char **ptr) {
	char *temp = mstrdup(config_get(config,
				config_section, config_option, defaultvalue));

	bool updated = true;
	if (*ptr && **ptr) {
		updated = strcmp(*ptr, temp) != 0;
		free(*ptr);
	}

	*ptr = temp;

	return updated;
}

int
load_config_file(session_t *ps)
{
    dlist *config = NULL;
    {
        bool user_specified_config = ps->o.config_path;
        if (!ps->o.config_path)
            ps->o.config_path = get_cfg_path();

		if (ps->o.runAsDaemon)
			printfef(true, "(): using \"%s\"", ps->o.config_path);

        if (ps->o.config_path) {
            config = config_load(ps->o.config_path);
		}
        else
            printfef(true, "(): WARNING: No configuration file found.");
        if (!config && user_specified_config)
            return 1;
    }

    char *lc_numeric_old = mstrdup(setlocale(LC_NUMERIC, NULL));
    setlocale(LC_NUMERIC, "C");

    // Read configuration into ps->o, because searching all the time is much
    // less efficient, may introduce inconsistent default value, and
    // occupies a lot more memory for non-string types.

	{
		// null terminator
		int pipeStrLen0 = 1;

		char *xev = getenv("DISPLAY");
		pipeStrLen0 += strlen(xev);

		const char * path = config_get(config, "system", "daemonPath", "/tmp/skippy-xd-fifo");
		int pipeStrLen1 = pipeStrLen0 + strlen(path);

		const char * path2 = config_get(config, "system", "clientPath", "/tmp/skippy-xd-fofi");
		int pipeStrLen2 = pipeStrLen0 + strlen(path2);

		char * pipePath = malloc (pipeStrLen1 * sizeof(unsigned char));
		sprintf(pipePath, "%s%s", path, xev);

		char * pipePath2 = malloc (pipeStrLen2 * sizeof(unsigned char));
		sprintf(pipePath2, "%s%s", path2, xev);

		ps->o.pipePath = pipePath;
		ps->o.pipePath2 = pipePath2;
	}

	{
		ps->o.clientList = 0;
		const char *tmp = config_get(config, "system", "clientList", "_NET_CLIENT_LIST");
		if (tmp && strcmp(tmp, "XQueryTree") == 0)
			ps->o.clientList = 0;
		else if (tmp && strcmp(tmp, "_NET_CLIENT_LIST") == 0)
			ps->o.clientList = 1;
		else if (tmp && strcmp(tmp, "_WIN_CLIENT_LIST") == 0)
			ps->o.clientList = 2;
	}
    config_get_bool_wrap(config, "system", "pseudoTrans", &ps->o.pseudoTrans);

    snprintf(ps->o.targetOutput, sizeof(ps->o.targetOutput), "%s",
             config_get(config, "multimonitor", "targetOutput", "auto"));
    config_get_bool_wrap(config, "multimonitor", "showOnlyCurrentMonitor", &ps->o.showOnlyCurrentMonitor);
    config_get_bool_wrap(config, "multimonitor", "showOnlyCurrentScreen", &ps->o.filterxscreen);
	{
		const char* align_str = config_get(config, "multimonitor",
				"horizontalPanelAlignment", "mid");
		parse_align(ps, align_str, &ps->o.horizontalPanelAlignment);
	}
	{
		const char* align_str = config_get(config, "multimonitor",
				"verticalPanelAlignment", "mid");
		parse_alignv(ps, align_str, &ps->o.verticalPanelAlignment);
	}

	{
		const char *s = config_get(config, "layout", "switchLayout", NULL);
		if (s) {
			if (strcmp(s,"cosmos") == 0) {
				ps->o.switchLayout = LAYOUT_COSMOS;
			}
			else if (strcmp(s,"rect") == 0) {
				ps->o.switchLayout = LAYOUT_XD;
				ps->o.switch_compact = false;
			}
			else if (strcmp(s,"compactrect") == 0) {
				ps->o.switchLayout = LAYOUT_XD;
				ps->o.switch_compact = true;
			}
			else {
				printfef(true, "(): switchLayout \"%s\" not found. Valid switchLayout are:",
						s);
				printfef(true, "(): rect (default)");
				printfef(true, "(): compactrect");
				printfef(true, "(): cosmos");
				ps->o.switchLayout = LAYOUT_XD;
				ps->o.switch_compact = false;
			}
		}
		else {
			ps->o.switchLayout = LAYOUT_XD;
			ps->o.switch_compact = false;
		}
    }
	{
		const char *s = config_get(config, "layout", "exposeLayout", NULL);
		if (s) {
			if (strcmp(s,"cosmos") == 0) {
				ps->o.exposeLayout = LAYOUT_COSMOS;
			}
			else if (strcmp(s,"rect") == 0) {
				ps->o.exposeLayout = LAYOUT_XD;
				ps->o.expose_compact = false;
			}
			else if (strcmp(s,"compactrect") == 0) {
				ps->o.exposeLayout = LAYOUT_XD;
				ps->o.expose_compact = true;
			}
			else {
				printfef(true, "(): exposeLayout \"%s\" not found. Valid exposeLayout are:",
						s);
				printfef(true, "(): rect");
				printfef(true, "(): compactrect");
				printfef(true, "(): cosmos (default)");
				ps->o.exposeLayout = LAYOUT_COSMOS;
				ps->o.expose_compact = false;
			}
		}
		else {
			ps->o.exposeLayout = LAYOUT_COSMOS;
			ps->o.expose_compact = false;
		}
    }
    config_get_bool_wrap(config, "layout", "switchCycleDesktops", &ps->o.switchCycleDesktops);
    config_get_bool_wrap(config, "layout", "exposeCycleDesktops", &ps->o.exposeCycleDesktops);
    config_get_int_wrap(config, "layout", "switchWaitDuration", &ps->o.switchWaitDuration, 0, 2000);
    config_get_bool_wrap(config, "layout", "switchCycleDuringWait", &ps->o.switchCycleDuringWait);
    config_get_int_wrap(config, "layout", "distance", &ps->o.distance, 5, INT_MAX);
    config_get_bool_wrap(config, "layout", "upscaleWindows", &ps->o.upscaleWindows);

    ps->o.ringWidth = 3;
    config_get_int_wrap(config, "deq", "ringWidth", &ps->o.ringWidth, 1, 12);
    ps->o.ringGap = 3;
    config_get_int_wrap(config, "deq", "ringGap", &ps->o.ringGap, 0, 24);
    ps->o.ringRadius = 11;
    config_get_int_wrap(config, "deq", "ringRadius", &ps->o.ringRadius, 0, 48);
    ps->o.returnMs = 0;
    config_get_int_wrap(config, "deq", "returnMs", &ps->o.returnMs, 0, 2000);
    ps->o.reverseEnabled = 1;
    config_get_int_wrap(config, "deq", "reverseEnabled", &ps->o.reverseEnabled, 0, 1);
    ps->o.fadeEnabled = 1;
    config_get_int_wrap(config, "deq", "fadeEnabled", &ps->o.fadeEnabled, 0, 1);
    ps->o.ringEnabled = 1;
    config_get_int_wrap(config, "deq", "ringEnabled", &ps->o.ringEnabled, 0, 1);
    snprintf(ps->o.ringColor, sizeof(ps->o.ringColor), "%s", config_get(config, "deq", "ringColor", "#2997FF"));
    config_get_int_wrap(config, "appearance", "animationDuration", &ps->o.animationDuration, 0, 2000);
    config_get_double_wrap(config, "appearance", "animationRefresh", &ps->o.animationRefresh, 1, 200);
    if (!isfinite(ps->o.animationRefresh)) ps->o.animationRefresh = 60.0;
    if (getenv("SKIPPY_TIMING"))
        fprintf(stderr, "reference %.2f Hz, interval %.2f us\n", ps->o.animationRefresh, 1000000.0 / ps->o.animationRefresh);

    {
        const char *sspec = config_get(config, "appearance", "background", "#00000055");
		if (!sspec || strlen(sspec) == 0)
			sspec = "#00000055";
		char bg_spec[256] = "orig top left ";
		strcat(bg_spec, sspec);

		pictspec_t spec = PICTSPECT_INIT;
		if (strcmp("None", sspec) == 0) {
			ps->o.background = None;
		}
		else if (!parse_pictspec(ps, bg_spec, &spec)) {
			ps->o.background = None;
			return RET_BADARG;
		}
		free_pictspec(ps, &ps->o.bg_spec);
		ps->o.bg_spec = spec;
	}
	config_get_bool_wrap(config, "appearance", "preservePages", &ps->o.preservePages);
    config_get_bool_wrap(config, "bindings", "moveMouse", &ps->o.moveMouse);
    config_get_bool_wrap(config, "appearance", "includeFrame", &ps->o.includeFrame);
	config_get_int_wrap(config, "appearance", "leftFrameBorder", &ps->o.leftFrameBorder, 0, 100);
	config_get_int_wrap(config, "appearance", "topFrameBorder", &ps->o.topFrameBorder, 0, 100);
	config_get_int_wrap(config, "appearance", "cornerRadius", &ps->o.cornerRadius, 0, 100);
    {
        static client_disp_mode_t DEF_CLIDISPM[] = {
            CLIDISP_THUMBNAIL, CLIDISP_ZOMBIE, CLIDISP_ICON, CLIDISP_FILLED, CLIDISP_NONE
        };

        static client_disp_mode_t DEF_CLIDISPM_ICON[] = {
            CLIDISP_THUMBNAIL_ICON, CLIDISP_THUMBNAIL, CLIDISP_ZOMBIE_ICON,
            CLIDISP_ZOMBIE, CLIDISP_ICON, CLIDISP_FILLED, CLIDISP_NONE
        };

        bool thumbnail_icons = true;
        config_get_bool_wrap(config, "livepreview", "icon", &thumbnail_icons);
        if (thumbnail_icons) {
            ps->o.clientDisplayModes = allocchk(malloc(sizeof(DEF_CLIDISPM_ICON)));
            memcpy(ps->o.clientDisplayModes, &DEF_CLIDISPM_ICON, sizeof(DEF_CLIDISPM_ICON));
        }
        else {
            ps->o.clientDisplayModes = allocchk(malloc(sizeof(DEF_CLIDISPM)));
            memcpy(ps->o.clientDisplayModes, &DEF_CLIDISPM, sizeof(DEF_CLIDISPM));
        }
    }
	{
		char defaultstr2[256] = "orig ";
		const char* sspec2 = config_get(config, "livepreview", "iconPlace", "top left");
		strcat(defaultstr2, sspec2);
		const char space[] = " ";
		strcat(defaultstr2, space);
		char sspec[] = "#333333";
		strcat(defaultstr2, sspec);

		config_get_int_wrap(config, "livepreview", "iconSize",
				&ps->o.iconSize, 1, INT_MAX);

		if (!parse_pictspec(ps, defaultstr2, &ps->o.iconSpec))
			return RET_BADARG;
		if (!simg_cachespec(ps, &ps->o.iconSpec))
			return RET_BADARG;

		if (ps->o.iconSpec.path
				&& !(ps->o.iconDefault = simg_load(ps, ps->o.iconSpec.path,
						PICTPOSP_SCALEK, ps->o.iconSize, ps->o.iconSize,
						ALIGN_MID, ALIGN_MID, NULL)))
			return RET_BADARG;
}
	{
		char defaultstr[256] = "orig top left ";
		const char* sspec = config_get(config, "filler", "color", "#333333");
		strcat(defaultstr, sspec);
		if (!parse_pictspec(ps, defaultstr, &ps->o.fillSpec))
			return RET_BADARG;

		char defaultstr2[256] = "orig ";
		const char* sspec2 = config_get(config, "filler", "iconPlace", "top left");
		strcat(defaultstr2, sspec2);
		const char space[] = " ";
		strcat(defaultstr2, space);
		strcat(defaultstr2, sspec);

		config_get_int_wrap(config, "filler", "iconSize",
				&ps->o.fillerIconSize, 0, 256);

		if (!parse_pictspec(ps, defaultstr2, &ps->o.iconFillSpec))
			return RET_BADARG;
		if (!simg_cachespec(ps, &ps->o.iconFillSpec))
			return RET_BADARG;

		if (ps->o.iconFillSpec.path
				&& !(ps->o.iconFiller = simg_load(ps, ps->o.iconFillSpec.path,
						PICTPOSP_SCALEK, ps->o.fillerIconSize, ps->o.fillerIconSize,
						ALIGN_MID, ALIGN_MID, NULL)))
			return RET_BADARG;
	}

	config_get_int_wrap(config, "livepreview", "opacity", &ps->o.normal_opacity, 0, 256);
	ps->o.highlight_tint = mstrdup(config_get(config, "highlight", "tint", "#FFFFFF"));
	config_get_int_wrap(config, "highlight", "tintOpacity", &ps->o.highlight_tintOpacity, 0, 256);
	config_get_bool_wrap(config, "highlight", "tintWindow", &ps->o.highlight_tintWindow);
	config_get_int_wrap(config, "highlight", "tintBorder", &ps->o.highlight_tintBorder, 0, 256);
	config_get_int_wrap(config, "filler", "opacity", &ps->o.shadow_opacity, 0, 256);
	ps->o.multiselect_tint = mstrdup(config_get(config, "multiselect", "tint", "#66B6F6"));
	config_get_int_wrap(config, "multiselect", "tintOpacity", &ps->o.multiselect_tintOpacity, 0, 256);

    config_get_bool_wrap(config, "panel", "show", &ps->o.panel_show);
    config_get_bool_wrap(config, "panel", "backgroundTinting", &ps->o.panel_tinting);
    config_get_bool_wrap(config, "panel", "reserveSpace", &ps->o.panel_reserveSpace);

    config_get_bool_wrap(config, "desktop", "show", &ps->o.panel_show_desktop);
    config_get_bool_wrap(config, "desktop", "backgroundTinting", &ps->o.desktopTinting);

	{
		ps->o.updatetooltip = false;
		ps->o.updatetooltip |= update_and_flag(config, "label", "border", "#0e0e0e", &ps->o.tooltip_border);
		ps->o.updatetooltip |= update_and_flag(config, "label", "background", "#202020", &ps->o.tooltip_background);
		ps->o.updatetooltip |= update_and_flag(config, "label", "backgroundHighlight", "#666666", &ps->o.tooltip_backgroundHighlight);
		ps->o.updatetooltip |= update_and_flag(config, "label", "text", "white", &ps->o.tooltip_text);
		ps->o.updatetooltip |= update_and_flag(config, "label", "textOutline", "black", &ps->o.tooltip_textOutline);
		ps->o.updatetooltip |= update_and_flag(config, "label", "font", "fixed-11:weight=bold", &ps->o.tooltip_font);
	}
    config_get_bool_wrap(config, "label", "show", &ps->o.tooltip_show);
	{
		const char* tooltipoption = config_get(config, "label", "option", "windowClass");
		if (strcmp(tooltipoption, "windowTitle") == 0)
			ps->o.tooltip_option = 0;
		else
			ps->o.tooltip_option = 1;
	}
    config_get_int_wrap(config, "label", "offsetX", &ps->o.tooltip_offsetX, INT_MIN, INT_MAX);
    config_get_int_wrap(config, "label", "offsetY", &ps->o.tooltip_offsetY, INT_MIN, INT_MAX);
    config_get_double_wrap(config, "label", "width", &ps->o.tooltip_width, 0.0, 1.0);
	{
		int old_value = ps->o.tooltip_opacity;
		config_get_int_wrap(config, "label", "opacity", &ps->o.tooltip_opacity, 0, 256);
		if (ps->o.tooltip_opacity != old_value)
			ps->o.updatetooltip = true;
	}

	config_get_bool_wrap(config, "bindings", "enforceFocus", &ps->o.enforceFocus);
    config_get_int_wrap(config, "bindings", "pivotLockingTime", &ps->o.pivotLockingTime, 0, 20000);

    // load keybindings settings
    ps->o.bindings_keysUp = mstrdup(config_get(config, "bindings", "keysUp", "Up"));
    ps->o.bindings_keysDown = mstrdup(config_get(config, "bindings", "keysDown", "Down"));
    ps->o.bindings_keysLeft = mstrdup(config_get(config, "bindings", "keysLeft", "Left"));
    ps->o.bindings_keysRight = mstrdup(config_get(config, "bindings", "keysRight", "Right"));
    ps->o.bindings_keysPrev = mstrdup(config_get(config, "bindings", "keysPrev", "p"));
    ps->o.bindings_keysNext = mstrdup(config_get(config, "bindings", "keysNext", "n"));
    ps->o.bindings_keysCancel = mstrdup(config_get(config, "bindings", "keysCancel", "Escape"));
    ps->o.bindings_keysSelect = mstrdup(config_get(config, "bindings", "keysSelect", "Return space"));
    ps->o.bindings_keysIconify = mstrdup(config_get(config, "bindings", "keysIconify", "1"));
    ps->o.bindings_keysShade = mstrdup(config_get(config, "bindings", "keysShade", "2"));
    ps->o.bindings_keysClose = mstrdup(config_get(config, "bindings", "keysClose", "3"));

    // print an error message for any key bindings that aren't recognized
    check_keysyms(ps->o.config_path, ": [bindings] keysUp =", ps->o.bindings_keysUp);
    check_keysyms(ps->o.config_path, ": [bindings] keysDown =", ps->o.bindings_keysDown);
    check_keysyms(ps->o.config_path, ": [bindings] keysLeft =", ps->o.bindings_keysLeft);
    check_keysyms(ps->o.config_path, ": [bindings] keysRight =", ps->o.bindings_keysRight);
    check_keysyms(ps->o.config_path, ": [bindings] keysPrev =", ps->o.bindings_keysPrev);
    check_keysyms(ps->o.config_path, ": [bindings] keysNext =", ps->o.bindings_keysNext);
    check_keysyms(ps->o.config_path, ": [bindings] keysCancel =", ps->o.bindings_keysCancel);
    check_keysyms(ps->o.config_path, ": [bindings] keysSelect =", ps->o.bindings_keysSelect);
    check_keysyms(ps->o.config_path, ": [bindings] keysIconify =", ps->o.bindings_keysIconify);
    check_keysyms(ps->o.config_path, ": [bindings] keysShade =", ps->o.bindings_keysShade);
    check_keysyms(ps->o.config_path, ": [bindings] keysClose =", ps->o.bindings_keysClose);

	if (!parse_cliop(ps, config_get(config, "bindings", "miwMouse1", "focus"), &ps->o.bindings_miwMouse[1])
			|| !parse_cliop(ps, config_get(config, "bindings", "miwMouse2", "close-ewmh"), &ps->o.bindings_miwMouse[2])
			|| !parse_cliop(ps, config_get(config, "bindings", "miwMouse3", "iconify"), &ps->o.bindings_miwMouse[3])
			|| !parse_cliop(ps, config_get(config, "bindings", "miwMouse4", "keysNext"), &ps->o.bindings_miwMouse[4])
			|| !parse_cliop(ps, config_get(config, "bindings", "miwMouse5", "keysPrev"), &ps->o.bindings_miwMouse[5])) {
		return RET_BADARG;
	}

    setlocale(LC_NUMERIC, lc_numeric_old);
    free(lc_numeric_old);
    config_free(config);

	return RET_SUCCESS;
}

int skippy_session(int argc, char **argv);
int main(int argc, char *argv[]) {
    if (argc > 1 && (!strcmp(argv[1], "--session") || !strcmp(argv[1], "--session-activate") ||
                     !strcmp(argv[1], "--session-stop") || !strcmp(argv[1], "--frame-cache"))) {
        return skippy_session(argc, argv);
    }
	launch_us = frame_us();
    bool standby = getenv("SKIPPY_STANDBY") != NULL;
    preparing_click = !standby && getenv("SKIPPY_PREPARE_FD7") != NULL;
    check_click(false);
	session_t *ps = NULL;
	int ret = RET_SUCCESS;
	Display *dpy = NULL;

	/* Set program locale */
	setlocale (LC_ALL, "");

	// Initialize session structure
	{
		static const session_t SESSIONT_DEF = SESSIONT_INIT;
		ps_g = ps = allocchk(malloc(sizeof(session_t)));
		memcpy(ps, &SESSIONT_DEF, sizeof(session_t));
		gettimeofday(&ps->time_start, NULL);
	}

	// First pass
	parse_args(ps, argc, argv, true);

	// Open connection to X
	if (!(ps->dpy = dpy = XOpenDisplay(NULL))) {
		printfef(true, "(): FATAL: Couldn't connect to display.");
		ret = RET_XFAIL;
		goto main_end;
	}
	if (!init_xexts(ps)) {
		ret = RET_XFAIL;
		goto main_end;
	}
	if (debuglog)
		XSynchronize(ps->dpy, True);
	XSetErrorHandler(xerror);

	ps->screen = DefaultScreen(dpy);
	ps->root = RootWindow(dpy, ps->screen);
	printfdf(false, "(): Working on screen %d", ps->screen);

	wm_get_atoms(ps);

	int config_load_ret = load_config_file(ps);
	if (config_load_ret != 0)
		return config_load_ret;

	// Second pass
	parse_args(ps, argc, argv, false);

	printfdf(false, "(): after 2nd pass:  ps->o.focus_initial =  %i", ps->o.focus_initial);

	const char* pipePath = ps->o.pipePath;

	// Handle special modes
	switch (ps->o.mode) {
		case PROGMODE_NORMAL:
			if (!ps->o.runAsDaemon &&
					(ps->o.config_reload || ps->o.config_reload_path
					 || ps->o.config_blank)) {
				activate_via_fifo(ps, pipePath);
				goto main_end;
			}
			break;
		case PROGMODE_DM_STOP:
			exit_daemon(pipePath);
			goto main_end;
		default:
			// this is switch/expose/paging
			// potentially with flags of prev/next
			// or multi-byte pipe command

			// wait and read daemon-to-client pipe
			// then print result to stdout
			if (ps->fd_pipe2 >= 0) {
				close(ps->fd_pipe2);
				ps->fd_pipe2 = -1;
			}

			char* daemon2client_pipe = DaemonToClientPipeName(ps, getpid());
			{
				int result = mkfifo(daemon2client_pipe, S_IRUSR | S_IWUSR);
				if (result < 0  && EEXIST != errno) {
					printfef(true,
							"(): Failed to create named pipe \"%s\": %d",
							ps->o.pipePath2, result);
					perror("mkfifo");
					ret = 2;
					goto main_end;
				}
			}

			struct pollfd r_fd;
			r_fd.fd = ps->fd_pipe2 = open(daemon2client_pipe, O_RDONLY | O_NONBLOCK);
			r_fd.events = POLLIN;
			if (ps->fd_pipe2 < 0) {
				printfef(true, "(): Failed to open pipe \"%s\": %d", ps->o.pipePath2, errno);
				perror("open");
				goto main_end;
			}

			activate_via_fifo(ps, pipePath);

			poll(&r_fd, 1, -1);
			char buffer[1024];
			int read_ret = read(ps->fd_pipe2, buffer, 1023);
			close(ps->fd_pipe2);
			unlink(daemon2client_pipe);
			free(daemon2client_pipe);

			if (read_ret <= 0) {
				printfef(false, "(): pipe %i leak!", getpid());
			}
			else {
				buffer[read_ret] = '\0';
				printf("%s\n", buffer);
			}

			goto main_end;
	}

	if (!wm_check(ps)) {
		/* ret = 1;
		goto main_end; */
	}

	// Keep only display and configuration state warm. Do not redirect
	// clients, subscribe to root events or hold the toggle lock while idle.
	XftFont *warm_font = NULL;
	if (standby) {
		struct stat before, after;
		bool saved = ps->o.config_path && !stat(ps->o.config_path, &before);
		// Resolve the font before a press, retaining the exact face for all labels.
		if (ps->o.tooltip_show && ps->o.tooltip_font)
			warm_font = XftFontOpenName(dpy, ps->screen, ps->o.tooltip_font);
		if (getenv("SKIPPY_COMPOSITE"))
			XInternAtom(dpy, "_NET_WM_BYPASS_COMPOSITOR", False);
		// Prime the compositor's scaled copy path on private scratch pixels.
		int opcode, event, error;
		if (getenv("SKIPPY_PRESENT") && XPresentQueryExtension(dpy, &opcode, &event, &error)) {
			XRenderPictFormat *fmt = XRenderFindVisualFormat(dpy, DefaultVisual(dpy, ps->screen));
			if (fmt) {
				Pixmap src = XCreatePixmap(dpy, ps->root, 128, 128, fmt->depth);
				Pixmap dst = XCreatePixmap(dpy, ps->root, 96, 96, fmt->depth);
				Picture in = XRenderCreatePicture(dpy, src, fmt, 0, NULL);
				Picture out = XRenderCreatePicture(dpy, dst, fmt, 0, NULL);
				XRenderColor color = {32768, 32768, 32768, 65535};
				XRenderFillRectangle(dpy, PictOpSrc, in, &color, 0, 0, 128, 128);
				XTransform t = {.matrix = {{87381,0,0},{0,87381,0},{0,0,65536}}};
				XRenderSetPictureFilter(dpy, in, FilterBilinear, NULL, 0);
				XRenderSetPictureTransform(dpy, in, &t);
				XRenderComposite(dpy, PictOpOver, in, None, out, 0,0,0,0,0,0,96,96);
				XRenderFreePicture(dpy, in);
				XRenderFreePicture(dpy, out);
				XFreePixmap(dpy, src);
				XFreePixmap(dpy, dst);
			}
		}
		XSync(dpy, False);
		char command;
		if (read(7, &command, 1) != 1 || command != 'p') _exit(0);
		launch_us = frame_us();
		if (flock(8, LOCK_EX | LOCK_NB)) _exit(0);
		const char *fifo = getenv("SKIPPY_WAKE_FIFO");
		int fd = fifo ? open(fifo, O_RDWR) : -1;
		if (fd < 0 || dup2(fd, 9) < 0) _exit(1);
		if (fd != 9) close(fd);
		unsetenv("SKIPPY_STANDBY");
		if (!saved || stat(ps->o.config_path, &after) ||
				before.st_ino != after.st_ino || before.st_mtim.tv_sec != after.st_mtim.tv_sec ||
				before.st_mtim.tv_nsec != after.st_mtim.tv_nsec) {
			execv(argv[0], argv);
			_exit(1);
		}
		preparing_click = true;
		gettimeofday(&ps->time_start, NULL);
	}

	// Main branch
	check_click(false);
    MainWin *mw = mainwin_create(ps);
	if (warm_font) {
		if (mw && !mw->label_font) mw->label_font = warm_font;
		else XftFontClose(dpy, warm_font);
	}
	if (!mw) {
		printfef(true, "(): FATAL: Couldn't create main window.");
		ret = 1;
		goto main_end;
	}
	ps->mainwin = mw;

	XSelectInput(ps->dpy, ps->root, SubstructureNotifyMask);

	// Daemon mode
	if (ps->o.runAsDaemon) {

		printfdf(false, "(): Running as daemon...");

		{
			int result = mkfifo(pipePath, S_IRUSR | S_IWUSR);
			if (result < 0  && EEXIST != errno) {
				printfef(true, "(): Failed to create named pipe \"%s\": %d", pipePath, result);
				perror("mkfifo");
				ret = 2;
				goto main_end;
			}
		}

		// Opening pipe
		if (!open_pipe(ps, NULL)) {
			ret = 2;
			goto main_end;
		}
		assert(ps->fd_pipe >= 0);

		{
			char *buf[BUF_LEN];
			while (read(ps->fd_pipe, buf, sizeof(buf)) > 0)
				continue;
			printfdf(false, "(): Finished flushing pipe \"%s\".", pipePath);
		}

		flush_clients(ps);

		mainloop(ps, false);
	}
	else {
		printfdf(false, "(): running once then quitting...");
		mainloop(ps, true);
	}

main_end:
	// Free session data
	if (ps) {
		// Free configuration strings
		{
			free(ps->o.config_path);
			free(ps->o.pipePath);
			free(ps->o.pipePath2);
			free(ps->o.clientDisplayModes);
			free(ps->o.highlight_tint);
			free(ps->o.multiselect_tint);
			free(ps->o.tooltip_border);
			free(ps->o.tooltip_background);
			free(ps->o.tooltip_backgroundHighlight);
			free(ps->o.tooltip_text);
			free(ps->o.tooltip_textOutline);
			free(ps->o.tooltip_font);
			free_pictw(ps, &ps->o.background);
			free_pictspec(ps, &ps->o.bg_spec);
			free_pictw(ps, &ps->o.iconDefault);
			free_pictw(ps, &ps->o.iconFiller);
			free_pictspec(ps, &ps->o.fillSpec);
			free_pictspec(ps, &ps->o.iconFillSpec);
			free(ps->o.bindings_keysUp);
			free(ps->o.bindings_keysDown);
			free(ps->o.bindings_keysLeft);
			free(ps->o.bindings_keysRight);
			free(ps->o.bindings_keysPrev);
			free(ps->o.bindings_keysNext);
			free(ps->o.bindings_keysCancel);
			free(ps->o.bindings_keysSelect);
			free(ps->o.bindings_keysIconify);
			free(ps->o.bindings_keysShade);
			free(ps->o.bindings_keysClose);
		}

		if (ps->o.wm_class)
			free(ps->o.wm_class);
		if (ps->o.wm_title)
			free(ps->o.wm_title);
		if (ps->o.wm_status)
			free(ps->o.wm_status);
		if (ps->o.desktops)
			free(ps->o.desktops);

		if (ps->fd_pipe >= 0)
			close(ps->fd_pipe);

		if (ps->mainwin)
			mainwin_destroy(ps->mainwin);

		if (ps->dpy)
			XCloseDisplay(dpy);

		free(ps);
	}

	return ret;
}
