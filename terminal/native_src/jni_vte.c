/**
 * JNI native implementation for embedding a VTE terminal into an SWT application.
 *
 * Right-click context menu uses three redundant mechanisms to survive
 * Eclipse SWT's event interception:
 *   1) g_signal_connect("button-press-event") on the terminal widget
 *   2) g_signal_connect("button-press-event") on the scroll window
 *   3) gdk_window_add_filter() on the toplevel GdkWindow (catches all
 *      GDK events on the window tree regardless of GTK signal chain)
 */

#include <jni.h>
#include <vte/vte.h>
#include <gtk/gtk.h>
#include <stdlib.h>
#include <string.h>

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"

/* ─────────────────────── Opaque instance ─────────────────────── */

typedef struct {
    VteTerminal *terminal;
    GtkWidget   *scroll;
    GtkWidget   *toplevel;
} VteInstance;

/* forward declarations */
static void vte_apply_light_theme(VteTerminal *);
static void on_child_exited(VteTerminal *, int, gpointer);
static gboolean on_idle_grab_focus(gpointer);
static gboolean on_idle_gdk_filter(gpointer);
static gboolean on_button_press(GtkWidget *, GdkEventButton *, gpointer);
static GdkFilterReturn on_gdk_filter(GdkXEvent *, GdkEvent *, gpointer);
static void vte_instance_free(VteInstance *);

/* ─────────────────────── helpers ─────────────────────── */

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

    gtk_widget_add_events(GTK_WIDGET(inst->terminal), GDK_BUTTON_PRESS_MASK);
    gtk_widget_add_events(inst->scroll, GDK_BUTTON_PRESS_MASK);

    /* Three layers of right-click detection (redundant for Eclipse compat) */
    g_signal_connect(inst->terminal, "button-press-event",
                     G_CALLBACK(on_button_press), inst);
    g_signal_connect(inst->scroll, "button-press-event",
                     G_CALLBACK(on_button_press), inst);

    g_signal_connect(inst->terminal, "child-exited",
                     G_CALLBACK(on_child_exited), NULL);

    return inst;
}

/* ─────────────────────── context menu ─────────────────────── */

static void on_copy_clicked(GtkMenuItem *item, gpointer user_data) {
    (void)item;
    vte_terminal_copy_clipboard_format(VTE_TERMINAL(user_data), VTE_FORMAT_TEXT);
}

static void on_paste_clicked(GtkMenuItem *item, gpointer user_data) {
    (void)item;
    vte_terminal_paste_clipboard(VTE_TERMINAL(user_data));
}

static void show_context_menu(VteTerminal *terminal, GdkEvent *event) {
    GtkWidget *menu = gtk_menu_new();

    GtkWidget *copy_item = gtk_menu_item_new_with_label("Copy");
    g_signal_connect(copy_item, "activate", G_CALLBACK(on_copy_clicked), terminal);
    if (!vte_terminal_get_has_selection(terminal))
        gtk_widget_set_sensitive(copy_item, FALSE);
    gtk_widget_show(copy_item);
    gtk_container_add(GTK_CONTAINER(menu), copy_item);

    GtkWidget *paste_item = gtk_menu_item_new_with_label("Paste");
    g_signal_connect(paste_item, "activate", G_CALLBACK(on_paste_clicked), terminal);
    GtkClipboard *cb = gtk_clipboard_get(GDK_SELECTION_CLIPBOARD);
    if (!gtk_clipboard_wait_is_text_available(cb))
        gtk_widget_set_sensitive(paste_item, FALSE);
    gtk_widget_show(paste_item);
    gtk_container_add(GTK_CONTAINER(menu), paste_item);

    gtk_menu_popup_at_pointer(GTK_MENU(menu), event);
}

/* GTK signal handler — works in standalone launcher */
static gboolean on_button_press(GtkWidget *widget, GdkEventButton *event,
                                gpointer user_data) {
    (void)widget;
    if (event->button != 3) return GDK_EVENT_PROPAGATE;
    show_context_menu(VTE_TERMINAL(((VteInstance *)user_data)->terminal),
                      (GdkEvent *)event);
    return GDK_EVENT_STOP;
}

/* GDK filter on toplevel window — catches events SWT/GTK might swallow */
static GdkFilterReturn on_gdk_filter(GdkXEvent *xevent, GdkEvent *event,
                                     gpointer user_data) {
    (void)xevent;
    if (!event || event->type != GDK_BUTTON_PRESS)
        return GDK_FILTER_CONTINUE;
    GdkEventButton *btn = (GdkEventButton *)event;
    if (btn->button != 3) return GDK_FILTER_CONTINUE;

    VteInstance *inst = (VteInstance *)user_data;
    GtkWidget *target = NULL;
    gdk_window_get_user_data(event->any.window, (gpointer *)&target);
    if (!target) return GDK_FILTER_CONTINUE;
    if (target != GTK_WIDGET(inst->terminal) &&
        !gtk_widget_is_ancestor(target, GTK_WIDGET(inst->terminal)))
        return GDK_FILTER_CONTINUE;

    show_context_menu(inst->terminal, event);
    return GDK_FILTER_CONTINUE;
}

/* Install GDK filter after toplevel is mapped */
static gboolean on_idle_gdk_filter(gpointer user_data) {
    VteInstance *inst = (VteInstance *)user_data;
    if (!inst->toplevel || !gtk_widget_get_mapped(inst->toplevel))
        return G_SOURCE_CONTINUE;
    GdkWindow *win = gtk_widget_get_window(inst->toplevel);
    if (!win) return G_SOURCE_CONTINUE;
    gdk_window_add_filter(win, on_gdk_filter, inst);
    return G_SOURCE_REMOVE;
}

/* ─────────────────────── lifecycle callbacks ─────────────────────── */

static void on_child_exited(VteTerminal *terminal, int status, gpointer user_data) {
    (void)status; (void)user_data;
    GtkWidget *top = gtk_widget_get_toplevel(GTK_WIDGET(terminal));
    if (top && gtk_widget_is_toplevel(top))
        gtk_window_close(GTK_WINDOW(top));
}

static gboolean on_idle_grab_focus(gpointer user_data) {
    GtkWidget *terminal = GTK_WIDGET(user_data);
    if (terminal && gtk_widget_get_mapped(terminal)) {
        gtk_widget_grab_focus(terminal);
        return G_SOURCE_REMOVE;
    }
    return G_SOURCE_CONTINUE;
}

static void vte_instance_free(VteInstance *inst) {
    if (!inst) return;
    if (inst->scroll && GTK_IS_WIDGET(inst->scroll))
        gtk_widget_destroy(inst->scroll);
    free(inst);
}

/* ─────────────────────── light theme ─────────────────────── */

static void vte_apply_light_theme(VteTerminal *terminal) {
    GdkRGBA fg, bg, cursor, hl, bold;
    GdkRGBA p[16];

    gdk_rgba_parse(&fg, "#1E1E1E"); gdk_rgba_parse(&bg, "#FFFFFF");
    gdk_rgba_parse(&cursor, "#333333"); gdk_rgba_parse(&hl, "#BBDDFF");
    gdk_rgba_parse(&bold, "#000000");

    gdk_rgba_parse(&p[0], "#1E1E1E"); gdk_rgba_parse(&p[1], "#C41A16");
    gdk_rgba_parse(&p[2], "#1E7C1E"); gdk_rgba_parse(&p[3], "#917D00");
    gdk_rgba_parse(&p[4], "#1A56DB"); gdk_rgba_parse(&p[5], "#A020F0");
    gdk_rgba_parse(&p[6], "#008080"); gdk_rgba_parse(&p[7], "#E0E0E0");
    gdk_rgba_parse(&p[8], "#666666"); gdk_rgba_parse(&p[9], "#FF3333");
    gdk_rgba_parse(&p[10], "#33CC33"); gdk_rgba_parse(&p[11], "#CCBB00");
    gdk_rgba_parse(&p[12], "#6699FF"); gdk_rgba_parse(&p[13], "#CC66FF");
    gdk_rgba_parse(&p[14], "#33CCCC"); gdk_rgba_parse(&p[15], "#FFFFFF");

    vte_terminal_set_colors(terminal, &fg, &bg, p, 16);
    vte_terminal_set_color_bold(terminal, &bold);
    vte_terminal_set_color_cursor(terminal, &cursor);
    vte_terminal_set_color_highlight(terminal, &hl);
    vte_terminal_set_color_cursor_foreground(terminal, &bg);
    vte_terminal_set_color_highlight_foreground(terminal, &fg);
}

/* ─────────────────────── JNI implementations ─────────────────────── */

JNIEXPORT jlong JNICALL
Java_com_example_vte_VteTerminal_create(JNIEnv *env, jclass clazz,
                                        jlong parentGtkWidget)
{
    (void)env; (void)clazz;
    GtkWidget *parent = GTK_WIDGET(parentGtkWidget);
    if (!parent || !GTK_IS_WIDGET(parent)) return 0;

    VteInstance *inst = vte_instance_new();
    if (!inst) return 0;

    gtk_container_add(GTK_CONTAINER(parent), inst->scroll);
    gtk_widget_show_all(inst->scroll);

    inst->toplevel = gtk_widget_get_toplevel(parent);
    if (!inst->toplevel || !gtk_widget_is_toplevel(inst->toplevel))
        inst->toplevel = NULL;

    g_idle_add(on_idle_gdk_filter, inst);
    g_idle_add(on_idle_grab_focus, inst->terminal);

    return (jlong)(intptr_t)inst;
}

JNIEXPORT void JNICALL
Java_com_example_vte_VteTerminal_spawn(JNIEnv *env, jclass clazz, jlong handle)
{
    (void)env; (void)clazz;
    VteInstance *inst = (VteInstance *)(intptr_t)handle;
    if (!inst) return;
    const char *sh = g_getenv("SHELL");
    if (!sh || !*sh) sh = "/bin/bash";
    const char *av[] = { sh, NULL };
    GError *err = NULL;
    vte_terminal_spawn_sync(inst->terminal, VTE_PTY_DEFAULT, NULL,
                            (char **)av, NULL, G_SPAWN_SEARCH_PATH,
                            NULL, NULL, NULL, NULL, &err);
    if (err) { g_warning("spawn: %s", err->message); g_error_free(err); }
}

JNIEXPORT void JNICALL
Java_com_example_vte_VteTerminal_resize(JNIEnv *env, jclass clazz,
                                        jlong handle, jint w, jint h)
{
    (void)env; (void)clazz;
    VteInstance *inst = (VteInstance *)(intptr_t)handle;
    if (!inst) return;
    gtk_widget_set_size_request(inst->scroll, w, h);
}

JNIEXPORT void JNICALL
Java_com_example_vte_VteTerminal_feed(JNIEnv *env, jclass clazz,
                                      jlong handle, jstring data)
{
    VteInstance *inst = (VteInstance *)(intptr_t)handle;
    if (!inst || !data) return;
    const char *utf = (*env)->GetStringUTFChars(env, data, NULL);
    if (!utf) return;
    vte_terminal_feed_child(inst->terminal, utf, -1);
    (*env)->ReleaseStringUTFChars(env, data, utf);
}

JNIEXPORT void JNICALL
Java_com_example_vte_VteTerminal_destroy(JNIEnv *env, jclass clazz, jlong handle)
{
    (void)env; (void)clazz;
    vte_instance_free((VteInstance *)(intptr_t)handle);
}

JNIEXPORT void JNICALL
Java_com_example_vte_VteTerminal_copy(JNIEnv *env, jclass clazz, jlong handle)
{
    (void)env; (void)clazz;
    VteInstance *inst = (VteInstance *)(intptr_t)handle;
    if (!inst) return;
    vte_terminal_copy_clipboard_format(inst->terminal, VTE_FORMAT_TEXT);
}

JNIEXPORT void JNICALL
Java_com_example_vte_VteTerminal_paste(JNIEnv *env, jclass clazz, jlong handle)
{
    (void)env; (void)clazz;
    VteInstance *inst = (VteInstance *)(intptr_t)handle;
    if (!inst) return;
    vte_terminal_paste_clipboard(inst->terminal);
}

#pragma GCC diagnostic pop
