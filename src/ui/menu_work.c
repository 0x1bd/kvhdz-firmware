#include "ui/menu_screen.h"

#include <math.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdlib.h>

#include "ui/menu_draw.h"
#include "ui/menu_spring.h"

static menu_work_t work;
static menu_result_t result;
static atomic_bool working;
static bool asking;
static spring_t s_done;

static void leave(void) {
    if (work.closed)
        work.closed();
    else
        menu_open_screen(NULL);
}

static void *run(void *arg) {
    result = work.run();
    working = false;
    return NULL;
}

static void start(void) {
    pthread_t thread;
    asking = false;
    working = true;
    if (pthread_create(&thread, NULL, run, NULL)) {
        result = (menu_result_t){"Failed", "Please try again"};
        working = false;
        return;
    }
    pthread_detach(thread);
}

static bool frame(float dt, bool repaint) {
    static int last_percent = -1;
    static bool last_working = false, last_asking = false;
    const bool on = working;
    const int percent = on && work.progress ? work.progress() : 0;

    if (!on && !asking && !result.title) {
        leave();
        return true;
    }
    spring_to(&s_done, percent, 60, 16);
    const bool go = spring_step(&s_done, .1f, dt);
    if (!go && !repaint && percent == last_percent && on == last_working && asking == last_asking)
        return false;
    last_percent = percent, last_working = on, last_asking = asking;

    const char *title = asking ? work.ask : on ? work.title : result.title;
    const char *line = asking ? work.ask_line : on ? work.line : result.line;
    draw_slot(0);
    draw_logo();
    draw_slab(36, 334);
    draw_text(80, 412, draw_text_fit(title, 92, 1120), DRAW_WHITE, false, 1, "%s", title);
    draw_text(80, 510, draw_text_fit(line, 52, 1120), DRAW_LIGHT, false, 1, "%s", line);
    if (on && work.progress) {
        for (int i = 0; i <= 50; i++) {
            const bool past = i * 2 <= s_done.p;
            draw_bar(84 + i * 18.4f, 630 - (past ? 44 : 20), 630, 8, past ? DRAW_WHITE : DRAW_TICK);
        }
        draw_text(1240, 630, 72, DRAW_WHITE, true, 1, "%d%%", (int)lroundf(s_done.p));
    }
    draw_commit(repaint, 0, DRAW_HEIGHT);
    return go;
}

static void key(menu_key_t key) {
    if (asking) {
        if (key == MENU_KEY_PRESS)
            start();
        else if (key == MENU_KEY_BACK || key == MENU_KEY_HOLD)
            leave();
    } else if (working) {
        if (work.cancel && key != MENU_KEY_NEXT && key != MENU_KEY_PREV)
            work.cancel();
    } else if (!result.stay) {
        leave();
    }
}

static const menu_screen_t work_screen = {frame, key};

void menu_work(const menu_work_t *w) {
    if (working)
        return;
    work = *w;
    asking = work.ask;
    spring_snap(&s_done, 0);
    if (!asking)
        start();
    menu_open_screen(&work_screen);
}

bool menu_is_working(void) {
    return working;
}
