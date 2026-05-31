/**
 * JNI native for embedding VTE into SWT.
 * Context menu: GtkGesture on terminal+scroll, GDK filter fallback.
 * Menu positioned at click coordinates via gtk_menu_popup_at_rect.
 */
#include <jni.h>
#include <vte/vte.h>
#include <gtk/gtk.h>
#include <stdlib.h>
#include <string.h>
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"

typedef struct { VteTerminal *t; GtkWidget *s; GtkWidget *top; } VteInstance;
static void theme(VteTerminal *);
static void exited(VteTerminal *, int, gpointer);
static gboolean focus(gpointer);
static gboolean filt(gpointer);
static void gest(GtkGestureMultiPress *, gint, gdouble, gdouble, gpointer);
static GdkFilterReturn gdkf(GdkXEvent *, GdkEvent *, gpointer);
static void freei(VteInstance *);

static VteInstance *vte_new(void) {
    VteInstance *i = calloc(1,sizeof(VteInstance)); if(!i)return NULL;
    i->s=gtk_scrolled_window_new(NULL,NULL);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(i->s),GTK_POLICY_AUTOMATIC,GTK_POLICY_AUTOMATIC);
    gtk_widget_show(i->s);
    i->t=VTE_TERMINAL(vte_terminal_new());theme(i->t);
    gtk_widget_show(GTK_WIDGET(i->t));
    gtk_container_add(GTK_CONTAINER(i->s),GTK_WIDGET(i->t));

    GtkGesture *g1=gtk_gesture_multi_press_new(GTK_WIDGET(i->t));
    gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(g1),3);
    g_signal_connect(g1,"pressed",G_CALLBACK(gest),i);
    GtkGesture *g2=gtk_gesture_multi_press_new(i->s);
    gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(g2),3);
    g_signal_connect(g2,"pressed",G_CALLBACK(gest),i);

    g_signal_connect(i->t,"child-exited",G_CALLBACK(exited),NULL);
    return i;
}

/* ─── context menu ─── */
static void ccp(GtkMenuItem *i,gpointer d){(void)i;vte_terminal_copy_clipboard_format(VTE_TERMINAL(d),VTE_FORMAT_TEXT);}
static void pst(GtkMenuItem *i,gpointer d){(void)i;vte_terminal_paste_clipboard(VTE_TERMINAL(d));}

static void show_menu(VteTerminal *term,gdouble cx,gdouble cy){
    GtkWidget *m=gtk_menu_new();
    GtkWidget *ci=gtk_menu_item_new_with_label("Copy");
    g_signal_connect(ci,"activate",G_CALLBACK(ccp),term);
    if(!vte_terminal_get_has_selection(term))gtk_widget_set_sensitive(ci,FALSE);
    gtk_widget_show(ci);gtk_container_add(GTK_CONTAINER(m),ci);
    GtkWidget *pi=gtk_menu_item_new_with_label("Paste");
    g_signal_connect(pi,"activate",G_CALLBACK(pst),term);
    GtkClipboard *cb=gtk_clipboard_get(GDK_SELECTION_CLIPBOARD);
    if(!gtk_clipboard_wait_is_text_available(cb))gtk_widget_set_sensitive(pi,FALSE);
    gtk_widget_show(pi);gtk_container_add(GTK_CONTAINER(m),pi);
    GdkRectangle r={(int)cx,(int)cy,1,1};
    gtk_menu_popup_at_rect(GTK_MENU(m),gtk_widget_get_window(GTK_WIDGET(term)),&r,
                           GDK_GRAVITY_NORTH_WEST,GDK_GRAVITY_NORTH_WEST,NULL);
}

static void gest(GtkGestureMultiPress *g,gint n,gdouble x,gdouble y,gpointer d){
    (void)g;(void)n;
    show_menu(VTE_TERMINAL(((VteInstance*)d)->t),x,y);
}

static GdkFilterReturn gdkf(GdkXEvent *xe,GdkEvent *ev,gpointer d){
    (void)xe;
    if(!ev||ev->type!=GDK_BUTTON_PRESS)return GDK_FILTER_CONTINUE;
    GdkEventButton*b=(GdkEventButton*)ev;
    if(b->button!=3)return GDK_FILTER_CONTINUE;
    VteInstance*inst=(VteInstance*)d;
    GtkWidget*tgt=NULL;
    gdk_window_get_user_data(ev->any.window,(gpointer*)&tgt);
    if(!tgt)return GDK_FILTER_CONTINUE;
    if(tgt!=GTK_WIDGET(inst->t)&&!gtk_widget_is_ancestor(tgt,GTK_WIDGET(inst->t)))
        return GDK_FILTER_CONTINUE;
    show_menu(inst->t,b->x,b->y);
    return GDK_FILTER_CONTINUE;
}

static gboolean filt(gpointer d){
    VteInstance*i=(VteInstance*)d;
    if(i->top && gtk_widget_get_mapped(i->top)){
        GdkWindow *w=gtk_widget_get_window(i->top);
        if(w)gdk_window_add_filter(w,gdkf,i);
    }
    GdkWindow *r=gdk_screen_get_root_window(gdk_screen_get_default());
    if(r)gdk_window_add_filter(r,gdkf,i);
    return G_SOURCE_REMOVE;
}

/* ─── lifecycle ─── */
static void exited(VteTerminal*t,int s,gpointer d){(void)s;(void)d;
    GtkWidget*top=gtk_widget_get_toplevel(GTK_WIDGET(t));
    if(top && gtk_widget_is_toplevel(top))gtk_window_close(GTK_WINDOW(top));}
static gboolean focus(gpointer d){
    GtkWidget*t=GTK_WIDGET(d);
    if(t && gtk_widget_get_mapped(t)){gtk_widget_grab_focus(t);return G_SOURCE_REMOVE;}
    return G_SOURCE_CONTINUE;}
static void freei(VteInstance*i){if(!i)return;if(i->s&&GTK_IS_WIDGET(i->s))gtk_widget_destroy(i->s);free(i);}

/* ─── theme ─── */
static void theme(VteTerminal*t){
    GdkRGBA f,b,c,h,bo;GdkRGBA p[16];
    gdk_rgba_parse(&f,"#1E1E1E");gdk_rgba_parse(&b,"#FFFFFF");
    gdk_rgba_parse(&c,"#333333");gdk_rgba_parse(&h,"#BBDDFF");gdk_rgba_parse(&bo,"#000000");
    gdk_rgba_parse(&p[0],"#1E1E1E");gdk_rgba_parse(&p[1],"#C41A16");
    gdk_rgba_parse(&p[2],"#1E7C1E");gdk_rgba_parse(&p[3],"#917D00");
    gdk_rgba_parse(&p[4],"#1A56DB");gdk_rgba_parse(&p[5],"#A020F0");
    gdk_rgba_parse(&p[6],"#008080");gdk_rgba_parse(&p[7],"#E0E0E0");
    gdk_rgba_parse(&p[8],"#666666");gdk_rgba_parse(&p[9],"#FF3333");
    gdk_rgba_parse(&p[10],"#33CC33");gdk_rgba_parse(&p[11],"#CCBB00");
    gdk_rgba_parse(&p[12],"#6699FF");gdk_rgba_parse(&p[13],"#CC66FF");
    gdk_rgba_parse(&p[14],"#33CCCC");gdk_rgba_parse(&p[15],"#FFFFFF");
    vte_terminal_set_colors(t,&f,&b,p,16);
    vte_terminal_set_color_bold(t,&bo);vte_terminal_set_color_cursor(t,&c);
    vte_terminal_set_color_highlight(t,&h);
    vte_terminal_set_color_cursor_foreground(t,&b);
    vte_terminal_set_color_highlight_foreground(t,&f);
}

/* ─── JNI ─── */
JNIEXPORT jlong JNICALL Java_com_example_vte_VteTerminal_create(JNIEnv*e,jclass c,jlong p){
    (void)e;(void)c;
    GtkWidget*parent=GTK_WIDGET(p);
    if(!parent||!GTK_IS_WIDGET(parent))return 0;
    VteInstance*i=vte_new();if(!i)return 0;
    gtk_container_add(GTK_CONTAINER(parent),i->s);
    gtk_widget_show_all(i->s);
    i->top=gtk_widget_get_toplevel(parent);
    if(!i->top||!gtk_widget_is_toplevel(i->top))i->top=NULL;
    g_idle_add(filt,i);g_idle_add(focus,i->t);
    return(jlong)(intptr_t)i;
}
JNIEXPORT void JNICALL Java_com_example_vte_VteTerminal_spawn(JNIEnv*e,jclass c,jlong h){
    (void)e;(void)c;VteInstance*i=(VteInstance*)(intptr_t)h;if(!i)return;
    const char*sh=getenv("SHELL");if(!sh||!*sh)sh="/bin/bash";
    const char*av[]={sh,NULL};GError*err=NULL;
    vte_terminal_spawn_sync(i->t,VTE_PTY_DEFAULT,NULL,(char**)av,NULL,G_SPAWN_SEARCH_PATH,NULL,NULL,NULL,NULL,&err);
    if(err){g_warning("spawn: %s",err->message);g_error_free(err);}
}
JNIEXPORT void JNICALL Java_com_example_vte_VteTerminal_resize(JNIEnv*e,jclass c,jlong h,jint w,jint hh){(void)e;(void)c;VteInstance*i=(VteInstance*)(intptr_t)h;if(!i)return;gtk_widget_set_size_request(i->s,w,hh);}
JNIEXPORT void JNICALL Java_com_example_vte_VteTerminal_feed(JNIEnv*e,jclass c,jlong h,jstring d){
    VteInstance*i=(VteInstance*)(intptr_t)h;if(!i||!d)return;
    const char*u=(*e)->GetStringUTFChars(e,d,NULL);if(!u)return;
    vte_terminal_feed_child(i->t,u,-1);(*e)->ReleaseStringUTFChars(e,d,u);
}
JNIEXPORT void JNICALL Java_com_example_vte_VteTerminal_destroy(JNIEnv*e,jclass c,jlong h){(void)e;(void)c;freei((VteInstance*)(intptr_t)h);}
JNIEXPORT void JNICALL Java_com_example_vte_VteTerminal_copy(JNIEnv*e,jclass c,jlong h){(void)e;(void)c;VteInstance*i=(VteInstance*)(intptr_t)h;if(!i)return;vte_terminal_copy_clipboard_format(i->t,VTE_FORMAT_TEXT);}
JNIEXPORT void JNICALL Java_com_example_vte_VteTerminal_paste(JNIEnv*e,jclass c,jlong h){(void)e;(void)c;VteInstance*i=(VteInstance*)(intptr_t)h;if(!i)return;vte_terminal_paste_clipboard(i->t);}
#pragma GCC diagnostic pop
