#!/usr/bin/env bash
set -euo pipefail

# Linux probe. Build hl, libhl, sdl.hdll and ui.hdll from this checkout and make SDL3 available to pkg-config.
root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/../.." && pwd)
scratch=$(mktemp -d)
trap 'rm -rf -- "$scratch"' EXIT
cd "$root"

export LD_LIBRARY_PATH="$root${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
export SDL_VIDEO_DRIVER=${SDL_VIDEO_DRIVER:-offscreen}
export LIBGL_ALWAYS_SOFTWARE=1

cat > "$scratch/wait_event_probe.c" <<'EOF'
#define _GNU_SOURCE
#include <SDL3/SDL.h>
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

static pthread_t g_worker;
static bool g_worker_active = false;
static pthread_mutex_t g_sync_mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_sync_cv = PTHREAD_COND_INITIALIZER;
static bool g_cancel_worker = false;
static int g_cancel_pipe[2] = { -1, -1 };

// Event-filter isolation: block unsolicited OS/backend events while letting probe-pushed events through.
static _Thread_local bool g_in_probe_push = false;
static bool SDLCALL probe_event_filter(void *userdata, SDL_Event *event) {
    (void)userdata;
    (void)event;
    return g_in_probe_push;
}

// Early-wakeup synchronization state (gated on actual SDL_WaitEventTimeout entry).
static bool g_arm_early_wake = false;
static bool g_early_wait_entered = false;
static bool g_early_pushed_after_entry = false;
static Uint64 g_early_entry_ns = 0;
static Uint64 g_early_return_ns = 0;

// Synthetic main-thread FileDialogCallback state.
static bool g_dialog_pending = false;
static SDL_DialogFileCallback g_dialog_cb = NULL;
static void *g_dialog_userdata = NULL;
static SDL_WindowID g_dialog_win_id = 0;

// Worker-GC wait-entry marker path.
static bool g_arm_gc_marker = false;
static char g_gc_marker_path[544];
static _Thread_local bool g_in_armed_wait = false;

static bool query_hl_is_blocking(void) {
    static bool (*fn)(void) = NULL;
    if (!fn) {
        fn = (bool (*)(void))dlsym(RTLD_DEFAULT, "hl_is_blocking");
        if (!fn) {
            fprintf(stderr, "probe: hl_is_blocking symbol not found\n");
            abort();
        }
    }
    return fn();
}

static void close_cancel_pipe(void) {
    if (g_cancel_pipe[0] >= 0) {
        close(g_cancel_pipe[0]);
        g_cancel_pipe[0] = -1;
    }
    if (g_cancel_pipe[1] >= 0) {
        close(g_cancel_pipe[1]);
        g_cancel_pipe[1] = -1;
    }
}

static void join_worker(void) {
    if (g_worker_active) {
        pthread_mutex_lock(&g_sync_mu);
        g_cancel_worker = true;
        pthread_cond_broadcast(&g_sync_cv);
        pthread_mutex_unlock(&g_sync_mu);
        if (g_cancel_pipe[1] >= 0) {
            char b = 'x';
            ssize_t ignored = write(g_cancel_pipe[1], &b, 1);
            (void)ignored;
        }
        pthread_join(g_worker, NULL);
        g_worker_active = false;
        g_cancel_worker = false;
        close_cancel_pipe();
    }
}

static SDL_Event make_expose(SDL_WindowID win_id) {
    SDL_Event ev;
    SDL_zero(ev);
    ev.type = SDL_EVENT_WINDOW_EXPOSED;
    ev.window.windowID = win_id;
    return ev;
}

static SDL_Event make_key(Uint32 type, SDL_WindowID win_id, SDL_Keycode key, SDL_Scancode scancode) {
    SDL_Event ev;
    SDL_zero(ev);
    ev.type = type;
    ev.key.windowID = win_id;
    ev.key.key = key;
    ev.key.scancode = scancode;
    ev.key.down = (type == SDL_EVENT_KEY_DOWN);
    ev.key.repeat = false;
    return ev;
}

static SDL_Event make_mouse_down(SDL_WindowID win_id, Uint8 button, float x, float y) {
    SDL_Event ev;
    SDL_zero(ev);
    ev.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
    ev.button.windowID = win_id;
    ev.button.button = button;
    ev.button.down = true;
    ev.button.x = x;
    ev.button.y = y;
    return ev;
}

static SDL_Event make_quit(void) {
    SDL_Event ev;
    SDL_zero(ev);
    ev.type = SDL_EVENT_QUIT;
    return ev;
}

static void push_or_abort(SDL_Event *ev) {
    g_in_probe_push = true;
    bool ok = SDL_PushEvent(ev);
    g_in_probe_push = false;
    if (!ok) abort();
}

typedef struct {
    SDL_WindowID win_id;
    int cancel_read_fd;
    char fifo_path[512];
} worker_args;

static void *async_sequence_thread(void *arg) {
    worker_args *a = (worker_args *)arg;
    SDL_WindowID win_id = a->win_id;
    free(a);

    pthread_mutex_lock(&g_sync_mu);
    while (!g_early_wait_entered && !g_cancel_worker) {
        pthread_cond_wait(&g_sync_cv, &g_sync_mu);
    }
    bool cancelled = g_cancel_worker;
    pthread_mutex_unlock(&g_sync_mu);
    if (cancelled) return NULL;

    // Released from inside SDL's backend wait hook after SDL verified the empty queue.
    SDL_Event batch[4];
    batch[0] = make_expose(win_id);
    batch[1] = make_key(SDL_EVENT_KEY_DOWN, win_id, SDLK_B, SDL_SCANCODE_B);
    batch[2] = make_key(SDL_EVENT_KEY_UP, win_id, SDLK_B, SDL_SCANCODE_B);
    batch[3] = make_quit();

    pthread_mutex_lock(&g_sync_mu);
    g_early_pushed_after_entry = true;
    pthread_mutex_unlock(&g_sync_mu);
    if (SDL_PeepEvents(batch, 4, SDL_ADDEVENT, 0, 0) != 4) abort();
    return NULL;
}

static void *fifo_wake_thread(void *arg) {
    worker_args *a = (worker_args *)arg;
    SDL_WindowID win_id = a->win_id;
    int cancel_fd = a->cancel_read_fd;
    char path[512];
    memcpy(path, a->fifo_path, sizeof(path));
    free(a);

    // O_RDWR | O_NONBLOCK opens the FIFO immediately so cancellation never stalls in open().
    int fd = open(path, O_RDWR | O_NONBLOCK);
    if (fd < 0) return NULL;

    struct pollfd pfds[2];
    pfds[0].fd = fd;
    pfds[0].events = POLLIN;
    pfds[1].fd = cancel_fd;
    pfds[1].events = POLLIN;

    int rc;
    do {
        rc = poll(pfds, 2, 5000);
    } while (rc < 0 && errno == EINTR);

    if (rc > 0 && (pfds[0].revents & POLLIN)) {
        char buf = 0;
        ssize_t n = read(fd, &buf, 1);
        if (n == 1 && buf == '1') {
            SDL_Event ev = make_key(SDL_EVENT_KEY_DOWN, win_id, SDLK_D, SDL_SCANCODE_D);
            push_or_abort(&ev);
        }
    }
    close(fd);
    return NULL;
}

void SDL_ShowOpenFileDialog(SDL_DialogFileCallback callback, void *userdata,
                            SDL_Window *window, const SDL_DialogFileFilter *filters,
                            int nfilters, const char *default_location, bool allow_many) {
    (void)filters;
    (void)nfilters;
    (void)default_location;
    (void)allow_many;
    g_dialog_cb = callback;
    g_dialog_userdata = userdata;
    g_dialog_win_id = window ? SDL_GetWindowID(window) : 0;
    g_dialog_pending = true;
}

static void notify_backend_wait_entered(void) {
    if (!g_in_armed_wait) return;
    bool write_gc_marker = false;
    char marker_path[544];
    pthread_mutex_lock(&g_sync_mu);
    if (g_arm_early_wake && !g_early_wait_entered) {
        g_arm_early_wake = false;
        g_early_entry_ns = SDL_GetTicksNS();
        g_early_return_ns = 0;
        g_early_wait_entered = true;
        pthread_cond_signal(&g_sync_cv);
    }
    if (g_arm_gc_marker) {
        g_arm_gc_marker = false;
        write_gc_marker = true;
        memcpy(marker_path, g_gc_marker_path, sizeof(marker_path));
    }
    pthread_mutex_unlock(&g_sync_mu);
    if (write_gc_marker) {
        int mfd = open(marker_path, O_WRONLY | O_CREAT | O_TRUNC, 0600);
        if (mfd < 0) abort();
        close(mfd);
    }
}

static int (*g_real_ppoll)(struct pollfd *, nfds_t, const struct timespec *, const sigset_t *) = NULL;
static int (*g_real_poll)(struct pollfd *, nfds_t, int) = NULL;
static int (*g_real_nanosleep)(const struct timespec *, struct timespec *) = NULL;

__attribute__((constructor))
static void init_probe_syms(void) {
    g_real_ppoll = (int (*)(struct pollfd *, nfds_t, const struct timespec *, const sigset_t *))dlsym(RTLD_NEXT, "ppoll");
    g_real_poll = (int (*)(struct pollfd *, nfds_t, int))dlsym(RTLD_NEXT, "poll");
    g_real_nanosleep = (int (*)(const struct timespec *, struct timespec *))dlsym(RTLD_NEXT, "nanosleep");
}

int ppoll(struct pollfd *fds, nfds_t nfds, const struct timespec *tmo_p, const sigset_t *sigmask) {
    if (!g_real_ppoll) abort();
    if (g_in_armed_wait && (!tmo_p || tmo_p->tv_sec > 0 || tmo_p->tv_nsec > 0)) {
        notify_backend_wait_entered();
    }
    return g_real_ppoll(fds, nfds, tmo_p, sigmask);
}

int poll(struct pollfd *fds, nfds_t nfds, int timeout) {
    if (!g_real_poll) abort();
    if (g_in_armed_wait && timeout != 0) {
        notify_backend_wait_entered();
    }
    return g_real_poll(fds, nfds, timeout);
}

int nanosleep(const struct timespec *req, struct timespec *rem) {
    if (!g_real_nanosleep) abort();
    if (g_in_armed_wait && req && (req->tv_sec > 0 || req->tv_nsec > 0)) {
        notify_backend_wait_entered();
    }
    return g_real_nanosleep(req, rem);
}

bool SDL_WaitEventTimeout(SDL_Event *event, Sint32 timeoutMS) {
    bool (*real_wait)(SDL_Event *, Sint32) = dlsym(RTLD_NEXT, "SDL_WaitEventTimeout");
    if (!real_wait) abort();

    if (g_dialog_pending) {
        SDL_DialogFileCallback cb = g_dialog_cb;
        void *ud = g_dialog_userdata;
        SDL_WindowID wid = g_dialog_win_id;
        g_dialog_pending = false;
        g_dialog_cb = NULL;
        g_dialog_userdata = NULL;
        if (!query_hl_is_blocking()) {
            fprintf(stderr, "probe: expected hl_is_blocking()==true on SDL_WaitEventTimeout entry\n");
            abort();
        }
        const char *const files[] = { "/tmp/probe-a.txt", "/tmp/probe-b.txt", NULL };
        cb(ud, files, 0);
        if (!query_hl_is_blocking()) {
            fprintf(stderr, "probe: expected hl_is_blocking()==true restored after FileDialogCallback\n");
            abort();
        }
        SDL_Event wake = make_key(SDL_EVENT_KEY_DOWN, wid, SDLK_F, SDL_SCANCODE_F);
        push_or_abort(&wake);
    }

    bool armed_this_call = false;
    pthread_mutex_lock(&g_sync_mu);
    if ((g_arm_early_wake || g_arm_gc_marker) && timeoutMS >= 1000) {
        armed_this_call = true;
    }
    pthread_mutex_unlock(&g_sync_mu);

    if (armed_this_call) g_in_armed_wait = true;
    bool result = real_wait(event, timeoutMS);
    if (armed_this_call) {
        g_in_armed_wait = false;
        pthread_mutex_lock(&g_sync_mu);
        if (g_early_wait_entered && g_early_return_ns == 0) {
            g_early_return_ns = SDL_GetTicksNS();
        }
        pthread_mutex_unlock(&g_sync_mu);
    }
    return result;
}

bool SDL_SetWindowTitle(SDL_Window *window, const char *title) {
    bool (*set_title)(SDL_Window *, const char *) = dlsym(RTLD_NEXT, "SDL_SetWindowTitle");
    if (!set_title) abort();
    if (!set_title(window, title)) return false;

    SDL_WindowID win_id = SDL_GetWindowID(window);
    if (strcmp(title, "probe:isolate-on") == 0) {
        SDL_SetEventFilter(probe_event_filter, NULL);
    } else if (strcmp(title, "probe:assert-not-blocking") == 0) {
        if (query_hl_is_blocking()) {
            fprintf(stderr, "probe: expected hl_is_blocking()==false in Haxe execution\n");
            abort();
        }
    } else if (strcmp(title, "probe:queue-expose") == 0) {
        SDL_Event ev = make_expose(win_id);
        push_or_abort(&ev);
    } else if (strcmp(title, "probe:queue-unhandled") == 0) {
        static Uint32 unhandled_type = 0;
        if (!unhandled_type) unhandled_type = SDL_RegisterEvents(1);
        if (!unhandled_type) abort();
        SDL_Event ev;
        SDL_zero(ev);
        ev.type = unhandled_type;
        push_or_abort(&ev);
    } else if (strcmp(title, "probe:queue-sequence") == 0) {
        SDL_Event ev0 = make_expose(win_id);
        SDL_Event ev1 = make_key(SDL_EVENT_KEY_DOWN, win_id, SDLK_A, SDL_SCANCODE_A);
        SDL_Event ev2 = make_mouse_down(win_id, SDL_BUTTON_LEFT, 19.0f, 27.0f);
        SDL_Event ev3 = make_quit();
        push_or_abort(&ev0);
        push_or_abort(&ev1);
        push_or_abort(&ev2);
        push_or_abort(&ev3);
    } else if (strcmp(title, "probe:queue-quit-terminating") == 0) {
        SDL_Event ev0 = make_expose(win_id);
        SDL_Event ev1 = make_key(SDL_EVENT_KEY_DOWN, win_id, SDLK_C, SDL_SCANCODE_C);
        SDL_Event ev2 = make_quit();
        SDL_Event ev3 = make_key(SDL_EVENT_KEY_DOWN, win_id, SDLK_E, SDL_SCANCODE_E);
        SDL_Event ev4;
        SDL_zero(ev4);
        ev4.type = SDL_EVENT_TERMINATING;
        push_or_abort(&ev0);
        push_or_abort(&ev1);
        push_or_abort(&ev2);
        push_or_abort(&ev3);
        push_or_abort(&ev4);
    } else if (strcmp(title, "probe:async-wake-sequence") == 0) {
        join_worker();
        pthread_mutex_lock(&g_sync_mu);
        g_arm_early_wake = true;
        g_early_wait_entered = false;
        g_early_pushed_after_entry = false;
        g_early_entry_ns = 0;
        g_early_return_ns = 0;
        g_cancel_worker = false;
        pthread_mutex_unlock(&g_sync_mu);
        worker_args *a = calloc(1, sizeof(*a));
        if (!a) abort();
        a->win_id = win_id;
        if (pthread_create(&g_worker, NULL, async_sequence_thread, a) != 0) abort();
        g_worker_active = true;
    } else if (strcmp(title, "probe:verify-early-wake") == 0) {
        join_worker();
        pthread_mutex_lock(&g_sync_mu);
        bool entered = g_early_wait_entered;
        bool pushed = g_early_pushed_after_entry;
        Uint64 entry_ns = g_early_entry_ns;
        Uint64 ret_ns = g_early_return_ns;
        pthread_mutex_unlock(&g_sync_mu);
        if (!entered || !pushed || ret_ns < entry_ns) {
            fprintf(stderr, "probe: early-wake sync failed (entered=%d pushed=%d)\n", entered, pushed);
            abort();
        }
        Uint64 elapsed_ms = (ret_ns - entry_ns) / 1000000ULL;
        if (elapsed_ms >= 1000) {
            fprintf(stderr, "probe: early-wake elapsed out of bounds: %llu ms\n",
                    (unsigned long long)elapsed_ms);
            abort();
        }
    } else if (strncmp(title, "probe:fifo-wake:", 16) == 0) {
        join_worker();
        if (pipe(g_cancel_pipe) != 0) abort();
        worker_args *a = calloc(1, sizeof(*a));
        if (!a) abort();
        a->win_id = win_id;
        a->cancel_read_fd = g_cancel_pipe[0];
        const char *p = title + 16;
        if (strlen(p) >= sizeof(a->fifo_path)) abort();
        strcpy(a->fifo_path, p);
        pthread_mutex_lock(&g_sync_mu);
        snprintf(g_gc_marker_path, sizeof(g_gc_marker_path), "%s.entered", p);
        unlink(g_gc_marker_path);
        g_arm_gc_marker = true;
        pthread_mutex_unlock(&g_sync_mu);
        if (pthread_create(&g_worker, NULL, fifo_wake_thread, a) != 0) abort();
        g_worker_active = true;
    } else if (strcmp(title, "probe:join") == 0) {
        join_worker();
    }
    return true;
}

void SDL_Quit(void) {
    void (*real_quit)(void) = dlsym(RTLD_NEXT, "SDL_Quit");
    join_worker();
    SDL_SetEventFilter(NULL, NULL);
    if (real_quit) real_quit();
}
EOF

read -r -a sdl_flags <<< "$(timeout 15 pkg-config --cflags --libs sdl3)"
timeout 30 cc -shared -fPIC -Wall -Wextra -o "$scratch/wait_event_probe.so" \
    "$scratch/wait_event_probe.c" -ldl -lpthread "${sdl_flags[@]}"

# 1. HL bytecode run
mkfifo "$scratch/hl.fifo"
timeout 30 haxe -cp libs/sdl -cp other/tests -main SdlWaitEventTimeout -hl "$scratch/test.hl"
timeout -k 5 20 env LD_PRELOAD="$scratch/wait_event_probe.so" ./hl "$scratch/test.hl" "$scratch/hl.fifo"

# 2. HL/C build and run (requires a Haxe compiler matching this HashLink ABI, e.g. Haxe 5)
mkdir -p "$scratch/hlc"
mkfifo "$scratch/hlc.fifo"
timeout 30 haxe -cp libs/sdl -cp other/tests -main SdlWaitEventTimeout -hl "$scratch/hlc/main.c"
timeout 60 cc -O2 -std=c11 -I "$scratch/hlc" -I "$root/src" "$scratch/hlc/main.c" \
    "$root/sdl.hdll" "$root/ui.hdll" -L"$root" -Wl,-rpath,"$root" -lhl "${sdl_flags[@]}" -lm -lpthread \
    -o "$scratch/hlc_test"
timeout -k 5 20 env LD_PRELOAD="$scratch/wait_event_probe.so" "$scratch/hlc_test" "$scratch/hlc.fifo"
