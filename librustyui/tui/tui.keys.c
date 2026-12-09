// tui.keys.c
//    This is part of rustyrig-fw.
// https://github.com/pripyatautomations/rustyrig-fw
//
// Do not pay money for this, except donations to the project, if you wish to.
// The software is not for sale. It is freely available, always.
//
// Licensed under MIT license, if built without mongoose or GPL if built with.
//
// Socket backend for io subsys
//
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <time.h>
#include <string.h>
#include <signal.h>
#include <sys/ioctl.h>
#include <stdbool.h>
#include <termios.h>
#include <unistd.h>
#include <librustyaxe/core.h>
#include <librustyui/tui.h>
#include <librustyui/tui.workspace.h>
#include "termkey.h"
extern bool rrui_tui_key(TermKey *, const TermKeyKey *);
#include <glib.h>
#include <glib-unix.h>
#include <fcntl.h>

extern int tui_window_swap(int c, int key);
extern int handle_alt_left(int c, int key);
extern int handle_alt_right(int c, int key);

static struct termios orig_termios;
static bool orig_termios_valid = false;
static bool raw_mode_enabled = false;
static int orig_stdin_flags = -1;
char input_buf[TUI_INPUTLEN];
int tui_input_len = 0;
int tui_cursor_pos = 0;
static char *input_history[HISTORY_LINES];
static int history_count = 0;
static int history_index = -1;
static bool shared_input_history = true;

void tui_set_shared_input_history(bool shared) {
   shared_input_history = shared;
   history_index = shared ? history_count : -1;
}

static char **active_history(int **count, int **index) {
   tui_window_t *window = tui_active_window();

   if (shared_input_history || !window) {
      *count = &history_count;
      *index = &history_index;

      return input_history;
   }
   *count = &window->history_count;
   *index = &window->history_index;

   return window->input_history;
}

const char *history_prev(void) {
   int *count = NULL, *index = NULL;
   char **history = active_history(&count, &index);

   if (*count == 0) {
      return NULL;
   }

   if (*index < 0) {
      *index = *count - 1;
   } else if (*index > 0) {
      (*index)--;
   }

   return history[*index];
}

const char *history_next(void) {
   int *count = NULL, *index = NULL;
   char **history = active_history(&count, &index);

   if (*count == 0 || *index < 0) {
      return NULL;
   }
   (*index)++;

   if (*index >= *count) {
      *index = -1;

      return "";
   }

   return history[*index];
}

void history_add(const char *line) {
   if (!line || !*line) {
      return;
   }

   int *count = NULL, *index = NULL;
   char **history = active_history(&count, &index);

   if (*count >= HISTORY_LINES) {
      free(history[0]);
      memmove(history, history + 1, sizeof(history[0]) * (HISTORY_LINES - 1));
      (*count)--;
   }
   history[*count] = strndup(line, TUI_INPUTLEN - 1);

   if (!history[*count]) {
      return;
   }
   (*count)++;
   *index = *count;
}

// --- PgUp / PgDn handlers with partial last page support ---
int handle_pgup(int count, int key) {
   tui_window_t *w = tui_active_window();

   if (!w) {
      return 0;
   }
   int page = tui_rows() - 3; // screen minus status+input

   if (page < 1) {
      page = 1;
   }
   w->scroll_offset += page; /* renderer clamps physical wrapped rows */
   tui_redraw_request();
   return 1;
}

int handle_pgdn(int count, int key) {
   tui_window_t *w = tui_active_window();

   if (!w) {
      return 0;
   }
   int page = tui_rows() - 3;

   if (page < 1) {
      page = 1;
   }

   if (w->scroll_offset - page < 0) {
      w->scroll_offset = 0; // stop at bottom of buffer
   } else {
      w->scroll_offset -= page;
   }
   tui_redraw_request();
   return 1;
}

int handle_ptt_button(int count, int key) {
   tui_window_t *w = tui_active_window();

   if (!w) {
      return 0;
   }
   tui_print(w, "* F13 (PTT) pressed!");

   return 0;
}

void tui_raw_mode(bool enabled) {
   if (enabled) {
      if (raw_mode_enabled) {
         return;
      }
      struct termios raw;

      if (tcgetattr(STDIN_FILENO, &orig_termios) != 0) {
         return;
      }
      orig_termios_valid = true;

      raw = orig_termios;
      raw.c_lflag &= ~(ECHO | ICANON | IEXTEN | ISIG);
      raw.c_iflag &= ~(IXON | ICRNL);
      raw.c_oflag &= ~(OPOST);
      raw.c_cc[VMIN] = 1;
      raw.c_cc[VTIME] = 0;

      cfmakeraw(&raw);

      if (tcsetattr(STDIN_FILENO, TCSAFLUSH, &raw) == 0) {
         raw_mode_enabled = true;
      }
   } else if (orig_termios_valid) {
      tcsetattr(STDIN_FILENO, TCSAFLUSH, &orig_termios);
      raw_mode_enabled = false;
   }
}

void handle_enter_key(tui_window_t *win, int cursor) {
   //   Log(LOG_CRIT, "tui.keys", "ENTER: %s", input_buf);
   if (!win) {
      return;
   }
   input_buf[tui_input_len] = '\0';

   if (tui_input_len > 0 && tui_input_blocked_cb && tui_input_blocked_cb(input_buf)) {
      tui_update_input_line();

      return;
   }

   if (tui_input_len > 0) {
      history_add(input_buf);

      if (tui_readline_cb) {
         tui_readline_cb(input_buf);
      } else {
         Log(LOG_DEBUG, "tui.keys", "no tui_readline_cb");
      }
      tui_input_len = 0;
      input_buf[0] = '\0';
   }
   cursor = 0;
   tui_update_input_line();
}

//////////////
bool (*tui_input_blocked_cb)(const char *input) = NULL;
bool (*tui_readline_cb)(const char *input) = NULL;

static TermKey *tk = NULL;
static guint stdin_watch_id = 0;

#define TUI_HOTKEY_MAX 32
struct tui_hotkey_binding {
   unsigned key;
   unsigned modifiers;
   tui_hotkey_cb_t callback;
   void *user_data;
};
static struct tui_hotkey_binding hotkeys[TUI_HOTKEY_MAX];
static tui_key_dispatcher_t key_dispatcher;
static void *key_dispatcher_data;

void tui_set_key_dispatcher(tui_key_dispatcher_t callback, void *data) {
   key_dispatcher = callback;
   key_dispatcher_data = data;
}

static bool dispatch_host_key(TermKey *term, tui_window_t *win, const TermKeyKey *key) {
   if (!key_dispatcher) {
      return false;
   }
   char name[32] = {0};
   const char *value = NULL;
   unsigned mods = (unsigned)key->modifiers;
   if (key->type == TERMKEY_TYPE_UNICODE) {
      long cp = key->code.codepoint;
      if ((mods & TERMKEY_KEYMOD_CTRL) && cp == 0) {
         value = "space";
      } else if ((mods & TERMKEY_KEYMOD_CTRL) && cp >= 1 && cp <= 26) {
         name[0] = (char)('A' + cp - 1);
         value = name;
      } else if (cp == ' ') {
         value = "space";
      } else if (cp > 0 && cp <= 0x10ffff && g_unichar_validate((gunichar)cp)) {
         g_unichar_to_utf8((gunichar)cp, name);
         value = name;
      }
   } else if (key->type == TERMKEY_TYPE_KEYSYM) {
      value = termkey_get_keyname(term, key->code.sym);
      if (key->code.sym == TERMKEY_SYM_ENTER) value = "Return";
   } else if (key->type == TERMKEY_TYPE_FUNCTION) {
      g_snprintf(name, sizeof(name), "F%d", key->code.number);
      value = name;
   }
   return value && *value && key_dispatcher(win, value, mods, key_dispatcher_data);
}

bool tui_hotkey_register(unsigned key, unsigned modifiers, tui_hotkey_cb_t callback, void *user_data) {
   if (!callback) {
      return false;
   }

   for (unsigned i = 0; i < TUI_HOTKEY_MAX; i++) {
      if (hotkeys[i].callback && hotkeys[i].key == key && hotkeys[i].modifiers == modifiers) {
         hotkeys[i] = (struct tui_hotkey_binding){key, modifiers, callback, user_data};

         return true;
      }
   }

   for (unsigned i = 0; i < TUI_HOTKEY_MAX; i++) {
      if (!hotkeys[i].callback) {
         hotkeys[i] = (struct tui_hotkey_binding){key, modifiers, callback, user_data};

         return true;
      }
   }

   return false;
}

bool tui_hotkey_unregister(unsigned key, unsigned modifiers, tui_hotkey_cb_t callback, void *user_data) {
   for (unsigned i = 0; i < TUI_HOTKEY_MAX; i++) {
      if (hotkeys[i].callback == callback && hotkeys[i].user_data == user_data && hotkeys[i].key == key && hotkeys[i].modifiers == modifiers) {
         hotkeys[i].callback = NULL;

         return true;
      }
   }

   return false;
}

bool tui_hotkey_dispatch(tui_window_t *win, unsigned key, unsigned modifiers) {
   for (unsigned i = 0; i < TUI_HOTKEY_MAX; i++) {
      if (hotkeys[i].callback && hotkeys[i].key == key && (modifiers & hotkeys[i].modifiers) == hotkeys[i].modifiers) {
         return hotkeys[i].callback(win, key, modifiers, hotkeys[i].user_data);
      }
   }

   return false;
}

// GLib fd source: called when stdin is readable
static gboolean stdin_ev_cb(gint fd, GIOCondition condition, gpointer data);

void tui_keys_init(void) {
   tk = termkey_new(STDIN_FILENO, TERMKEY_FLAG_CTRLC | TERMKEY_FLAG_RAW | TERMKEY_FLAG_NOTERMIOS);

   if (!tk) {
      Log(LOG_WARN, "tui.keys", "Unable to initialize terminal input; keyboard input disabled");

      return;
   }
   termkey_set_canonflags(tk, TERMKEY_CANON_DELBS);

   // stdin must be non-blocking for the GLib fd source
   orig_stdin_flags = fcntl(STDIN_FILENO, F_GETFL, 0);

   if (orig_stdin_flags >= 0) {
      fcntl(STDIN_FILENO, F_SETFL, orig_stdin_flags | O_NONBLOCK);
   }

   stdin_watch_id = g_unix_fd_add(STDIN_FILENO, G_IO_IN, stdin_ev_cb, NULL);
}

void tui_keys_fini(void) {
   if (stdin_watch_id) {
      g_source_remove(stdin_watch_id);
      stdin_watch_id = 0;
   }

   if (tk) {
      termkey_destroy(tk);
      tk = NULL;
   }

   if (orig_stdin_flags >= 0) {
      fcntl(STDIN_FILENO, F_SETFL, orig_stdin_flags);
      orig_stdin_flags = -1;
   }

   for (int i = 0; i < history_count; i++) {
      free(input_history[i]);
      input_history[i] = NULL;
   }

   history_count = 0;
   history_index = -1;
   memset(hotkeys, 0, sizeof(hotkeys));
}

static gboolean stdin_ev_cb(gint fd, GIOCondition condition, gpointer data) {
   TermKeyResult res;
   TermKeyKey key;

   termkey_advisereadable(tk);

   while ((res = termkey_getkey(tk, &key)) != TERMKEY_RES_NONE) {
      if (res == TERMKEY_RES_EOF) {
         break;
      }

      if (res == TERMKEY_RES_AGAIN) {
         break; /* Paint already-dispatched keys before waiting for more bytes. */
      }
      if (res != TERMKEY_RES_KEY) {
         break;
      }
      /* Normalize alternate Home/End and Tab encodings before dispatch. */
      if (key.type == TERMKEY_TYPE_KEYSYM) {
         if (key.code.sym == TERMKEY_SYM_FIND) {
            key.code.sym = TERMKEY_SYM_HOME;
         }
         if (key.code.sym == TERMKEY_SYM_SELECT) {
            key.code.sym = TERMKEY_SYM_END;
         }
      } else if (key.type == TERMKEY_TYPE_UNICODE && key.code.codepoint == '\t') {
         key.type = TERMKEY_TYPE_KEYSYM;
         key.code.sym = TERMKEY_SYM_TAB;
      }
      /* Application-level exit and Escape navigation need first refusal.
       * A focused form/side panel must not swallow Ctrl+C or the host's
       * designated close-view key. Other keys retain form-first dispatch. */
      const bool ctrl_c = key.type == TERMKEY_TYPE_UNICODE &&
         (key.modifiers & TERMKEY_KEYMOD_CTRL) &&
         (key.code.codepoint == 'c' || key.code.codepoint == 'C' ||
          key.code.codepoint == 3);
      const bool escape = key.type == TERMKEY_TYPE_KEYSYM &&
         key.code.sym == TERMKEY_SYM_ESCAPE;
      if ((ctrl_c || escape) &&
          dispatch_host_key(tk,tui_active_window(),&key)) {
         tui_redraw_request();
         continue;
      }
      if (rrui_tui_key(tk, &key)) {
         continue;
      }
      tui_window_t *win = tui_active_window();

      if (!win) {
         continue;
      }
      if (dispatch_host_key(tk, win, &key)) {
         tui_redraw_request();
         continue;
      }
      int handled = 0;

      /* Some terminals report Ctrl-Tab as a Unicode TAB with Ctrl, others as a special keysym. Support both encodings. */
      if (key.type == TERMKEY_TYPE_UNICODE && key.code.codepoint == '\t' && (key.modifiers & TERMKEY_KEYMOD_CTRL) && !(key.modifiers & TERMKEY_KEYMOD_ALT) &&
          tui_hotkey_dispatch(win, TERMKEY_SYM_TAB, key.modifiers)) {
         tui_redraw_request();
         continue;
      }

      if (key.type == TERMKEY_TYPE_MOUSE) {
         TermKeyMouseEvent ev;
         int button = 0, row = 0, col = 0;

         if (termkey_interpret_mouse(tk, &key, &ev, &button, &row, &col) == TERMKEY_RES_KEY) {
            if (win->view_mouse && win->view_mouse(win, row, col, button, (int)ev, key.modifiers, win->view_data)) {
               tui_redraw_request();
            } else if (!win->view_draw && ev == TERMKEY_MOUSE_PRESS && (button == 4 || button == 5)) {
               int width = rrui_tui_chat_width(tui_rows(), tui_cols(), false);
               bool framed = tui_rows() >= 9 && width >= 20;
               if (col <= width && row >= (framed ? 3 : 2) && row < (framed ? tui_rows() - 3 : tui_rows() - 1)) {
                  win->scroll_offset = MAX(0, win->scroll_offset + (button == 4 ? 3 : -3));
                  tui_redraw_request();
               }
            }
         }
         continue; /* Mouse input must never enter the command line. */
      }

      /* Structured tabs get first refusal on ordinary keys; preserve global Alt-window shortcuts so users can always leave the view. */
      if (win->view_key && !(key.modifiers & TERMKEY_KEYMOD_ALT) &&
          win->view_key(win,
                        key.type == TERMKEY_TYPE_UNICODE  ? (unsigned)key.code.codepoint
                        : key.type == TERMKEY_TYPE_KEYSYM ? (unsigned)key.code.sym
                                                          : 0,
                        key.modifiers, win->view_data)) {
         tui_redraw_request();
         continue;
      }
      // --- compute 'c' for debug / line editing ---
      int c = 0;

      if (key.type == TERMKEY_TYPE_UNICODE) {
         c = key.code.codepoint;
      } else if (key.type == TERMKEY_TYPE_KEYSYM) {
         switch (key.code.sym) {
            case TERMKEY_SYM_BACKSPACE: {
               c = 0x08;
               break;
            }
            case TERMKEY_SYM_DELETE: {
               c = TERMKEY_SYM_DELETE;
               break;
            }
            case TERMKEY_SYM_ENTER: {
               c = '\n';
               break;
            }
            default: {
               c = key.code.sym;
               break;
            }
         }
      }

      // --- log the key for debugging ---
      //      Log(LOG_DEBUG, "tui.key", "key: type=%d code=%d mod=%d c=%d", key.type,
      // key.code.codepoint, key.modifiers, c);
      // --- Hotkeys / special keys ---
      // Ctrl-Space is reported as a control character by some terminals and
      // as a literal space with the CTRL modifier by others.
      if (key.type == TERMKEY_TYPE_UNICODE && (key.modifiers & TERMKEY_KEYMOD_CTRL) && (key.code.codepoint == 0 || key.code.codepoint == ' ')) {
         handled = tui_hotkey_dispatch(win, key.code.codepoint, key.modifiers);
      }

      if (key.type == TERMKEY_TYPE_KEYSYM) {
         switch (key.code.sym) {
            case TERMKEY_SYM_ENTER: {
               if (key.modifiers & TERMKEY_KEYMOD_ALT) {
                  handled = tui_hotkey_dispatch(win, key.code.sym, key.modifiers);
               } else {
                  handle_enter_key(win, 0);
                  tui_input_len = 0;
                  tui_cursor_pos = 0;
                  memset(input_buf, 0, sizeof(input_buf));
                  handled = 1;
               }
               break;
            }

            case TERMKEY_SYM_TAB: {
               if (key.modifiers & TERMKEY_KEYMOD_CTRL) {
                  handled = tui_hotkey_dispatch(win, TERMKEY_SYM_TAB, key.modifiers);
                  break;
               }

               if (!(key.modifiers & (TERMKEY_KEYMOD_CTRL | TERMKEY_KEYMOD_ALT | TERMKEY_KEYMOD_SHIFT))) {
                  handled = tui_do_completion(win);
               }
               break;
            }

            case TERMKEY_SYM_PAGEUP: {
               handled = handle_pgup(1, key.code.sym);
               break;
            }

            case TERMKEY_SYM_PAGEDOWN: {
               handled = handle_pgdn(1, key.code.sym);
               break;
            }

            case TERMKEY_SYM_HOME: {
               tui_cursor_pos = 0;
               handled = 1;
               break;
            }

            case TERMKEY_SYM_END: {
               tui_cursor_pos = tui_input_len;
               handled = 1;
               break;
            }

            case TERMKEY_SYM_LEFT: {
               if (key.modifiers & TERMKEY_KEYMOD_CTRL) {
                  // move cursor to start of previous word
                  while (tui_cursor_pos > 0 && input_buf[tui_cursor_pos - 1] == ' ') {
                     tui_cursor_pos--;
                  }
                  while (tui_cursor_pos > 0 && input_buf[tui_cursor_pos - 1] != ' ') {
                     tui_cursor_pos--;
                  }
                  handled = 1;
               } else if (key.modifiers & TERMKEY_KEYMOD_ALT) {
                  handled = handle_alt_left(1, key.code.sym);
               } else {
                  if (tui_cursor_pos > 0) {
                     tui_cursor_pos--;
                  }
                  handled = 1;
               }
               break;
            }

            case TERMKEY_SYM_RIGHT: {
               if (key.modifiers & TERMKEY_KEYMOD_CTRL) {
                  // move cursor to start of next word
                  while (tui_cursor_pos < tui_input_len && input_buf[tui_cursor_pos] != ' ') {
                     tui_cursor_pos++;
                  }
                  while (tui_cursor_pos < tui_input_len && input_buf[tui_cursor_pos] == ' ') {
                     tui_cursor_pos++;
                  }
                  handled = 1;
               } else if (key.modifiers & TERMKEY_KEYMOD_ALT) {
                  handled = handle_alt_right(1, key.code.sym);
               } else {
                  if (tui_cursor_pos < tui_input_len) {
                     tui_cursor_pos++;
                  }
                  handled = 1;
               }
               break;
            }

            case TERMKEY_SYM_UP: {
               const char *prev = history_prev();

               if (prev) {
                  strlcpy(input_buf, prev, TUI_INPUTLEN);
                  tui_input_len = strlen(input_buf);
                  input_buf[tui_input_len] = '\0';
                  tui_cursor_pos = tui_input_len;
               }
               handled = 1;
               break;
            }

            case TERMKEY_SYM_DOWN: {
               const char *next = history_next();

               if (next) {
                  strlcpy(input_buf, next, TUI_INPUTLEN);
                  tui_input_len = strlen(next);
                  input_buf[tui_input_len] = '\0';
                  tui_cursor_pos = tui_input_len;
               }
               handled = 1;
               break;
            }
            default: {
               if ((key.modifiers & TERMKEY_KEYMOD_ALT) && key.code.sym >= '0' && key.code.sym <= '9') {
                  handled = tui_window_swap(1, key.code.sym - '0');
               }
               break;
            }
         }
      }

      /* Escape-prefixed letters are reported as Alt+Unicode by termkey. Continue the Alt-1..Alt-0 window sequence with the QWERTY home row:
       * Esc-Q selects window 11 through Esc-P selecting window 20. */
      if (!handled && key.type == TERMKEY_TYPE_UNICODE && (key.modifiers & TERMKEY_KEYMOD_ALT)) {
         handled = tui_hotkey_dispatch(win, (unsigned)key.code.codepoint, key.modifiers);

         if (handled) {
            continue;
         }
         const char *window_keys = "qwertyuiop";
         const char *match = strchr(window_keys, (int)key.code.codepoint);

         if (match) {
            int window_id = 11 + (int)(match - window_keys);
            (void)tui_window_focus_id(window_id);
            handled = 1;
            tui_redraw_screen();
         }
      }

      /* A full-height view has no command prompt. Unhandled keys must not mutate the hidden chat input, but global hotkeys above still work. */
      if (win->view_draw && win->view_full_height) {
         continue;
      }

      // --- Ctrl line editing ---
      if (!handled && (key.modifiers & TERMKEY_KEYMOD_CTRL)) {
         char insert = 0;

         switch (c) {
            case '_': {
               insert = 0x1F; // Underline (alternate)
               break;
            }
            case 'A':
            case 'a':
            case 0x01: // Ctrl-A
            {
               tui_cursor_pos = 0;
               handled = 1;
               break;
            }
            case 'B':
            case 'b': {
               insert = 0x02; // Bold
               break;
            }
            case 'C':
            case 'c': {
               insert = 0x03; // Color code
               break;
            }
            case 'E':
            case 'e':
            case 0x05: // Ctrl-E
            {
               tui_cursor_pos = tui_input_len;
               handled = 1;
               break;
            }
            case 'I':
            case 'i': {
               insert = 0x1D; // Italic
               break;
            }
            case 'O':
            case 'o': {
               insert = 0x0F; // Reset
               break;
            }
            case 'R':
            case 'r': {
               insert = 0x16; // Reverse (not well supported)
               break;
            }
            case 'U':
            case 'u': {
               tui_input_len = 0;
               tui_cursor_pos = 0;
               input_buf[0] = '\0';
               handled = 1;
               break;
            }
            case 'W':
            case 'w':
            case 0x17: // Ctrl-W
            {
               if (tui_cursor_pos > 0) {
                  int i = tui_cursor_pos - 1;
                  while (i >= 0 && input_buf[i] == ' ') {
                     i--;
                  }
                  while (i >= 0 && input_buf[i] != ' ') {
                     i--;
                  }
                  int start = i + 1;
                  memmove(&input_buf[start], &input_buf[tui_cursor_pos], tui_input_len - tui_cursor_pos + 1);
                  tui_input_len -= (tui_cursor_pos - start);
                  tui_cursor_pos = start;
               }
               handled = 1;
               break;
            }
            case 'D':
            case 'd':
            case 0x04: // Ctrl-D: delete forward
            {
               if (tui_cursor_pos < tui_input_len) {
                  memmove(&input_buf[tui_cursor_pos], &input_buf[tui_cursor_pos + 1], tui_input_len - tui_cursor_pos);
                  tui_input_len--;
               }
               handled = 1;
               break;
            }
            case 'K':
            case 'k':
            case 0x0b: // Ctrl-K: kill to end of line
            {
               input_buf[tui_cursor_pos] = '\0';
               tui_input_len = tui_cursor_pos;
               handled = 1;
               break;
            }
            case 'X':
            case 'x': {
               // Switch to the next server
               break;
            }
            case 0x08: {
               // Ctrl-H
               if (tui_cursor_pos > 0) {
                  memmove(&input_buf[tui_cursor_pos - 1], &input_buf[tui_cursor_pos], tui_input_len - tui_cursor_pos + 1);
                  tui_cursor_pos--;
                  tui_input_len--;
               }
               handled = 1;
               break;
            }
         }

         if (insert && tui_input_len < TUI_INPUTLEN - 1) {
            memmove(&input_buf[tui_cursor_pos + 1], &input_buf[tui_cursor_pos], tui_input_len - tui_cursor_pos + 1);
            input_buf[tui_cursor_pos] = insert;
            tui_cursor_pos++;
            tui_input_len++;
            handled = 1;
         }
      }

      // --- Backspace / Delete / Enter ---
      if (!handled) {
         switch (c) {
            case '\n': {
               handle_enter_key(win, 0);
               tui_input_len = tui_cursor_pos = 0;
               input_buf[0] = '\0';
               handled = 1;
               break;
            }
            case 0x08:
            case 0x7f: {
               if (tui_cursor_pos > 0) {
                  memmove(&input_buf[tui_cursor_pos - 1], &input_buf[tui_cursor_pos], tui_input_len - tui_cursor_pos + 1);
                  tui_cursor_pos--;
                  tui_input_len--;
               }
               handled = 1;
               break;
            }
            case '1':
            case '2':
            case '3':
            case '4':
            case '5':
            case '6':
            case '7':
            case '8':
            case '9':
            case '0': {
               if (key.modifiers & TERMKEY_KEYMOD_ALT) {
                  tui_window_swap(1, c);
                  handled = 1;
               }
               break;
            }
            case TERMKEY_SYM_DELETE: {
               if (tui_cursor_pos < tui_input_len) {
                  memmove(&input_buf[tui_cursor_pos], &input_buf[tui_cursor_pos + 1], tui_input_len - tui_cursor_pos);
                  tui_input_len--;
               }
               handled = 1;
               break;
            }
         }
      }

      // --- Insert printable Unicode ---
      if (!handled && key.type == TERMKEY_TYPE_UNICODE && c >= 0x20) {
         if (tui_input_len < TUI_INPUTLEN - 1) {
            memmove(&input_buf[tui_cursor_pos + 1], &input_buf[tui_cursor_pos], tui_input_len - tui_cursor_pos + 1);
            input_buf[tui_cursor_pos++] = c;
            tui_input_len++;
         }
         handled = 1;
      }

      // --- Redraw after any modification ---
      if (handled) {
         tui_redraw_request();
      }
   }
   /* Coalesce the input batch into one frame, not the next clock tick. */
   tui_redraw_if_pending();
   return G_SOURCE_CONTINUE;
}
