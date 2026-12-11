/*
 * pithwm.h -- shared declarations for PITH WM.
 *
 * Every module includes this header.  All shared types live here so that
 * the individual headers only need to declare the functions of their module.
 */

#ifndef PITHWM_H
#define PITHWM_H

#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/Xatom.h>
#include <X11/cursorfont.h>
#include <stddef.h>

/* ------------------------------------------------------------------ identity */

#define PITHWM_VERSION "0.1.0"
#define PITHWM_NAME    "PITH WM"
#define PITHWM_EXE     "pithwm"

/* -------------------------------------------------------------------- limits */

#define MAX_BINDINGS  128
#define MAX_CHORDS     32
#define MAX_COMMANDS   64
#define MAX_ARGS       32
#define MAX_WORDS      (MAX_ARGS + 8)
#define MAX_TITLE     256
#define MAX_BUTTONS     5

/* ------------------------------------------------------------------ geometry */

/*
 * Logical world coordinates.  They are 64 bit so that the desktop plane is
 * effectively infinite; the conversion to X11 screen coordinates is clamped
 * (see plane_screen()).
 */
typedef long long Coord;

#define WORLD_LIMIT  ((Coord)1 << 40)
#define SCREEN_LIMIT 30000

enum { DIR_LEFT = 0, DIR_RIGHT, DIR_UP, DIR_DOWN };
enum { TITLE_TOP = 0, TITLE_BOTTOM, TITLE_LEFT, TITLE_RIGHT };
enum { ALIGN_START = 0, ALIGN_CENTER, ALIGN_END };

/* ------------------------------------------------------------------- actions */

typedef enum {
    ACT_NONE = 0,
    ACT_MOVE,
    ACT_RESIZE,
    ACT_SCROLL,
    ACT_KBSCROLL,
    ACT_NUDGE,
    ACT_GROW,
    ACT_NEXT,
    ACT_PREV,
    ACT_JUMP,
    ACT_CENTER,
    ACT_FULLSCREEN,
    ACT_KILLWSEL,
    ACT_FASTKILL,
    ACT_TERM,
    ACT_SPAWN,
    ACT_RELOAD,
    ACT_QUIT
} ActionType;

typedef struct Action {
    ActionType type;
    int dir;                 /* direction for nudge/grow/kbscroll */
    long amount;             /* pixels; -1 means "use the configured default" */
    int argc;
    char *argv[MAX_ARGS];    /* ACT_SPAWN: argv[argc] == NULL */
} Action;

/* A command line (autostart, terminal) split into argv words. */
typedef struct Command {
    int argc;
    char *argv[MAX_ARGS];
} Command;

/* ------------------------------------------------------------------ bindings */

#define BIND_ANY_MODS 0x80000000u   /* matches every modifier state */

typedef struct Binding {
    unsigned int mods;
    int button;                 /* 1..5 = mouse button, 0 = keyboard */
    char key[32];               /* X keysym name for keyboard bindings */
    Action action;
} Binding;

typedef struct Chord {
    int first, second;          /* held button, then pressed button */
    Action action;
} Chord;

/* ------------------------------------------------------------- configuration */

typedef struct Config {
    Command terminal;           /* argv words of the terminal command */

    int decorations;
    int title;
    int title_position;
    int title_align;
    int title_height;
    int title_padding;
    char *font;

    int outer_border_width;
    int inner_border_width;
    char *active_outer, *active_inner;
    char *inactive_outer, *inactive_inner;
    char *title_active, *title_inactive;
    char *selection_colour;
    int selection_width;

    int scroll_drag;            /* 1 = drag mode, 0 = wheel mode */
    int scroll_step;
    int edge_scroll_threshold;
    int edge_scroll_speed;

    int spawn_under_cursor;
    int focus_follow_mouse;
    int center_on_focus;
    int center_next_prev;

    int animations;             /* parsed and reported, see docs/DESIGN.md */
    int chord_timeout_ms;
    int force_kill;
    int term_selection;         /* 1 = draw a rectangle before spawning */

    char *theme_path;           /* PNG theme directory, NULL if unused */

    int nbindings;
    Binding bindings[MAX_BINDINGS];
    int nchords;
    Chord chords[MAX_CHORDS];

    int ncommands;
    Command commands[MAX_COMMANDS];   /* autostart */
} Config;

/* ------------------------------------------------------------------- clients */

typedef struct Client Client;

typedef struct FsState {
    int active;
    Coord wx, wy;
    int w, h;
} FsState;

struct Client {
    Client *next;
    Window win;                 /* the application window */
    Window frame;               /* our decoration frame, child of root */

    Coord wx, wy;               /* world position of the frame's outer corner */
    int w, h;                   /* client size, not counting borders */

    int fw, fh;                 /* frame size, not counting the X border */
    int cx, cy;                 /* client offset inside the frame */
    int ibw, obw;               /* inner (drawn) and outer (X border) width */
    int th;                     /* title bar thickness in use */
    int tpos;                   /* title position in use */

    int mapped;                 /* we consider it visible */
    int hidden;                 /* mapped on the plane but currently off screen */
    int fullscreen;
    int ignore_unmap;
    int has_delete;             /* supports WM_DELETE_WINDOW */
    int has_take_focus;         /* supports WM_TAKE_FOCUS */
    int wants_input;            /* WM_HINTS InputHint */
    Window transient_for;
    int min_w, min_h, max_w, max_h;

    FsState fs;
    unsigned long serial;       /* creation order, newer = larger */
    char title[MAX_TITLE];
};

/* ------------------------------------------------------------- X11 atoms etc */

typedef struct Atoms {
    Atom WM_PROTOCOLS;
    Atom WM_DELETE_WINDOW;
    Atom WM_TAKE_FOCUS;
    Atom WM_STATE;
    Atom WM_NAME;
    Atom WM_CLASS;
    Atom NET_SUPPORTED;
    Atom NET_SUPPORTING_WM_CHECK;
    Atom NET_WM_NAME;
    Atom NET_ACTIVE_WINDOW;
    Atom NET_CLIENT_LIST;
    Atom NET_CLOSE_WINDOW;
    Atom NET_WM_STATE;
    Atom NET_WM_STATE_FULLSCREEN;
    Atom NET_WM_WINDOW_TYPE;
    Atom NET_WM_WINDOW_TYPE_DIALOG;
    Atom NET_WM_PID;
    Atom UTF8_STRING;
} Atoms;

/* --------------------------------------------------------------- global state */

extern Display *dpy;
extern int screen_num;
extern Window root;
extern int screen_w, screen_h;

extern Config cfg;
extern Client *clients;         /* newest first, so next/prev follow creation */
extern Client *focused;
extern Coord view_x, view_y;

extern Atoms atoms;

#include <signal.h>

extern volatile sig_atomic_t running;
extern volatile sig_atomic_t reload_requested;

/* --------------------------------------------------------------------- util.c */

void *xmalloc(size_t n);
void *xcalloc(size_t n, size_t sz);
void *xrealloc(void *p, size_t n);
char *xstrdup(const char *s);
void pith_warn(const char *fmt, ...);
void pith_debug(const char *fmt, ...);
void pith_die(const char *fmt, ...);

/* -------------------------------------------------------------------- plane.c */

void plane_set_view(Coord x, Coord y);
void plane_scroll(int dir, long amount);
void plane_center(Coord wx, Coord wy, int w, int h);
int plane_screen(Coord world, Coord view);
Coord plane_from_screen(int screen);
void frame_layout(int w, int h, int ibw, int th, int tpos,
                  int *fw, int *fh, int *cx, int *cy);

/* -------------------------------------------------------------------- state.c */

void client_list_add(Client *c);
void client_list_remove(Client *c);
Client *client_by_window(Window w);
Client *client_by_frame(Window f);
int client_selectable(const Client *c);
Client *client_cycle(Client *from, int dir);
unsigned long client_serial_next(void);
void fs_begin(FsState *fs, Coord wx, Coord wy, int w, int h);
int fs_end(FsState *fs, Coord *wx, Coord *wy, int *w, int *h);

/* ------------------------------------------------------------------- config.c */

void config_defaults(Config *c);
void config_free(Config *c);
int config_parse_file(Config *c, const char *path);
int config_load(Config *dst);
char *config_path(void);

int action_parse(char **words, int nwords, Action *out);
void action_free(Action *a);
void action_copy(Action *dst, const Action *src);
const char *action_name(ActionType t);
long action_amount(const Action *a);

int command_parse(char **words, int nwords, Command *out);
void command_free(Command *c);
void command_copy(Command *dst, const Command *src);

/* ------------------------------------------------------------------- icccm.c */

void icccm_init(void);
void icccm_set_supported(void);
void icccm_check_other_wm(void);
void icccm_update_client_list(void);
void icccm_set_active_window(Client *c);
void icccm_read_client(Client *c);
void icccm_update_state(Client *c);
void icccm_delete_client(Client *c);
void icccm_take_focus(Client *c);
void icccm_finish(void);

/* -------------------------------------------------------------------- decor.c */

int decor_init(void);
void decor_finish(void);
void decor_layout(Client *c);
void decor_paint(Client *c);
void decor_paint_all(void);
void decor_setup_frame(Client *c);
int decor_theme_load(const char *path);
void decor_reload(void);
unsigned long decor_selection_pixel(void);

/* ------------------------------------------------------------------- client.c */

Client *client_manage(Window w, int already_mapped);
void client_unmanage(Client *c, int destroyed);
void client_focus(Client *c);
void client_raise(Client *c);
void client_lower(Client *c);
void client_place(Client *c);
void client_apply_geometry(Client *c);
void client_configure(Client *c, int x, int y, int w, int h); /* world coords */
void client_move(Client *c, Coord dx, Coord dy);
void client_resize(Client *c, int w, int h);
void client_toggle_fullscreen(Client *c);
void client_center_view(Client *c);
void client_ensure_visible(Client *c);
void client_set_title(Client *c);
Client *client_under_pointer(void);
Client *client_focused_or_pointer(void);
void client_activate(Client *c);
void client_release_all(void);

/* Terminal placement: actions.c expects a window, client.c applies it. */
void term_expect(long pid, Coord wx, Coord wy, int w, int h);
int term_apply(Client *c);

/* -------------------------------------------------------------------- input.c */

int input_init(void);
void input_finish(void);
void input_grab_window(Client *c);
void input_ungrab_window(Client *c);
void input_regrab_all(void);
void input_grab_root(void);
void input_handle_key(XKeyEvent *ev);
void input_handle_button_press(XButtonEvent *ev);
void input_handle_button_release(XButtonEvent *ev);
void input_handle_motion(XMotionEvent *ev);

/* ------------------------------------------------------------------ actions.c */

int action_run(Action *a, int release);
void action_spawn(char *const *argv);
void action_term(void);

/* ----------------------------------------------------------------------- wm.c */

int wm_init(int argc, char **argv);
void wm_run(void);
void wm_cleanup(void);
void wm_apply_view(void);
void wm_reload(void);
void wm_pointer_position(int *x, int *y);
int wm_wait(long ms);

#endif /* PITHWM_H */
