#include "pages.h"
#include "markdown.h"

static GtkWindow *window;
static GtkListBox *topics;
static GtkSearchEntry *search;
static GtkBox *page;
static GtkScrolledWindow *reader;
static GtkWidget *back;
static inf_book *book;
static Markdown *markdown;
static gboolean pdf;
static char *filename_open;
static GtkWidget *controls, *prev_page, *next_page, *smaller, *larger;
static GtkLabel *position;
static GtkToggleButton *dark;
static GtkPicture *picture;
static int zoom = 100;

static int page_count(void) {
    return book ? (int)inf_topic_count(book) : 0;
}

static GArray *history;
static int current = -1;
static const char *path;


static void navigate(int index, gboolean remember);

static gboolean load_book(const char *filename);

static gboolean follow(GtkLabel *label, const char *uri, gpointer data) {
    (void)label;
    (void)data;
    if (markdown && (g_str_has_prefix(uri, "https://") || g_str_has_prefix(uri, "http://"))) {
        g_autoptr(GtkUriLauncher) launcher = gtk_uri_launcher_new(uri);
        gtk_uri_launcher_launch(launcher, window, NULL, NULL, NULL);
        return TRUE;
    }
    if (markdown && g_str_has_prefix(uri, "file:")) {
        g_auto(GStrv) parts = g_strsplit(uri, "#", 2);
        g_autofree char *file = g_filename_from_uri(parts[0], NULL, NULL);
        if (file && load_book(file) && markdown && parts[1] && *parts[1])
            navigate(markdown_target(markdown, parts[1]), FALSE);
        return TRUE;
    }
    guint64 index;
    if (g_str_has_prefix(uri, "topic:") &&
        g_ascii_string_to_unsigned(uri + 6, 10, 0, G_MAXINT, &index, NULL))
        navigate(index, TRUE);
    return TRUE;
}

static void style(PangoAttrList *list, PangoAttribute *attr, const inf_span *span) {
    if (span) {
        attr->start_index = span->start;
        attr->end_index = span->start + span->length;
    }
    pango_attr_list_insert(list, attr);
}

static GtkWidget *paragraph(const inf_block *block) {
    GtkWidget *label = gtk_label_new(NULL);
    gtk_label_set_selectable(GTK_LABEL(label), TRUE);
    gtk_label_set_xalign(GTK_LABEL(label), 0);
    gtk_label_set_wrap(GTK_LABEL(label), !block->fixed);
    gtk_label_set_wrap_mode(GTK_LABEL(label), PANGO_WRAP_WORD_CHAR);
    PangoAttrList *attrs = pango_attr_list_new();
    if (block->fixed)
        style(attrs, pango_attr_family_new("monospace"), NULL);
    GString *markup = g_string_new(NULL);
    size_t pos = 0;
    for (size_t i = 0; i < block->span_count; i++) {
        const inf_span *s = &block->spans[i];
        if (!s->code && s->start >= pos && s->target >= 0 &&
            (size_t)s->target < inf_topic_count(book)) {
            g_autofree char *before = g_markup_escape_text(block->text + pos, s->start - pos);
            g_autofree char *link = g_markup_escape_text(block->text + s->start, s->length);
            g_string_append_printf(markup, "%s<a href=\"topic:%d\">%s</a>", before, s->target, link);
            pos = s->start + s->length;
        }
        if (s->traits & (INF_BOLD | INF_HEADING))
            style(attrs, pango_attr_weight_new(PANGO_WEIGHT_BOLD), s);
        if (s->traits & INF_ITALIC)
            style(attrs, pango_attr_style_new(PANGO_STYLE_ITALIC), s);
        if (s->traits & INF_UNDERLINE)
            style(attrs, pango_attr_underline_new(PANGO_UNDERLINE_SINGLE), s);
        if (s->traits & INF_MONO)
            style(attrs, pango_attr_family_new("monospace"), s);
        if (s->traits & (INF_LARGE | INF_HEADING))
            style(attrs, pango_attr_scale_new(1.25), s);
    }
    g_autofree char *tail = g_markup_escape_text(block->text + pos, -1);
    g_string_append(markup, tail);
    gtk_label_set_markup(GTK_LABEL(label), markup->str);
    gtk_label_set_attributes(GTK_LABEL(label), attrs);
    pango_attr_list_unref(attrs);
    g_string_free(markup, TRUE);
    g_signal_connect(label, "activate-link", G_CALLBACK(follow), NULL);
    return label;
}

static int picture_width(void) {
    int available = gtk_adjustment_get_page_size(gtk_scrolled_window_get_hadjustment(reader)) - 48;
    return MAX(1, available) * zoom / 100;
}

static void resize_picture(void) {
    if (!picture) return;
    GdkPaintable *image = gtk_picture_get_paintable(picture);
    int w = MAX(1, picture_width());
    double ratio = gdk_paintable_get_intrinsic_aspect_ratio(image);
    int h = CLAMP(w / ratio, 1, 100000);
    gtk_widget_set_size_request(GTK_WIDGET(picture), w, h);
}

/* Reflect lightness while keeping the hue of diagrams and annotations. */
static GdkTexture *night_texture(GdkTexture *texture) {
    int w = gdk_texture_get_width(texture), h = gdk_texture_get_height(texture);
    gsize count = (gsize)w * h;
    guint32 *pixels = g_new(guint32, count);
    gdk_texture_download(texture, (guchar *)pixels, (gsize)w * 4);
    for (gsize i = 0; i < count; i++) {
        guint32 pixel = pixels[i];
        int a = pixel >> 24, r = (pixel >> 16) & 255, g = (pixel >> 8) & 255, b = pixel & 255;
        int shift = a - MAX(r, MAX(g, b)) - MIN(r, MIN(g, b));
        pixels[i] = (pixel & 0xff000000) | ((r + shift) << 16) | ((g + shift) << 8) | (b + shift);
    }
    g_autoptr(GBytes) bytes = g_bytes_new_take(pixels, count * 4);
    return gdk_memory_texture_new(w, h, GDK_MEMORY_DEFAULT, bytes, (gsize)w * 4);
}

static void toggle_dark(GtkToggleButton *button, gpointer data) {
    (void)data;
    (void)button;
    if (picture) {
        GdkTexture *image = GDK_TEXTURE(gtk_picture_get_paintable(picture));
        g_autoptr(GdkTexture) changed = night_texture(image);
        gtk_picture_set_paintable(picture, GDK_PAINTABLE(changed));
    }
}

static void render_page(int index, const inf_page *p) {
    gtk_widget_set_sensitive(smaller, zoom > 50);
    gtk_widget_set_sensitive(larger, zoom < 300);
    GdkTexture *texture = pdf ? pdf_texture(p, filename_open, MAX(1600, picture_width() * 2))
                              : djvu_texture(book, index);
    if (texture) {
        if (gtk_toggle_button_get_active(dark)) {
            GdkTexture *changed = night_texture(texture);
            g_object_unref(texture);
            texture = changed;
        }
        picture = GTK_PICTURE(gtk_picture_new_for_paintable(GDK_PAINTABLE(texture)));
        g_object_unref(texture);
        gtk_widget_set_halign(GTK_WIDGET(picture), GTK_ALIGN_CENTER);
        gtk_widget_set_valign(GTK_WIDGET(picture), GTK_ALIGN_START);
        gtk_box_append(page, GTK_WIDGET(picture));
        resize_picture();
    }
    if (!picture || (!pdf && p->partial))
        gtk_box_append(page, gtk_label_new(picture ? "Some scan layers are unavailable." : "Page image unavailable."));
    g_autofree char *text = g_strdup(p->text);
    if (text && *text) {
        GtkWidget *details = gtk_expander_new(pdf ? "Page text" : "Embedded OCR text");
        GtkWidget *label = gtk_label_new(text);
        gtk_label_set_wrap(GTK_LABEL(label), TRUE);
        gtk_label_set_wrap_mode(GTK_LABEL(label), PANGO_WRAP_WORD_CHAR);
        gtk_label_set_selectable(GTK_LABEL(label), TRUE);
        gtk_label_set_xalign(GTK_LABEL(label), 0);
        gtk_expander_set_child(GTK_EXPANDER(details), label);
        gtk_expander_set_expanded(GTK_EXPANDER(details), !picture);
        gtk_box_append(page, details);
    }
}

static void navigate(int index, gboolean remember) {
    if (index < 0 || index >= page_count()) return;
    const inf_page *p = book ? inf_get_page(book, index) : NULL;
    if (!p) return;
    if (remember && current >= 0 && current != index)
        g_array_append_val(history, current);
    current = index;
    g_autofree char *number = g_strdup_printf("%d / %d", index + 1, page_count());
    gtk_label_set_text(position, number);
    gtk_widget_set_sensitive(prev_page, index > 0);
    gtk_widget_set_sensitive(next_page, index + 1 < page_count());
    GtkListBoxRow *match = gtk_list_box_get_row_at_index(topics, 0);
    for (int i = 1; match; i++) {
        if (GPOINTER_TO_INT(g_object_get_data(G_OBJECT(match), "topic")) == index) break;
        match = gtk_list_box_get_row_at_index(topics, i);
    }
    gtk_list_box_select_row(topics, match);
    gtk_widget_set_sensitive(back, history->len > 0);
    picture = NULL;
    GtkWidget *child;
    while ((child = gtk_widget_get_first_child(GTK_WIDGET(page))))
        gtk_box_remove(page, child);
    if (pdf || inf_is_djvu(book)) {
        render_page(index, p);
    } else if (markdown) {
        markdown_show(markdown, page, p);
    } else {
        GtkWidget *heading = gtk_label_new(p->title);
        gtk_label_set_wrap(GTK_LABEL(heading), TRUE);
        gtk_label_set_xalign(GTK_LABEL(heading), 0);
        gtk_widget_add_css_class(heading, "title-1");
        gtk_box_append(page, heading);
        for (size_t i = 0; i < p->block_count; i++) {
            const inf_block *b = &p->blocks[i];
            if (b->image < 0) {
                gtk_box_append(page, paragraph(b));
                continue;
            }
            size_t length = 0;
            unsigned char *bytes = inf_bitmap(book, b->image, &length);
            GdkTexture *texture = NULL;
            if (bytes) {
                GBytes *bmp = g_bytes_new_with_free_func(bytes, length, inf_free, bytes);
                texture = gdk_texture_new_from_bytes(bmp, NULL);
                g_bytes_unref(bmp);
            }
            gtk_box_append(page, texture ? gtk_picture_new_for_paintable(GDK_PAINTABLE(texture))
                                         : gtk_label_new("[Image unavailable]"));
            g_clear_object(&texture);
        }
    }
    gtk_adjustment_set_value(gtk_scrolled_window_get_vadjustment(reader), 0);
    gtk_adjustment_set_value(gtk_scrolled_window_get_hadjustment(reader), 0);
}

static void previous(void) {
    if (!history->len) return;
    int index = g_array_index(history, int, history->len - 1);
    g_array_set_size(history, history->len - 1);
    navigate(index, FALSE);
}

static void select_topic(GtkListBox *list, GtkListBoxRow *row, gpointer data) {
    (void)list;
    (void)data;
    navigate(GPOINTER_TO_INT(g_object_get_data(G_OBJECT(row), "topic")), TRUE);
}

static void add_topic(int index, const char *excerpt) {
    const inf_page *p = book ? inf_get_page(book, index) : NULL;
    if (p && !excerpt && p->hidden) return;
    g_autofree char *title = p ? g_strdup(p->title) : g_strdup_printf("Page %d", index + 1);
    g_autofree char *text = excerpt ? g_strdup_printf("%s\n%s", title, excerpt) : g_strdup(title);
    GtkWidget *label = gtk_label_new(text);
    gtk_label_set_xalign(GTK_LABEL(label), 0);
    gtk_label_set_ellipsize(GTK_LABEL(label), PANGO_ELLIPSIZE_END);
    gtk_widget_set_margin_start(label, 8 + (excerpt || !p ? 0 : 14 * CLAMP(p->level - 1, 0, 12)));
    gtk_widget_set_margin_top(label, 6);
    gtk_widget_set_margin_bottom(label, 6);
    gtk_widget_set_tooltip_text(label, text);
    GtkWidget *row = gtk_list_box_row_new();
    g_object_set_data(G_OBJECT(row), "topic", GINT_TO_POINTER(index));
    gtk_list_box_row_set_child(GTK_LIST_BOX_ROW(row), label);
    gtk_list_box_append(topics, row);
}

static char *last_query;

static void refresh(void) {
    if (!page_count()) return;
    const char *query = gtk_editable_get_text(GTK_EDITABLE(search));
    if (!g_strcmp0(last_query, query)) return;
    g_free(last_query);
    last_query = g_strdup(query);
    GtkListBoxRow *row;
    while ((row = gtk_list_box_get_row_at_index(topics, 0)))
        gtk_list_box_remove(topics, GTK_WIDGET(row));
    if (!*query) {
        for (int i = 0; i < page_count(); i++) add_topic(i, NULL);
        return;
    }
    char *hits = inf_search(book, query);
    for (char *line = hits; line && *line;) {
        char *next = strchr(line, '\n');
        if (next) *next++ = 0;
        char *end;
        guint64 index = g_ascii_strtoull(line, &end, 10);
        if (*end == ' ' && index < inf_topic_count(book)) add_topic(index, end + 1);
        line = next;
    }
    inf_free(hits);
}

static void first_result(void) {
    refresh();
    GtkListBoxRow *row = gtk_list_box_get_row_at_index(topics, 0);
    if (row) select_topic(topics, row, NULL);
}

static gboolean load_book(const char *filename) {
    int status;
    inf_book *next = filename ? inf_open(filename, &status) : NULL;
    if (!next) {
        GtkAlertDialog *dialog = gtk_alert_dialog_new("Could not open %s", filename ? filename : "remote file");
        gtk_alert_dialog_show(dialog, window);
        g_object_unref(dialog);
        return FALSE;
    }
    g_clear_pointer(&markdown, markdown_close);
    if (book) inf_close(book);
    g_free(filename_open);
    filename_open = g_strdup(filename);
    pdf = inf_is_pdf(next);
    book = next;
    if (inf_is_markdown(book)) markdown = markdown_open(book, filename, G_CALLBACK(follow));
    zoom = 100;
    gtk_widget_set_visible(controls, TRUE);
    gtk_widget_set_visible(smaller, pdf || inf_is_djvu(book));
    gtk_widget_set_visible(larger, pdf || inf_is_djvu(book));
    g_clear_pointer(&last_query, g_free);
    current = -1;
    g_array_set_size(history, 0);
    gtk_window_set_title(window, inf_title(book));
    gtk_editable_set_text(GTK_EDITABLE(search), "");
    gtk_widget_set_sensitive(GTK_WIDGET(search), TRUE);
    refresh();
    GtkListBoxRow *first = gtk_list_box_get_row_at_index(topics, 0);
    if (first) select_topic(topics, first, NULL);
    else navigate(0, FALSE);
    return TRUE;
}

static void chosen(GObject *source, GAsyncResult *result, gpointer data) {
    (void)data;
    g_autoptr(GFile) file = gtk_file_dialog_open_finish(GTK_FILE_DIALOG(source), result, NULL);
    if (file) {
        g_autofree char *filename = g_file_get_path(file);
        load_book(filename);
    }
}

static void choose(void) {
    g_autoptr(GtkFileDialog) dialog = gtk_file_dialog_new();
    g_autoptr(GListStore) filters = g_list_store_new(GTK_TYPE_FILE_FILTER);
    g_autoptr(GtkFileFilter) filter = gtk_file_filter_new();
    gtk_file_filter_set_name(filter, "Books and documents");
    gtk_file_filter_add_suffix(filter, "inf");
    gtk_file_filter_add_suffix(filter, "hlp");
    gtk_file_filter_add_suffix(filter, "md");
    gtk_file_filter_add_suffix(filter, "markdown");
    gtk_file_filter_add_suffix(filter, "pdf");
    gtk_file_filter_add_suffix(filter, "djvu");
    gtk_file_filter_add_suffix(filter, "djv");
    g_list_store_append(filters, filter);
    gtk_file_dialog_set_filters(dialog, G_LIST_MODEL(filters));
    gtk_file_dialog_open(dialog, window, NULL, chosen, NULL);
}

static void page_action(GtkButton *button, gpointer data) {
    (void)data;
    GtkWidget *source = GTK_WIDGET(button);
    if (source == next_page || source == prev_page) {
        navigate(current + (source == next_page ? 1 : -1), TRUE);
    } else {
        zoom = CLAMP(zoom + (source == larger ? 25 : -25), 50, 300);
        if (pdf) navigate(current, FALSE);
        else {
            resize_picture();
            gtk_widget_set_sensitive(smaller, zoom > 50);
            gtk_widget_set_sensitive(larger, zoom < 300);
        }
    }
}

static GtkWidget *control(const char *icon, const char *tooltip) {
    GtkWidget *button = gtk_button_new_from_icon_name(icon);
    gtk_widget_set_tooltip_text(button, tooltip);
    g_signal_connect(button, "clicked", G_CALLBACK(page_action), NULL);
    gtk_box_append(GTK_BOX(controls), button);
    return button;
}

static gboolean page_key(GtkEventControllerKey *keys, guint key, guint code,
                         GdkModifierType modifiers, gpointer data) {
    (void)keys;
    (void)code;
    (void)data;
    if (!book || (modifiers & gtk_accelerator_get_default_mod_mask())) return FALSE;
    if (key != GDK_KEY_Page_Down && key != GDK_KEY_Page_Up) return FALSE;
    navigate(current + (key == GDK_KEY_Page_Down ? 1 : -1), TRUE);
    return TRUE;
}

#ifdef CRXVIEW_TEST
#include "check.h"
#endif

static void activate(GtkApplication *app, gpointer data) {
    (void)data;
    window = GTK_WINDOW(gtk_application_window_new(app));
    GtkEventController *keys = gtk_event_controller_key_new();
    gtk_event_controller_set_propagation_phase(keys, GTK_PHASE_CAPTURE);
    g_signal_connect(keys, "key-pressed", G_CALLBACK(page_key), NULL);
    gtk_widget_add_controller(GTK_WIDGET(window), keys);
    gtk_window_set_default_size(window, 1024, 720);
    gtk_window_set_title(window, "crxview");
    GtkWidget *header = gtk_header_bar_new();
    gtk_window_set_titlebar(window, header);
    GtkWidget *open = gtk_button_new_with_mnemonic("_Open…");
    gtk_header_bar_pack_start(GTK_HEADER_BAR(header), open);
    g_signal_connect(open, "clicked", G_CALLBACK(choose), NULL);
    back = gtk_button_new_from_icon_name("go-previous-symbolic");
    gtk_widget_set_tooltip_text(back, "Back");
    gtk_widget_set_sensitive(back, FALSE);
    gtk_header_bar_pack_start(GTK_HEADER_BAR(header), back);
    g_signal_connect(back, "clicked", G_CALLBACK(previous), NULL);

    dark = GTK_TOGGLE_BUTTON(gtk_toggle_button_new_with_label("Dark Mode"));
    g_object_bind_property(gtk_settings_get_default(), "gtk-application-prefer-dark-theme",
                           dark, "active", G_BINDING_SYNC_CREATE | G_BINDING_BIDIRECTIONAL);
    g_signal_connect(dark, "toggled", G_CALLBACK(toggle_dark), NULL);
    gtk_header_bar_pack_end(GTK_HEADER_BAR(header), GTK_WIDGET(dark));

    controls = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_header_bar_pack_end(GTK_HEADER_BAR(header), controls);
    gtk_widget_set_visible(controls, FALSE);
    prev_page = control("go-up-symbolic", "Previous page (Page Up)");
    position = GTK_LABEL(gtk_label_new(NULL));
    gtk_box_append(GTK_BOX(controls), GTK_WIDGET(position));
    next_page = control("go-down-symbolic", "Next page (Page Down)");
    smaller = control("zoom-out-symbolic", "Zoom out");
    larger = control("zoom-in-symbolic", "Zoom in");

    GtkPaned *split = GTK_PANED(gtk_paned_new(GTK_ORIENTATION_HORIZONTAL));
    gtk_window_set_child(window, GTK_WIDGET(split));
    GtkBox *sidebar = GTK_BOX(gtk_box_new(GTK_ORIENTATION_VERTICAL, 6));
    gtk_paned_set_start_child(split, GTK_WIDGET(sidebar));
    gtk_paned_set_position(split, 280);
    gtk_paned_set_resize_start_child(split, FALSE);
    search = GTK_SEARCH_ENTRY(gtk_search_entry_new());
    g_object_set(search, "placeholder-text", "Search book", NULL);
    gtk_widget_set_sensitive(GTK_WIDGET(search), FALSE);
    gtk_box_append(sidebar, GTK_WIDGET(search));
    g_signal_connect(search, "search-changed", G_CALLBACK(refresh), NULL);
    g_signal_connect(search, "activate", G_CALLBACK(first_result), NULL);
    topics = GTK_LIST_BOX(gtk_list_box_new());
    gtk_list_box_set_placeholder(topics, gtk_label_new("No topics"));
    g_signal_connect(topics, "row-activated", G_CALLBACK(select_topic), NULL);
    GtkWidget *scroll = gtk_scrolled_window_new();
    gtk_widget_set_vexpand(scroll, TRUE);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), GTK_WIDGET(topics));
    gtk_box_append(sidebar, scroll);

    reader = GTK_SCROLLED_WINDOW(gtk_scrolled_window_new());
    g_signal_connect(gtk_scrolled_window_get_hadjustment(reader), "notify::page-size",
                     G_CALLBACK(resize_picture), NULL);
    gtk_paned_set_end_child(split, GTK_WIDGET(reader));
    page = GTK_BOX(gtk_box_new(GTK_ORIENTATION_VERTICAL, 12));
    g_object_set(page, "margin-start", 24, "margin-end", 24, "margin-top", 24, "margin-bottom", 24, NULL);
    gtk_scrolled_window_set_child(reader, GTK_WIDGET(page));
    gtk_box_append(page, gtk_label_new("Open an INF, HLP, Markdown, PDF or DjVu document to start reading."));
    gtk_window_present(window);
    if (path) load_book(path);
#ifdef CRXVIEW_TEST
    g_idle_add(check_viewer, NULL);
#endif
}

static char *bundled_guide(void) {
    g_autofree char *exe = g_file_read_link("/proc/self/exe", NULL);
    if (!exe) return NULL;
    g_autofree char *bin = g_path_get_dirname(exe);
    g_autofree char *prefix = g_path_get_dirname(bin);
    char *guide = g_build_filename(prefix, "share", "crxview", "README.inf", NULL);
    if (g_file_test(guide, G_FILE_TEST_IS_REGULAR)) return guide;
    g_free(guide);
    return NULL;
}

int main(int argc, char **argv) {
    if (argc > 2) {
        g_printerr("Usage: crxview [FILE]\n");
        return 2;
    }
    g_autofree char *guide = argc == 1 ? bundled_guide() : NULL;
    path = argc > 1 ? argv[1] : guide;
    history = g_array_new(FALSE, FALSE, sizeof(int));
    GtkApplication *app = gtk_application_new("org.crexx.crxview", G_APPLICATION_NON_UNIQUE);
    g_signal_connect(app, "activate", G_CALLBACK(activate), NULL);
    int result = g_application_run(G_APPLICATION(app), 1, argv);
    g_free(filename_open);
    g_object_unref(app);
    g_array_unref(history);
    g_free(last_query);
    g_clear_pointer(&markdown, markdown_close);
    if (book) inf_close(book);
    return result;
}
