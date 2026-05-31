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
 */

#include <jni.h>
#include <vte/vte.h>
#include <gtk/gtk.h>
#include <stdlib.h>
#include <string.h>

/* Suppress deprecation warnings for vte_terminal_spawn_sync etc. */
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
static gboolean on_button_press(GtkWidget *widget, GdkEventButton *event, gpointer user_data);

/* ─────────────────────── helpers ─────────────────────── */

static VteInstance *vte_instance_new(void) {
    VteInstance *inst = calloc(1, sizeof(VteInstance));
    if (!inst) return NULL;

    /* Create scrolled window */
    inst->scroll = gtk_scrolled_window_new(NULL, NULL);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(inst->scroll),
                                   GTK_POLICY_AUTOMATIC,
                                   GTK_POLICY_AUTOMATIC);
    gtk_widget_show(inst->scroll);

    /* Create VTE terminal */
    inst->terminal = VTE_TERMINAL(vte_terminal_new());
    /* Apply light colour scheme */
    vte_apply_light_theme(inst->terminal);
    gtk_widget_show(GTK_WIDGET(inst->terminal));

    /* Put terminal inside scrolled window */
    gtk_container_add(GTK_CONTAINER(inst->scroll),
                      GTK_WIDGET(inst->terminal));
    /* Ensure the terminal widget captures button press events */
    gtk_widget_add_events(GTK_WIDGET(inst->terminal), GDK_BUTTON_PRESS_MASK);
    gtk_widget_add_events(inst->scroll, GDK_BUTTON_PRESS_MASK);
    /* Connect right-click for context menu (primary: on terminal) */
    g_signal_connect(inst->terminal, "button-press-event",
                     G_CALLBACK(on_button_press), inst);
    /* Fallback: also catch on the scroll window container */
    g_signal_connect(inst->scroll, "button-press-event",
                     G_CALLBACK(on_button_press), inst);
    /* Connect child-exited signal so exit closes the SWT window */
    g_signal_connect(inst->terminal, "child-exited",
                     G_CALLBACK(on_child_exited), NULL);

    return inst;
}

/* --- child-exited callback: close the host window when the shell exits --- */
static void on_child_exited(VteTerminal *terminal, int status, gpointer user_data) {
    (void)status;
    (void)user_data;
    GtkWidget *toplevel = gtk_widget_get_toplevel(GTK_WIDGET(terminal));
    if (toplevel && gtk_widget_is_toplevel(toplevel)) {
        gtk_window_close(GTK_WINDOW(toplevel));
    }
}
/* --- idle callback: grab focus once the window is mapped --- */
static gboolean on_idle_grab_focus(gpointer user_data) {
    GtkWidget *terminal = GTK_WIDGET(user_data);
    if (terminal && gtk_widget_get_mapped(terminal)) {
        gtk_widget_grab_focus(terminal);
        return G_SOURCE_REMOVE;
    }
    return G_SOURCE_CONTINUE;
}


/* ─────────────────────── context menu ─────────────────────── */

static void on_copy_clicked(GtkMenuItem *item, gpointer user_data) {
    (void)item;
    VteTerminal *terminal = VTE_TERMINAL(user_data);
    vte_terminal_copy_clipboard_format(terminal, VTE_FORMAT_TEXT);
}

static void on_paste_clicked(GtkMenuItem *item, gpointer user_data) {
    (void)item;
    VteTerminal *terminal = VTE_TERMINAL(user_data);
    vte_terminal_paste_clipboard(terminal);
}

static gboolean on_button_press(GtkWidget *widget, GdkEventButton *event,
                                gpointer user_data) {
    if (event->type != GDK_BUTTON_PRESS || event->button != 3)
        return GDK_EVENT_PROPAGATE;

    VteInstance *inst = (VteInstance *)user_data;
    GtkWidget *menu = gtk_menu_new();

    GtkWidget *copy_item = gtk_menu_item_new_with_label("Copy");
    g_signal_connect(copy_item, "activate",
                     G_CALLBACK(on_copy_clicked), inst->terminal);
    /* Disable Copy if nothing selected */
    if (!vte_terminal_get_has_selection(inst->terminal))
        gtk_widget_set_sensitive(copy_item, FALSE);
    gtk_widget_show(copy_item);
    gtk_container_add(GTK_CONTAINER(menu), copy_item);

    GtkWidget *paste_item = gtk_menu_item_new_with_label("Paste");
    g_signal_connect(paste_item, "activate",
                     G_CALLBACK(on_paste_clicked), inst->terminal);
    /* Disable Paste if clipboard has no text */
    GtkClipboard *clipboard = gtk_clipboard_get(GDK_SELECTION_CLIPBOARD);
    if (!gtk_clipboard_wait_is_text_available(clipboard))
        gtk_widget_set_sensitive(paste_item, FALSE);
    gtk_widget_show(paste_item);
    gtk_container_add(GTK_CONTAINER(menu), paste_item);

    gtk_menu_popup_at_pointer(GTK_MENU(menu), (GdkEvent *)event);
    return GDK_EVENT_STOP;
}

static void vte_instance_free(VteInstance *inst) {
    if (!inst) return;
    if (inst->scroll && GTK_IS_WIDGET(inst->scroll)) {
        gtk_widget_destroy(inst->scroll);
    }
    /* terminal is a child of scroll, so gtk_widget_destroy(scroll) destroys it */
    free(inst);
}

/* ─────────────────────── light theme ─────────────────────── */

/* Apply a light colour scheme to the terminal. */
static void vte_apply_light_theme(VteTerminal *terminal) {
    GdkRGBA fg, bg, cursor, highlight, bold;
    GdkRGBA palette[16];

    /* Foreground (near-black for readability) */
    gdk_rgba_parse(&fg, "#1E1E1E");
    /* Background (white) */
    gdk_rgba_parse(&bg, "#FFFFFF");
    /* Cursor */
    gdk_rgba_parse(&cursor, "#333333");
    /* Selection highlight */
    gdk_rgba_parse(&highlight, "#BBDDFF");
    /* Bold foreground */
    gdk_rgba_parse(&bold, "#000000");

    /* Light-friendly 16-colour ANSI palette */
    /* Black         Red           Green         Yellow */
    gdk_rgba_parse(&palette[0],  "#1E1E1E");
    gdk_rgba_parse(&palette[1],  "#C41A16");
    gdk_rgba_parse(&palette[2],  "#1E7C1E");
    gdk_rgba_parse(&palette[3],  "#917D00");
    /* Blue          Magenta       Cyan          White (normal) */
    gdk_rgba_parse(&palette[4],  "#1A56DB");
    gdk_rgba_parse(&palette[5],  "#A020F0");
    gdk_rgba_parse(&palette[6],  "#008080");
    gdk_rgba_parse(&palette[7],  "#E0E0E0");
    /* Bright variants */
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

/**
 * Java_com_example_vte_VteTerminal_create(JNIEnv*, jclass, jlong parentGtkWidget)
 *
 * Creates a VTE terminal inside a scrolled window and adds it as a child
 * of the given parent GtkWidget (the SWT Composite.handle).
 *
 * Returns the opaque VteInstance pointer cast to jlong.
 */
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

    /* Add scrolled window as a child of the SWT composite */
    gtk_container_add(GTK_CONTAINER(parent), inst->scroll);
    gtk_widget_show_all(inst->scroll);
    /* Defer focus grab to idle so the window is mapped first */
    g_idle_add(on_idle_grab_focus, inst->terminal);

    return (jlong)(intptr_t)inst;
}

/**
 * Java_com_example_vte_VteTerminal_spawn(JNIEnv*, jclass, jlong handle)
 *
 * Spawns the user's default shell inside the terminal.
 */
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
        inst->terminal,
        VTE_PTY_DEFAULT,
        NULL,       /* working directory – use cwd */
        (char **)argv,
        NULL,       /* inherit environment */
        G_SPAWN_SEARCH_PATH,
        NULL, NULL, /* child setup */
        NULL,       /* child_pid – don't care */
        NULL,       /* cancellable */
        &error
    );

    if (error) {
        g_warning("vte_terminal_spawn_sync failed: %s", error->message);
        g_error_free(error);
    }
}

/**
 * Java_com_example_vte_VteTerminal_resize(JNIEnv*, jclass, jlong handle,
 *                                     jint width, jint height)
 *
 * Sets the size-request on the terminal so it fills the available space.
 */
JNIEXPORT void JNICALL
Java_com_example_vte_VteTerminal_resize(JNIEnv *env, jclass clazz,
                                    jlong handle, jint width, jint height)
{
    (void)env; (void)clazz;

    VteInstance *inst = (VteInstance *)(intptr_t)handle;
    if (!inst) return;

    /* Just set size request on the scrolled window.
     * GTK's layout mechanism will propagate to the VTE child. */
    gtk_widget_set_size_request(inst->scroll, width, height);
}

/**
 * Java_com_example_vte_VteTerminal_feed(JNIEnv*, jclass, jlong handle, jstring data)
 *
 * Feeds UTF-8 text directly into the terminal's PTY.
 */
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

/**
 * Java_com_example_vte_VteTerminal_destroy(JNIEnv*, jclass, jlong handle)
 *
 * Tears down the terminal and releases all resources.
 */
JNIEXPORT void JNICALL
Java_com_example_vte_VteTerminal_destroy(JNIEnv *env, jclass clazz,
                                     jlong handle)
{
    (void)env; (void)clazz;
    vte_instance_free((VteInstance *)(intptr_t)handle);
}

/* --- copy / paste (programmatic, called from Java or menu) --- */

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
