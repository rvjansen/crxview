#include "pages.h"
#include <math.h>

static gboolean numbers(const char *s, double *out, int count) {
    for (int i = 0; i < count; i++) {
        char *end;
        out[i] = g_ascii_strtod(s, &end);
        if (end == s || !isfinite(out[i]) || fabs(out[i]) > 268435456) return FALSE;
        s = end;
    }
    while (*s == ' ') s++;
    return !*s;
}

static void limit_image(GdkPixbufLoader *loader, int width, int height, gpointer data) {
    const double *args = data;
    if (width != args[2] || height != args[3]) gdk_pixbuf_loader_set_size(loader, 1, 1);
}

/* A Group 4 stream is one TIFF strip. Supply its missing container to GTK. */
static gboolean image(cairo_t *cr, const char *path, const double *a, gboolean fax) {
    g_autoptr(GMappedFile) file = g_mapped_file_new(path, FALSE, NULL);
    if (!file || a[0] < 0 || a[1] < 1 || a[0]+a[1] > g_mapped_file_get_length(file) ||
        a[2] < 1 || a[3] < 1 || a[2]*a[3] > 40000000) return FALSE;
    const guchar *data = (const guchar *)g_mapped_file_get_contents(file) + (gsize)a[0];
    g_autoptr(GdkPixbufLoader) loader = gdk_pixbuf_loader_new_with_type(fax ? "tiff" : "jpeg", NULL);
    if (!loader) return FALSE;
    g_signal_connect(loader, "size-prepared", G_CALLBACK(limit_image), (gpointer)a);
    gboolean ok = TRUE;
    if (fax) {
        guint16 header[61] = {0x4949, 42, 8, 0, 9};
        const guint32 tags[][3] = {{256,4,a[2]}, {257,4,a[3]}, {258,3,1}, {259,3,4},
            {262,3,0}, {273,4,sizeof header}, {277,3,1}, {278,4,a[3]}, {279,4,a[1]}};
        for (int i = 0; i < 9; i++) {
            guint16 *entry = header + 5 + i*6;
            entry[0] = tags[i][0];
            entry[1] = tags[i][1];
            entry[2] = 1;
            entry[4] = tags[i][2];
            entry[5] = tags[i][2] >> 16;
        }
        for (unsigned i = 0; i < G_N_ELEMENTS(header); i++) header[i] = GUINT16_TO_LE(header[i]);
        ok = gdk_pixbuf_loader_write(loader, (const guchar *)header, sizeof header, NULL);
    }
    ok = ok && gdk_pixbuf_loader_write(loader, data, (gsize)a[1], NULL);
    if (!gdk_pixbuf_loader_close(loader, NULL) || !ok) return FALSE;
    GdkPixbuf *pix = gdk_pixbuf_loader_get_pixbuf(loader);
    if (!pix || gdk_pixbuf_get_width(pix) != a[2] || gdk_pixbuf_get_height(pix) != a[3]) return FALSE;
    cairo_save(cr);
    cairo_translate(cr, 0, 1);
    cairo_scale(cr, 1/a[2], -1/a[3]);
    gdk_cairo_set_source_pixbuf(cr, pix, 0, 0);
    cairo_paint(cr);
    cairo_restore(cr);
    return TRUE;
}

typedef struct {
    double fill[3], stroke[3], size;
} Paint;

static gboolean paint_page(cairo_t *cr, const inf_page *page, const char *path) {
    const char *list = page->drawing ? page->drawing : page->pdf_runs;
    if (!list) return FALSE;
    g_auto(GStrv) commands = g_strsplit(list, page->drawing ? ";" : "\037", -1);
    Paint stack[33] = {{.size=12}};
    int depth = 0;
    cairo_matrix_t line;
    cairo_matrix_init_identity(&line);
    double advance = 0;
    gboolean painted = FALSE;
    for (int i = 0; commands[i]; i++) {
        char *op = commands[i];
        if (!*op) continue;
        char *args = strchr(op, ' ');
        if (args) *args++ = 0;
        else args = op + strlen(op);
        Paint *state = &stack[depth];
        double a[6];
        if (!strcmp(op, "save")) {
            if (depth == 32) return FALSE;
            stack[++depth] = *state;
            cairo_save(cr);
        } else if (!strcmp(op, "restore")) {
            if (!depth) return FALSE;
            depth--;
            cairo_restore(cr);
        } else if (!strcmp(op, "matrix") || !strcmp(op, "place")) {
            if (!numbers(args, a, 6)) return FALSE;
            cairo_matrix_t m = {a[0],a[1],a[2],a[3],a[4],a[5]};
            if (*op == 'm') cairo_transform(cr, &m);
            else { line = m; advance = 0; }
        } else if (!strcmp(op, "begin")) {
            cairo_matrix_init_identity(&line);
            advance = 0;
        } else if (!strcmp(op, "shift") && numbers(args, a, 2)) {
            cairo_matrix_translate(&line, a[0], a[1]);
            advance = 0;
        } else if (!strcmp(op, "size") && numbers(args, a, 1)) {
            state->size = CLAMP(a[0], 0.1, 512);
        } else if (!strcmp(op, "text")) {
            cairo_save(cr);
            cairo_transform(cr, &line);
            cairo_scale(cr, 1, -1);
            cairo_set_source_rgb(cr, 0.08, 0.08, 0.08);
            cairo_select_font_face(cr, "serif", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);
            cairo_set_font_size(cr, state->size);
            char *text;
            double target = g_ascii_strtod(args, &text) * state->size / 1000;
            if (*text != ' ' || !isfinite(target)) return FALSE;
            cairo_text_extents_t extents;
            cairo_text_extents(cr, ++text, &extents);
            cairo_translate(cr, advance, 0);
            double ratio = extents.x_advance > 0 ? target / extents.x_advance : 0;
            if (ratio > 0.3 && ratio < 3) cairo_scale(cr, ratio, 1);
            else target = extents.x_advance;
            cairo_move_to(cr, 0, 0);
            cairo_show_text(cr, text);
            advance += target;
            cairo_restore(cr);
            painted = TRUE;
        } else if (!strcmp(op, "jpeg") || !strcmp(op, "fax4")) {
            if (!numbers(args, a, 4) || !image(cr, path, a, *op == 'f')) return FALSE;
            painted = TRUE;
        } else if (!strcmp(op, "move") && numbers(args, a, 2)) cairo_move_to(cr,a[0],a[1]);
        else if (!strcmp(op, "line") && numbers(args, a, 2)) cairo_line_to(cr,a[0],a[1]);
        else if (!strcmp(op, "curve") && numbers(args, a, 6)) cairo_curve_to(cr,a[0],a[1],a[2],a[3],a[4],a[5]);
        else if (!strcmp(op, "rect") && numbers(args, a, 4)) cairo_rectangle(cr,a[0],a[1],a[2],a[3]);
        else if (!strcmp(op, "close")) cairo_close_path(cr);
        else if (!strcmp(op, "discard")) cairo_new_path(cr);
        else if (!strcmp(op, "width") && numbers(args, a, 1)) cairo_set_line_width(cr,a[0]);
        else if (!strcmp(op, "fillRGB") && numbers(args, state->fill, 3)) continue;
        else if (!strcmp(op, "strokeRGB") && numbers(args, state->stroke, 3)) continue;
        else {
            gboolean both = !strcmp(op,"both") || !strcmp(op,"evenBoth");
            gboolean fill = both || !strcmp(op,"fill") || !strcmp(op,"evenFill");
            gboolean stroke = both || !strcmp(op,"stroke");
            if (!fill && !stroke) return FALSE;
            if (fill) {
                cairo_set_fill_rule(cr, *op == 'e' ? CAIRO_FILL_RULE_EVEN_ODD : CAIRO_FILL_RULE_WINDING);
                cairo_set_source_rgb(cr,state->fill[0],state->fill[1],state->fill[2]);
                cairo_fill_preserve(cr);
            }
            if (stroke) {
                cairo_set_source_rgb(cr,state->stroke[0],state->stroke[1],state->stroke[2]);
                cairo_stroke(cr);
            }
            cairo_new_path(cr);
            painted = TRUE;
        }
        if (cairo_status(cr) != CAIRO_STATUS_SUCCESS) return FALSE;
    }
    return painted && depth == 0;
}

GdkTexture *pdf_texture(const inf_page *page, const char *path, int pixels) {
    double box[4] = {0,0,612,792};
    if (page->pdf_box && !numbers(page->pdf_box, box, 4)) return NULL;
    double width = box[2]-box[0], height = box[3]-box[1];
    GdkTexture *texture = NULL;
    if (isfinite(width) && isfinite(height) && width > 0 && height > 0) {
        /* Bound both dimensions, including for unusually tall pages. */
        double scale = MIN(CLAMP(pixels, 900, 4096) / width, 8192.0 / height);
        if (isfinite(scale) && scale > 0) {
            int w = ceil(width * scale), h = ceil(height * scale);
            cairo_surface_t *surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, w, h);
            cairo_t *cr = cairo_create(surface);
            cairo_set_source_rgb(cr, 1, 1, 1);
            cairo_paint(cr);
            cairo_scale(cr, scale, -scale);
            cairo_translate(cr, -box[0], -box[3]);
            gboolean painted = paint_page(cr, page, path);
            cairo_surface_flush(surface);
            if (painted && w && h && cairo_status(cr) == CAIRO_STATUS_SUCCESS) {
                int stride = cairo_image_surface_get_stride(surface);
                GBytes *bytes = g_bytes_new_with_free_func(cairo_image_surface_get_data(surface),
                    (gsize)stride * h, (GDestroyNotify)cairo_surface_destroy, cairo_surface_reference(surface));
                texture = gdk_memory_texture_new(w, h, GDK_MEMORY_DEFAULT, bytes, stride);
                g_bytes_unref(bytes);
            }
            cairo_destroy(cr);
            cairo_surface_destroy(surface);
        }
    }
    return texture;
}

GdkTexture *djvu_texture(inf_book *book, int index) {
    size_t width, height;
    unsigned char *pixels = inf_djvu_image(book, index, &width, &height);
    if (!pixels) return NULL;
    GBytes *bytes = g_bytes_new_with_free_func(pixels, width * height * 3, inf_free, pixels);
    GdkTexture *texture = gdk_memory_texture_new(width, height, GDK_MEMORY_R8G8B8, bytes, width * 3);
    g_bytes_unref(bytes);
    return texture;
}
