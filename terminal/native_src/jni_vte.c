/**
 * JNI native implementation for embedding a VTE terminal into an SWT application.
 *
 * Architecture:
 *   - The JNI functions operate on an opaque VteInstance handle that holds:
 *       • VteTerminal*     — the terminal widget
 *       • GtkWidget*       — the scrolled window wrapping the terminal
 *   - SWT has already initialised GTK+3; we never call gtk_init().
 *   - The parent GtkWidget is received from the SWT Composite.handle field.
 *   - Widget creation, spawning, resizing, and teardown all happen in C.
 *   - Context menu uses a GDK event filter to intercept right-clicks
 *     regardless of SWT's signal handling.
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
    VteTerminal *terminal;   /* the VteTerminal widget */
    GtkWidget   *scroll;     /* GtkScrolledWindow wrapping the terminal */
} VteInstance;

/* Forward declarations */
static void vte_apply_light_theme(VteTerminal *terminal);
static void on_child_exited(VteTerminal *terminal, int status, gpointer user_data);
static gboolean on_idle_grab_focus(gpointer user_data);
static GdkFilterReturn on_gdk_event(GdkXEvent *xevent, GdkEvent *event, gpointer user_data);
static void vte_instance_free(VteInstance *inst);

/* ─────────────────────── helpers ─────────────────────── */

static VteInstance *vte_instance_new(void) {
    VteInstance *inst = calloc(1, sizeof(VteInstance));
    if (!inst) return NULL;

    inst->scroll = gtk_scrolled_window_new(NULL, NULL);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(inst->scroll),
                                   GTK_POLICY_AUTOMATIC,
                                   GTK_POLICY_AUTOMATIC);
    gtk_widget_show(inst->scroll);

    inst->terminal = VTE_TERMINAL(vte_terminal_new());
    vte_apply_light_theme(inst->terminal);
    gtk_widget_show(GTK_WIDGET(inst->terminal));

    gtk_container_add(GTK_CONTAINER(inst->scroll),
                      GTK_WIDGET(inst->terminal));

    g_signal_connect(inst->terminal, "child-exited",
                     G_CALLBACK(on_child_exited), NULL);

    return inst;
}

/* ─────────────────────── context menu ─────────────────────── */

static void show_context_menu(VteTerminal *terminal, GdkEvent *event) {
    GtkWidget *menu = gtk_menu_new();

    GtkWidget *copy_item = gtk_menu_item_new_with_label("Copy");
    g_signal_connect(copy_item, "activate",
                     G_CALLBACK(vte_terminal_copy_clipboard_format), terminal);
    g_object_set_data(G_OBJECT(copy_item), "vte_format",
                      GINT_TO_POINTER(VTE_FORMAT_TEXT));
    if (!vte_terminal_get_has_selection(terminal))
        gtk_widget_set_sensitive(copy_item, FALSE);
    gtk_widget_show(copy_item);
    gtk_container_add(GTK_CONTAINER(menu), copy_item);

    GtkWidget *paste_item = gtk_menu_item_new_with_label("Paste");
    g_signal_connect(paste_item, "activate",
                     G_CALLBACK(vte_terminal_paste_clipboard), terminal);
    GtkClipboard *clipboard = gtk_clipboard_get(GDK_SELECTION_CLIPBOARD);
    if (!gtk_clipboard_wait_is_text_available(clipboard))
        gtk_widget_set_sensitive(paste_item, FALSE);
    gtk_widget_show(paste_item);
    gtk_container_add(GTK_CONTAINER(menu), paste_item);

    gtk_menu_popup_at_pointer(GTK_MENU(menu), event);
}

/* GDK event filter: intercept right-click regardless of SWT handlers */
static GdkFilterReturn on_gdk_event(GdkXEvent *xevent, GdkEvent *event,
                                    gpointer user_data) {
    (void)xevent;
    if (!event || event->type != GDK_BUTTON_PRESS)
        return GDK_FILTER_CONTINUE;

    GdkEventButton *btn = (GdkEventButton *)event;
    if (btn->button != 3)
        return GDK_FILTER_CONTINUE;

    VteInstance *inst = (VteInstance *)user_data;

    /* Verify the event is within our terminal area */
    GtkWidget *target;
    gdk_window_get_user_data(event->any.window, (gpointer *)&target);
    if (!target)
        return GDK_FILTER_CONTINUE;
    if (target != GTK_WIDGET(inst->terminal) &&
        !gtk_widget_is_ancestor(target, GTK_WIDGET(inst->terminal)))
        return GDK_FILTER_CONTINUE;

    show_context_menu(inst->terminal, event);
    return GDK_FILTER_CONTINUE;  /* let event pass through */
}

/* ─────────────────────── lifecycle ─────────────────────── */

static void on_child_exited(VteTerminal *terminal, int status, gpointer user_data) {
    (void)status;
    (void)user_data;
    GtkWidget *toplevel = gtk_widget_get_toplevel(GTK_WIDGET(terminal));
    if (toplevel && gtk_widget_is_toplevel(toplevel))
        gtk_window_close(GTK_WINDOW(toplevel));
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
    GdkRGBA fg, bg, cursor, highlight, bold;
    GdkRGBA palette[16];

    gdk_rgba_parse(&fg, "#1E1E1E");
    gdk_rgba_parse(&bg, "#FFFFFF");
    gdk_rgba_parse(&cursor, "#333333");
    gdk_rgba_parse(&highlight, "#BBDDFF");
    gdk_rgba_parse(&bold, "#000000");

    gdk_rgba_parse(&palette[0],  "#1E1E1E");
    gdk_rgba_parse(&palette[1],  "#C41A16");
    gdk_rgba_parse(&palette[2],  "#1E7C1E");
    gdk_rgba_parse(&palette[3],  "#917D00");
    gdk_rgba_parse(&palette[4],  "#1A56DB");
    gdk_rgba_parse(&palette[5],  "#A020F0");
    gdk_rgba_parse(&palette[6],  "#008080");
    gdk_rgba_parse(&palette[7],  "#E0E0E0");
    gdk_rgba_parse(&palette[8],  "#666666");
    gdk_rgba_parse(&palette[9],  "#FF3333");
    gdk_rgba_parse(&palette[10], "#33CC33");
    gdk_rgba_parse(&palette[11], "#CCBB00");
    gdk_rgba_parse(&palette[12], "#6699FF");
    gdk_rgba_parse(&palette[13], "#CC66FF");
    gdk_rgba_parse(&palette[14], "#33CCCC");
    gdk_rgba_parse(&palette[15], "#FFFFFF");

    vte_terminal_set_colors(terminal, &fg, &bg, palette, 16);
    vte_terminal_set_color_bold(terminal, &bold);
    vte_terminal_set_color_cursor(terminal, &cursor);
    vte_terminal_set_color_highlight(terminal, &highlight);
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
    if (!parent || !GTK_IS_WIDGET(parent))
        return 0;

    VteInstance *inst = vte_instance_new();
    if (!inst) return 0;

    gtk_container_add(GTK_CONTAINER(parent), inst->scroll);
    gtk_widget_show_all(inst->scroll);

    /* Install GDK event filter on the scroll window's GdkWindow to
     * intercept right-click events that SWT might otherwise consume. */
    GdkWindow *gdk_win = gtk_widget_get_window(inst->scroll);
    if (gdk_win)
        gdk_window_add_filter(gdk_win, on_gdk_event, inst);

    g_idle_add(on_idle_grab_focus, inst->terminal);

    return (jlong)(intptr_t)inst;
}

JNIEXPORT void JNICALL
Java_com_example_vte_VteTerminal_spawn(JNIEnv *env, jclass clazz,
                                   jlong handle)
{
    (void)env; (void)clazz;
    VteInstance *inst = (VteInstance *)(intptr_t)handle;
    if (!inst) return;

    const char *shell = g_getenv("SHELL");
    if (!shell || !*shell) shell = "/bin/bash";
    const char *argv[] = { shell, NULL };
    GError *error = NULL;

    vte_terminal_spawn_sync(
        inst->terminal, VTE_PTY_DEFAULT, NULL, (char **)argv, NULL,
        G_SPAWN_SEARCH_PATH, NULL, NULL, NULL, NULL, &error);

    if (error) {
        g_warning("vte_terminal_spawn_sync failed: %s", error->message);
        g_error_free(error);
    }
}

JNIEXPORT void JNICALL
Java_com_example_vte_VteTerminal_resize(JNIEnv *env, jclass clazz,
                                    jlong handle, jint width, jint height)
{
    (void)env; (void)clazz;
    VteInstance *inst = (VteInstance *)(intptr_t)handle;
    if (!inst) return;
    gtk_widget_set_size_request(inst->scroll, width, height);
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
Java_com_example_vte_VteTerminal_destroy(JNIEnv *env, jclass clazz,
                                     jlong handle)
{
    (void)env; (void)clazz;
    vte_instance_free((VteInstance *)(intptr_t)handle);
}

JNIEXPORT void JNICALL
Java_com_example_vte_VteTerminal_copy(JNIEnv *env, jclass clazz,
                                      jlong handle)
{
    (void)env; (void)clazz;
    VteInstance *inst = (VteInstance *)(intptr_t)handle;
    if (!inst) return;
    vte_terminal_copy_clipboard_format(inst->terminal, VTE_FORMAT_TEXT);
}

JNIEXPORT void JNICALL
Java_com_example_vte_VteTerminal_paste(JNIEnv *env, jclass clazz,
                                       jlong handle)
{
    (void)env; (void)clazz;
    VteInstance *inst = (VteInstance *)(intptr_t)handle;
    if (!inst) return;
    vte_terminal_paste_clipboard(inst->terminal);
}

#pragma GCC diagnostic pop
