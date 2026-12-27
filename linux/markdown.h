#pragma once
#include <gtk/gtk.h>
#include "inf.h"

typedef struct Markdown Markdown;
Markdown *markdown_open(const inf_book *book, const char *path, GCallback follow);
int markdown_target(Markdown *md, const char *anchor);
void markdown_close(Markdown *md);
void markdown_show(Markdown *md, GtkBox *page, const inf_page *section);
