/**
 * JNI native for embedding VTE into SWT. Context menu uses GtkGesture
 * (multi-press gesture) instead of button-press-event signals, since
 * Eclipse SWT intercepts raw GTK signals on foreign embedded widgets.
 */

#include <jni.h>
#include <vte/vte.h>
#include <gtk/gtk.h>
#include <stdlib.h>
#include <string.h>

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"

typedef struct {
    VteTerminal *terminal;
    GtkWidget   *scroll;
    GtkWidget   *toplevel;
} VteInstance;

static void vte_apply_light_theme(VteTerminal *);
static void on_child_exited(VteTerminal *, int, gpointer);
static gboolean on_idle_grab_focus(gpointer);
static gboolean on_idle_gdk_filter(gpointer);
static void on_gesture_pressed(GtkGestureMultiPress *, gint, gdouble, gdouble, gpointer);
static GdkFilterReturn on_gdk_filter(GdkXEvent *, GdkEvent *, gpointer);
static void vte_instance_free(VteInstance *);

/* ─────────────────────── object model ─────────────────────── */

static VteInstance *vte_instance_new(void) {
    VteInstance *inst = calloc(1, sizeof(VteInstance));
    if (!inst) return NULL;

    inst->scroll = gtk_scrolled_window_new(NULL, NULL);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(inst->scroll),
                                   GTK_POLICY_AUTOMATIC, GTK_POLICY_AUTOMATIC);
    gtk_widget_show(inst->scroll);

    inst->terminal = VTE_TERMINAL(vte_terminal_new());
    vte_apply_light_theme(inst->terminal);
    gtk_widget_show(GTK_WIDGET(inst->terminal));
    gtk_container_add(GTK_CONTAINER(inst->scroll), GTK_WIDGET(inst->terminal));

    /* GtkGesture — works independently of button-press-event signal chain */
    GtkGesture *g = gtk_gesture_multi_press_new(GTK_WIDGET(inst->terminal));
    gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(g), 3);
    g_signal_connect(g, "pressed", G_CALLBACK(on_gesture_pressed), inst);

    /* Also add on scroll window for extra coverage */
    GtkGesture *g2 = gtk_gesture_multi_press_new(inst->scroll);
    gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(g2), 3);
    g_signal_connect(g2, "pressed", G_CALLBACK(on_gesture_pressed), inst);

    g_signal_connect(inst->terminal, "child-exited",
                     G_CALLBACK(on_child_exited), NULL);
    return inst;
}

/* ─────────────────────── context menu ─────────────────────── */

static void on_copy_clicked(GtkMenuItem *i, gpointer d) {
    (void)i; vte_terminal_copy_clipboard_format(VTE_TERMINAL(d), VTE_FORMAT_TEXT);
}
static void on_paste_clicked(GtkMenuItem *i, gpointer d) {
    (void)i; vte_terminal_paste_clipboard(VTE_TERMINAL(d));
}

static void show_menu(VteTerminal *term, GdkEvent *ev) {
    GtkWidget *m = gtk_menu_new();
    GtkWidget *ci = gtk_menu_item_new_with_label("Copy");
    g_signal_connect(ci, "activate", G_CALLBACK(on_copy_clicked), term);
    if (!vte_terminal_get_has_selection(term)) gtk_widget_set_sensitive(ci, FALSE);
    gtk_widget_show(ci); gtk_container_add(GTK_CONTAINER(m), ci);

    GtkWidget *pi = gtk_menu_item_new_with_label("Paste");
    g_signal_connect(pi, "activate", G_CALLBACK(on_paste_clicked), term);
    GtkClipboard *cb = gtk_clipboard_get(GDK_SELECTION_CLIPBOARD);
    if (!gtk_clipboard_wait_is_text_available(cb)) gtk_widget_set_sensitive(pi, FALSE);
    gtk_widget_show(pi); gtk_container_add(GTK_CONTAINER(m), pi);
    gtk_menu_popup_at_pointer(GTK_MENU(m), ev);
}

static void on_gesture_pressed(GtkGestureMultiPress *g, gint n,
                               gdouble x, gdouble y, gpointer d) {
    (void)g; (void)n; (void)x; (void)y;
    show_menu(VTE_TERMINAL(((VteInstance *)d)->terminal), NULL);
}

/* GDK filter on toplevel window (belt-and-suspenders) */
static GdkFilterReturn on_gdk_filter(GdkXEvent *xe, GdkEvent *ev, gpointer d) {
    (void)xe;
    if (!ev || ev->type != GDK_BUTTON_PRESS) return GDK_FILTER_CONTINUE;
    GdkEventButton *b = (GdkEventButton *)ev;
    if (b->button != 3) return GDK_FILTER_CONTINUE;
    VteInstance *inst = (VteInstance *)d;
    GtkWidget *t = NULL;
    gdk_window_get_user_data(ev->any.window, (gpointer *)&t);
    if (!t) return GDK_FILTER_CONTINUE;
    if (t != GTK_WIDGET(inst->terminal) && !gtk_widget_is_ancestor(t, GTK_WIDGET(inst->terminal)))
        return GDK_FILTER_CONTINUE;
    show_menu(inst->terminal, ev);
    return GDK_FILTER_CONTINUE;
}

static gboolean on_idle_gdk_filter(gpointer d) {
    VteInstance *inst = (VteInstance *)d;

    /* Filter on toplevel window */
    if (inst->toplevel && gtk_widget_get_mapped(inst->toplevel)) {
        GdkWindow *w = gtk_widget_get_window(inst->toplevel);
        if (w) gdk_window_add_filter(w, on_gdk_filter, inst);
    }

    /* Also filter on default root window (ultimate catch-all) */
    GdkWindow *root = gdk_screen_get_root_window(gdk_screen_get_default());
    if (root) gdk_window_add_filter(root, on_gdk_filter, inst);

    return G_SOURCE_REMOVE;
}

/* ─────────────────────── lifecycle ─────────────────────── */

static void on_child_exited(VteTerminal *t, int s, gpointer d) {
    (void)s; (void)d;
    GtkWidget *top = gtk_widget_get_toplevel(GTK_WIDGET(t));
    if (top && gtk_widget_is_toplevel(top)) gtk_window_close(GTK_WINDOW(top));
}

static gboolean on_idle_grab_focus(gpointer d) {
    GtkWidget *t = GTK_WIDGET(d);
    if (t && gtk_widget_get_mapped(t)) { gtk_widget_grab_focus(t); return G_SOURCE_REMOVE; }
    return G_SOURCE_CONTINUE;
}

static void vte_instance_free(VteInstance *inst) {
    if (!inst) return;
    if (inst->scroll && GTK_IS_WIDGET(inst->scroll)) gtk_widget_destroy(inst->scroll);
    free(inst);
}

/* ─────────────────────── light theme ─────────────────────── */

static void vte_apply_light_theme(VteTerminal *t) {
    GdkRGBA fg, bg, cur, hl, bold; GdkRGBA p[16];
    gdk_rgba_parse(&fg, "#1E1E1E"); gdk_rgba_parse(&bg, "#FFFFFF");
    gdk_rgba_parse(&cur, "#333333"); gdk_rgba_parse(&hl, "#BBDDFF"); gdk_rgba_parse(&bold, "#000000");
    gdk_rgba_parse(&p[0], "#1E1E1E"); gdk_rgba_parse(&p[1], "#C41A16");
    gdk_rgba_parse(&p[2], "#1E7C1E"); gdk_rgba_parse(&p[3], "#917D00");
    gdk_rgba_parse(&p[4], "#1A56DB"); gdk_rgba_parse(&p[5], "#A020F0");
    gdk_rgba_parse(&p[6], "#008080"); gdk_rgba_parse(&p[7], "#E0E0E0");
    gdk_rgba_parse(&p[8], "#666666"); gdk_rgba_parse(&p[9], "#FF3333");
    gdk_rgba_parse(&p[10], "#33CC33"); gdk_rgba_parse(&p[11], "#CCBB00");
    gdk_rgba_parse(&p[12], "#6699FF"); gdk_rgba_parse(&p[13], "#CC66FF");
    gdk_rgba_parse(&p[14], "#33CCCC"); gdk_rgba_parse(&p[15], "#FFFFFF");
    vte_terminal_set_colors(t, &fg, &bg, p, 16);
    vte_terminal_set_color_bold(t, &bold); vte_terminal_set_color_cursor(t, &cur);
    vte_terminal_set_color_highlight(t, &hl);
    vte_terminal_set_color_cursor_foreground(t, &bg);
    vte_terminal_set_color_highlight_foreground(t, &fg);
}

/* ─────────────────────── JNI ─────────────────────── */

JNIEXPORT jlong JNICALL
Java_com_example_vte_VteTerminal_create(JNIEnv *e, jclass c, jlong p) {
    (void)e; (void)c;
    GtkWidget *parent = GTK_WIDGET(p);
    if (!parent || !GTK_IS_WIDGET(parent)) return 0;
    VteInstance *inst = vte_instance_new();
    if (!inst) return 0;
    gtk_container_add(GTK_CONTAINER(parent), inst->scroll);
    gtk_widget_show_all(inst->scroll);
    inst->toplevel = gtk_widget_get_toplevel(parent);
    if (!inst->toplevel || !gtk_widget_is_toplevel(inst->toplevel)) inst->toplevel = NULL;
    /* Install GDK filter on DEFAULT GROUP (root window) as ultimate fallback */
    g_idle_add(on_idle_gdk_filter, inst);
    g_idle_add(on_idle_grab_focus, inst->terminal);
    return (jlong)(intptr_t)inst;
}

JNIEXPORT void JNICALL Java_com_example_vte_VteTerminal_spawn(JNIEnv *e, jclass c, jlong h) {
    (void)e; (void)c;
    VteInstance *inst = (VteInstance *)(intptr_t)h;
    if (!inst) return;
    const char *sh = g_getenv("SHELL"); if (!sh || !*sh) sh = "/bin/bash";
    const char *av[] = {sh, NULL}; GError *err = NULL;
    vte_terminal_spawn_sync(inst->terminal, VTE_PTY_DEFAULT, NULL, (char**)av, NULL,
                            G_SPAWN_SEARCH_PATH, NULL, NULL, NULL, NULL, &err);
    if (err) { g_warning("spawn: %s", err->message); g_error_free(err); }
}

JNIEXPORT void JNICALL Java_com_example_vte_VteTerminal_resize(JNIEnv *e, jclass c, jlong h, jint w, jint hh) {
    (void)e; (void)c;
    VteInstance *i = (VteInstance*)(intptr_t)h; if (!i) return;
    gtk_widget_set_size_request(i->scroll, w, hh);
}

JNIEXPORT void JNICALL Java_com_example_vte_VteTerminal_feed(JNIEnv *e, jclass c, jlong h, jstring d) {
    VteInstance *i = (VteInstance*)(intptr_t)h; if (!i || !d) return;
    const char *u = (*e)->GetStringUTFChars(e, d, NULL); if (!u) return;
    vte_terminal_feed_child(i->terminal, u, -1);
    (*e)->ReleaseStringUTFChars(e, d, u);
}

JNIEXPORT void JNICALL Java_com_example_vte_VteTerminal_destroy(JNIEnv *e, jclass c, jlong h) {
    (void)e; (void)c; vte_instance_free((VteInstance*)(intptr_t)h);
}

JNIEXPORT void JNICALL Java_com_example_vte_VteTerminal_copy(JNIEnv *e, jclass c, jlong h) {
    (void)e; (void)c; VteInstance *i = (VteInstance*)(intptr_t)h;
    if (!i) return; vte_terminal_copy_clipboard_format(i->terminal, VTE_FORMAT_TEXT);
}

JNIEXPORT void JNICALL Java_com_example_vte_VteTerminal_paste(JNIEnv *e, jclass c, jlong h) {
    (void)e; (void)c; VteInstance *i = (VteInstance*)(intptr_t)h;
    if (!i) return; vte_terminal_paste_clipboard(i->terminal);
}

#pragma GCC diagnostic pop
