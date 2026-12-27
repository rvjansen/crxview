#pragma once
#include <gtk/gtk.h>
#include "inf.h"

GdkTexture *pdf_texture(const inf_page *page, const char *path, int pixels);
GdkTexture *djvu_texture(inf_book *book, int index);
