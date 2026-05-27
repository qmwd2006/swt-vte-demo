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
    gtk_widget_show(GTK_WIDGET(inst->terminal));

    /* Put terminal inside scrolled window */
    gtk_container_add(GTK_CONTAINER(inst->scroll),
                      GTK_WIDGET(inst->terminal));

    return inst;
}

static void vte_instance_free(VteInstance *inst) {
    if (!inst) return;
    if (inst->scroll && GTK_IS_WIDGET(inst->scroll)) {
        gtk_widget_destroy(inst->scroll);
    }
    /* terminal is a child of scroll, so gtk_widget_destroy(scroll) destroys it */
    free(inst);
}

/* ─────────────────────── JNI implementations ─────────────────────── */

/**
 * Java_com_example_VteTerminal_create(JNIEnv*, jclass, jlong parentGtkWidget)
 *
 * Creates a VTE terminal inside a scrolled window and adds it as a child
 * of the given parent GtkWidget (the SWT Composite.handle).
 *
 * Returns the opaque VteInstance pointer cast to jlong.
 */
JNIEXPORT jlong JNICALL
Java_com_example_VteTerminal_create(JNIEnv *env, jclass clazz,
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

    return (jlong)(intptr_t)inst;
}

/**
 * Java_com_example_VteTerminal_spawn(JNIEnv*, jclass, jlong handle)
 *
 * Spawns the user's default shell inside the terminal.
 */
JNIEXPORT void JNICALL
Java_com_example_VteTerminal_spawn(JNIEnv *env, jclass clazz,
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
 * Java_com_example_VteTerminal_resize(JNIEnv*, jclass, jlong handle,
 *                                     jint width, jint height)
 *
 * Sets the size-request on the terminal so it fills the available space.
 */
JNIEXPORT void JNICALL
Java_com_example_VteTerminal_resize(JNIEnv *env, jclass clazz,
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
 * Java_com_example_VteTerminal_feed(JNIEnv*, jclass, jlong handle, jstring data)
 *
 * Feeds UTF-8 text directly into the terminal's PTY.
 */
JNIEXPORT void JNICALL
Java_com_example_VteTerminal_feed(JNIEnv *env, jclass clazz,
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
 * Java_com_example_VteTerminal_destroy(JNIEnv*, jclass, jlong handle)
 *
 * Tears down the terminal and releases all resources.
 */
JNIEXPORT void JNICALL
Java_com_example_VteTerminal_destroy(JNIEnv *env, jclass clazz,
                                     jlong handle)
{
    (void)env; (void)clazz;
    vte_instance_free((VteInstance *)(intptr_t)handle);
}

#pragma GCC diagnostic pop
