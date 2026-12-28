static void check_markdown(void) {
    load_book(MARKDOWN_FIXTURE);
    g_assert_nonnull(markdown);
    g_assert_cmpint(page_count(), ==, 4);
    g_signal_emit_by_name(next_page, "clicked");
    g_assert_cmpint(current, ==, 1);
    previous();
    GtkWidget *body = gtk_widget_get_next_sibling(gtk_widget_get_first_child(GTK_WIDGET(page)));
    const char *markup = gtk_label_get_label(GTK_LABEL(body));
    g_assert_nonnull(strstr(markup, "<b>bold text</b>"));
    g_assert_nonnull(strstr(markup, "<tt>inline code</tt>"));
    g_assert_nonnull(strstr(markup, "href=\"topic:2\""));
    g_assert_nonnull(strstr(markup, "href=\"https://example.org\""));
    gboolean handled = FALSE;
    g_signal_emit_by_name(body, "activate-link", "topic:2", &handled);
    g_assert_true(handled);
    g_assert_cmpint(current, ==, 2);
    GtkWidget *code = gtk_widget_get_next_sibling(gtk_widget_get_first_child(GTK_WIDGET(page)));
    g_assert_nonnull(strstr(gtk_label_get_text(GTK_LABEL(code)), "# Not a heading"));
    GtkWidget *art = gtk_widget_get_last_child(GTK_WIDGET(page));
    g_assert_true(GTK_IS_PICTURE(art));
    g_assert_cmpstr(gtk_picture_get_alternative_text(GTK_PICTURE(art)), ==, "Sample artwork");
    previous();
    g_assert_cmpint(current, ==, 0);
    gtk_editable_set_text(GTK_EDITABLE(search), "Café");
    first_result();
    g_assert_cmpint(current, ==, 1);
    GtkWidget *grid = gtk_widget_get_last_child(GTK_WIDGET(page));
    g_assert_true(GTK_IS_GRID(grid));
    GtkWidget *cell = gtk_grid_get_child_at(GTK_GRID(grid), 2, 2);
    g_assert_cmpstr(gtk_label_get_text(GTK_LABEL(cell)), ==, "left | right");
    navigate(3, TRUE);
    GtkWidget *item = gtk_widget_get_last_child(GTK_WIDGET(page));
    GtkWidget *link = gtk_widget_get_last_child(item);
    g_assert_nonnull(strstr(gtk_label_get_label(GTK_LABEL(link)), "href=\"topic:3\""));
    load_book(path);
    g_assert_null(markdown);
}

static GdkTexture *shown_texture(void) {
    g_assert_nonnull(picture);
    return GDK_TEXTURE(gtk_picture_get_paintable(picture));
}

static void check_pages(void) {
    const char *dir = FIXTURE_DIR;
    g_autofree char *vector = g_build_filename(dir, "vector.pdf", NULL);
    load_book(vector);
    g_assert_true(pdf);
    g_assert_cmpint(page_count(), ==, 2);
    g_assert_cmpint(current, ==, 0);
    g_signal_emit_by_name(next_page, "clicked");
    g_assert_cmpint(current, ==, 1);
    GdkTexture *image = shown_texture();
    int w = gdk_texture_get_width(image), h = gdk_texture_get_height(image);
    g_assert_cmpint(w, >, 0);
    g_assert_cmpint(abs(w * 4 - h * 3), <=, 3);
    g_autofree guint32 *pixels = g_new(guint32, w * h);
    gdk_texture_download(image, (guchar *)pixels, w * 4);
    /* The vector fixture paints a red rectangle at PDF point (100, 60). */
    g_assert_cmphex(pixels[(h * 85 / 100) * w + w / 3], ==, 0xffff0000);
    guint32 paper = pixels[0];
    gtk_toggle_button_set_active(dark, TRUE);
    gdk_texture_download(shown_texture(), (guchar *)pixels, w * 4);
    g_assert_cmphex(pixels[0], ==, paper ^ 0x00ffffff);
    g_assert_cmphex(pixels[(h * 85 / 100) * w + w / 3], ==, 0xffff0000);
    gtk_toggle_button_set_active(dark, FALSE);
    gdk_texture_download(shown_texture(), (guchar *)pixels, w * 4);
    g_assert_cmphex(pixels[0], ==, paper);
    g_signal_emit_by_name(larger, "clicked");
    g_assert_cmpint(zoom, ==, 125);
    previous();
    g_assert_cmpint(current, ==, 0);

    g_autofree char *pages = g_build_filename(dir, "pages.pdf", NULL);
    load_book(pages);
    gtk_editable_set_text(GTK_EDITABLE(search), "SECOND");
    first_result();
    g_assert_cmpint(current, ==, 1);
    g_assert_cmpint(zoom, ==, 100);

    g_autofree char *packed = g_build_filename(dir, "packed.pdf", NULL);
    load_book(packed);
    g_assert_cmpint(page_count(), ==, 1);
    const inf_page *first = inf_get_page(book, 0);
    g_assert_cmpstr(first->text, ==, "The AB");
    g_assert_cmpstr(first->pdf_box, ==, "0 0 300 400");
    g_assert_nonnull(strstr(first->pdf_runs, "text 2250 The AB"));
    g_assert_nonnull(shown_texture());

    g_autofree char *scan = g_build_filename(dir, "bundle.djvu", NULL);
    load_book(scan);
    g_assert_false(pdf);
    g_assert_true(inf_is_djvu(book));
    g_assert_cmpint(page_count(), ==, 2);
    g_assert_cmpint(gdk_texture_get_width(shown_texture()), ==, 8);
    g_assert_cmpint(gdk_texture_get_height(shown_texture()), ==, 8);
    guint32 rgb[64];
    gdk_texture_download(shown_texture(), (guchar *)rgb, 32);
    g_assert_cmphex(rgb[9], ==, 0xffff0000);
    gtk_editable_set_text(GTK_EDITABLE(search), "Café");
    first_result();
    g_assert_cmpint(current, ==, 1);
    g_assert_true(GTK_IS_EXPANDER(gtk_widget_get_last_child(GTK_WIDGET(page))));
    load_book(path);
    g_assert_null(picture);
    g_assert_true(gtk_widget_get_visible(controls));
    g_assert_false(gtk_widget_get_visible(larger));
}

static gboolean check_viewer(gpointer data) {
    (void)data;
    g_assert_nonnull(book);
    gtk_toggle_button_set_active(dark, FALSE);
    g_assert_true(gtk_widget_get_visible(controls));
    g_assert_false(gtk_widget_get_sensitive(prev_page));
    g_signal_emit_by_name(next_page, "clicked");
    g_assert_cmpint(current, ==, 1);
    g_assert_true(page_key(NULL, GDK_KEY_Page_Up, 0, 0, NULL));
    g_assert_cmpint(current, ==, 0);
    g_assert_nonnull(gtk_list_box_get_row_at_index(topics, 1));
    GtkWidget *child = gtk_widget_get_first_child(GTK_WIDGET(page));
    GtkWidget *linked = NULL;
    g_autofree char *uri = NULL;

    for (; child; child = gtk_widget_get_next_sibling(child)) {
        if (!GTK_IS_LABEL(child)) continue;
        GtkLabel *label = GTK_LABEL(child);
        const char *href = strstr(gtk_label_get_label(label), "href=\"topic:");
        if (href && !linked) {
            linked = child;
            href += 6;
            uri = g_strndup(href, strchr(href, '"') - href);
        }
    }
    g_assert_nonnull(linked);

    /* INF offsets are bytes, including after non-ASCII characters. */
    inf_span bold = {.start = 2, .length = 4, .code = 'b', .traits = INF_BOLD};
    inf_block sample = {.text = "ébold & <text>", .spans = &bold, .span_count = 1};
    GtkLabel *formatted = GTK_LABEL(g_object_ref_sink(paragraph(&sample)));
    g_assert_cmpstr(gtk_label_get_text(formatted), ==, sample.text);
    GSList *attrs = pango_attr_list_get_attributes(gtk_label_get_attributes(formatted));
    g_assert_nonnull(attrs);
    PangoAttribute *weight = attrs->data;
    g_assert_cmpuint(weight->start_index, ==, 2);
    g_assert_cmpuint(weight->end_index, ==, 6);
    g_assert_cmpint(weight->klass->type, ==, PANGO_ATTR_WEIGHT);
    g_assert_cmpint(((PangoAttrInt *)weight)->value, ==, PANGO_WEIGHT_BOLD);
    g_slist_free_full(attrs, (GDestroyNotify)pango_attribute_destroy);
    g_object_unref(formatted);

    gboolean handled = FALSE;
    g_signal_emit_by_name(linked, "activate-link", uri, &handled);
    g_assert_true(handled);
    g_assert_cmpint(current, ==, atoi(uri + 6));
    previous();
    g_assert_cmpint(current, ==, 0);
    gtk_editable_set_text(GTK_EDITABLE(search), "zzzznomatchzzzz");
    refresh();
    g_assert_null(gtk_list_box_get_row_at_index(topics, 0));
    gtk_editable_set_text(GTK_EDITABLE(search), "crxview");
    first_result();
    g_assert_nonnull(gtk_list_box_get_row_at_index(topics, 0));
    check_pages();
    check_markdown();
    gtk_window_destroy(window);
    return G_SOURCE_REMOVE;
}
