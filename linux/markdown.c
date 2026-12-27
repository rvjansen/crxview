#include "markdown.h"
#include <stdlib.h>

struct Markdown {
    GHashTable *anchors, *references;
    GRegex *tokens;
    char *directory;
    GCallback follow;
};

static char *slug(const char *title) {
    GString *s = g_string_new(NULL);
    for (const char *p = title; *p; p = g_utf8_next_char(p)) {
        gunichar c = g_unichar_tolower(g_utf8_get_char(p));
        if (c == ' ') c = '-';
        if (g_unichar_isalnum(c) || c == '-' || c == '_') g_string_append_unichar(s, c);
    }
    return g_string_free(s, FALSE);
}

Markdown *markdown_open(const inf_book *book, const char *path, GCallback follow) {
    Markdown *md = g_new0(Markdown, 1);
    md->follow = follow;
    g_autofree char *dir = g_path_get_dirname(path);
    md->directory = realpath(dir, NULL);
    md->anchors = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    md->references = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, g_free);
    md->tokens = g_regex_new(
        "\\`[^`]+\\`|\\*\\*[^*]+\\*\\*|__[^_]+__|~~[^~]+~~|\\*[^*]+\\*|(?<!\\w)_[^_]+_(?!\\w)"
        "|!?\\[([^\\]\\n]*)\\](?:\\(([^)\\n]+)\\)|\\[([^\\]\\n]*)\\])"
        "|https?://[^\\s<>]+(?<![.,;:!?)])", G_REGEX_OPTIMIZE, 0, NULL);
    g_autoptr(GHashTable) counts = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    for (size_t i = 0; i < inf_topic_count(book); i++) {
        const inf_page *p = inf_get_page(book, i);
        char *base = slug(p->title);
        guint n = GPOINTER_TO_UINT(g_hash_table_lookup(counts, base));
        char *key = g_strdup(base);
        while (g_hash_table_contains(md->anchors, key)) {
            g_free(key);
            key = g_strdup_printf("%s-%u", base, ++n);
        }
        g_hash_table_insert(counts, base, GUINT_TO_POINTER(n));
        g_hash_table_insert(md->anchors, key, GUINT_TO_POINTER(i + 1));
        for (size_t j = 0; j < p->block_count; j++) {
            if (strcmp(p->markdown_styles[j], "reference")) continue;
            const char *line = p->blocks[j].text;
            const char *end = strstr(line, "]:");
            if (!end || end <= line + 1) continue;
            char *name = g_utf8_casefold(line + 1, end - line - 1);
            const char *url = end + 2;
            url += strspn(url, " \t");
            g_hash_table_insert(md->references, name, g_strndup(url, strcspn(url, " \t")));
        }
    }
    return md;
}

void markdown_close(Markdown *md) {
    g_hash_table_unref(md->anchors);
    g_hash_table_unref(md->references);
    g_regex_unref(md->tokens);
    free(md->directory);
    g_free(md);
}

static char *destination(Markdown *md, GMatchInfo *match) {
    char *url = g_match_info_fetch(match, 2);
    if (url && *url) return url;
    g_free(url);
    g_autofree char *ref = g_match_info_fetch(match, 3);
    if (!ref) return NULL;
    g_autofree char *label = g_match_info_fetch(match, 1);
    g_autofree char *key = g_utf8_casefold(*ref ? ref : label, -1);
    return g_strdup(g_hash_table_lookup(md->references, key));
}

static char *local_path(Markdown *md, const char *url) {
    if (!md->directory) return NULL;
    g_autofree char *relative = url ? g_uri_unescape_string(url, NULL) : NULL;
    if (!relative || g_path_is_absolute(relative) || g_uri_peek_scheme(relative)) return NULL;
    g_autofree char *candidate = g_build_filename(md->directory, relative, NULL);
    g_autofree char *file = realpath(candidate, NULL);
    g_autofree char *prefix = g_build_filename(md->directory, "/", NULL);
    if (!file || !g_str_has_prefix(file, prefix) || !g_file_test(file, G_FILE_TEST_IS_REGULAR)) return NULL;
    return g_steal_pointer(&file);
}

int markdown_target(Markdown *md, const char *anchor) {
    g_autofree char *fragment = g_uri_unescape_string(anchor, NULL);
    if (!fragment) return -1;
    g_autofree char *key = slug(fragment);
    return (int)GPOINTER_TO_UINT(g_hash_table_lookup(md->anchors, key)) - 1;
}

static char *link_uri(Markdown *md, const char *url) {
    if (!url) return NULL;
    if (*url == '#') {
        int index = markdown_target(md, url + 1);
        return index >= 0 ? g_strdup_printf("topic:%d", index) : NULL;
    }
    if (g_str_has_prefix(url, "https://") || g_str_has_prefix(url, "http://"))
        return g_strdup(url);
    g_auto(GStrv) parts = g_strsplit(url, "#", 2);
    g_autofree char *file = local_path(md, parts[0]);
    const char *suffix = file ? strrchr(file, '.') : NULL;
    if (suffix && (!g_ascii_strcasecmp(suffix, ".md") || !g_ascii_strcasecmp(suffix, ".markdown"))) {
        g_autofree char *uri = g_filename_to_uri(file, NULL, NULL);
        if (uri) return g_strconcat(uri, "#", parts[1] ? parts[1] : "", NULL);
    }
    return NULL;
}

static void escape(GString *out, const char *s, gssize len) {
    g_autofree char *safe = g_markup_escape_text(s, len);
    g_string_append(out, safe);
}

/* Only renderer-owned tags enter Pango markup. Code spans stay literal. */
static GtkWidget *inline_text(Markdown *md, const char *text) {
    GString *markup = g_string_new(NULL);
    g_autoptr(GMatchInfo) match = NULL;
    int pos = 0;
    g_regex_match(md->tokens, text, 0, &match);
    while (g_match_info_matches(match)) {
        int start, end;
        g_match_info_fetch_pos(match, 0, &start, &end);
        escape(markup, text + pos, start - pos);
        g_autofree char *token = g_match_info_fetch(match, 0);
        if (strchr("*_~`", token[0])) {
            int n = token[0] == token[1] ? 2 : 1;
            const char *tag = token[0] == '`' ? "tt" : token[0] == '~' ? "s" : n == 2 ? "b" : "i";
            g_string_append_printf(markup, "<%s>", tag);
            escape(markup, token + n, end - start - 2*n);
            g_string_append_printf(markup, "</%s>", tag);
        } else {
            gboolean raw = token[0] == 'h';
            g_autofree char *label = raw ? g_strdup(token) : g_match_info_fetch(match, 1);
            g_autofree char *url = raw ? g_strdup(token) : destination(md, match);
            g_autofree char *uri = link_uri(md, url);
            if (uri) {
                g_autofree char *link = g_markup_printf_escaped("<a href=\"%s\">%s</a>", uri, label);
                g_string_append(markup, link);
            } else escape(markup, token, -1);
        }
        pos = end;
        g_match_info_next(match, NULL);
    }
    escape(markup, text + pos, -1);
    GtkWidget *label = gtk_label_new(NULL);
    gtk_label_set_markup(GTK_LABEL(label), markup->str);
    g_string_free(markup, TRUE);
    gtk_label_set_wrap(GTK_LABEL(label), TRUE);
    gtk_label_set_wrap_mode(GTK_LABEL(label), PANGO_WRAP_WORD_CHAR);
    gtk_label_set_selectable(GTK_LABEL(label), TRUE);
    gtk_label_set_xalign(GTK_LABEL(label), 0);
    g_signal_connect(label, "activate-link", md->follow, NULL);
    return label;
}

static GtkWidget *artwork(Markdown *md, const char *text) {
    g_autoptr(GMatchInfo) match = NULL;
    if (!md->directory || !g_regex_match(md->tokens, text, G_REGEX_MATCH_ANCHORED, &match)) return NULL;
    g_autofree char *url = destination(md, match);
    g_autofree char *file = local_path(md, url);
    if (!file) return NULL;
    g_autoptr(GdkTexture) texture = gdk_texture_new_from_filename(file, NULL);
    if (!texture) return NULL;
    GtkWidget *picture = gtk_picture_new_for_paintable(GDK_PAINTABLE(texture));
    g_autofree char *alt = g_match_info_fetch(match, 1);
    gtk_picture_set_alternative_text(GTK_PICTURE(picture), alt);
    return picture;
}

static GtkWidget *table(Markdown *md, const char *text) {
    GtkGrid *grid = GTK_GRID(gtk_grid_new());
    gtk_grid_set_column_spacing(grid, 28);
    gtk_grid_set_row_spacing(grid, 8);
    g_auto(GStrv) rows = g_strsplit(text, "\n", -1);
    for (int r = 0; rows[r]; r++) {
        if (r == 1) continue;
        char *start = rows[r] + (rows[r][0] == '|');
        int col = 0;
        while (*start) {
            char *end = start;
            while (*end && *end != '|') {
                if (*end == '\\' && end[1] == '|') end++;
                end++;
            }
            gboolean more = *end != 0;
            *end = 0;
            g_auto(GStrv) pieces = g_strsplit(g_strstrip(start), "\\|", -1);
            g_autofree char *cell = g_strjoinv("|", pieces);
            GtkWidget *label = inline_text(md, cell);
            if (r == 0) gtk_widget_add_css_class(label, "heading");
            gtk_grid_attach(grid, label, col++, r > 1 ? r - 1 : r, 1, 1);
            if (!more) break;
            start = end + 1;
        }
    }
    return GTK_WIDGET(grid);
}

void markdown_show(Markdown *md, GtkBox *page, const inf_page *section) {
    GtkWidget *title = inline_text(md, section->title);
    gtk_widget_add_css_class(title, "title-1");
    gtk_box_append(page, title);
    for (size_t i = 0; i < section->block_count; i++) {
        const char *kind = section->markdown_styles[i], *text = section->blocks[i].text;
        GtkWidget *widget = NULL;
        if (!strcmp(kind, "reference")) continue;
        if (!strcmp(kind, "rule")) widget = gtk_separator_new(GTK_ORIENTATION_HORIZONTAL);
        else if (!strcmp(kind, "table")) widget = table(md, text);
        else if (!strcmp(kind, "image")) widget = artwork(md, text);
        else if (section->blocks[i].fixed) {
            widget = gtk_label_new(text);
            gtk_label_set_xalign(GTK_LABEL(widget), 0);
            gtk_label_set_selectable(GTK_LABEL(widget), TRUE);
            gtk_widget_add_css_class(widget, "monospace");
        } else if (g_str_has_prefix(kind, "item ")) {
            g_auto(GStrv) parts = g_strsplit(kind, " ", 3);
            const char *mark = parts[2];
            if (!strcmp(mark, "done")) mark = "☑";
            else if (!strcmp(mark, "todo")) mark = "☐";
            else if (strchr("-*+", *mark)) mark = "•";
            widget = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
            gtk_widget_set_margin_start(widget, 8 + MIN(40, g_ascii_strtoull(parts[1], NULL, 10))*8);
            GtkWidget *bullet = gtk_label_new(mark);
            gtk_widget_set_valign(bullet, GTK_ALIGN_START);
            gtk_box_append(GTK_BOX(widget), bullet);
            gtk_box_append(GTK_BOX(widget), inline_text(md, text));
        } else if (!strcmp(kind, "quote")) {
            widget = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
            gtk_widget_set_margin_start(widget, 12);
            gtk_box_append(GTK_BOX(widget), gtk_separator_new(GTK_ORIENTATION_VERTICAL));
            gtk_box_append(GTK_BOX(widget), inline_text(md, text));
        }
        gtk_box_append(page, widget ? widget : inline_text(md, text));
    }
}
