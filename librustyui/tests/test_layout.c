/* SPDX-License-Identifier: MIT */
#include <librustyui/ui.h>
#include <assert.h>
#include <stdio.h>
#include <string.h>
int main(void) {
   rrui_layout_t *l = rrui_layout_new(RRUI_TUI);
   assert(l);
   const char *source = "ui.add(dict {kind:\"dialog\",id:\"server\",label:\"Server\"});"
                        "dict field = {kind:\"entry\",id:\"host\",parent:\"server\"};"
                        "field .= {width_chars = 20; max_length = 180; label = \"Host\";};"
                        "ui.add(field);"
                        "if (ui.capability(\"graphical\")) { ui.add(dict {kind:\"label\",id:\"graph\",parent:\"server\"}); }";
   if (!rrui_layout_load(l, source)) {
      fprintf(stderr, "%s\n", rrui_layout_error(l));
      return 1;
   }
   assert(rrui_layout_count(l) == 2);
   const rrui_widget_t *w = rrui_layout_find(l, "host");
   assert(w && w->width_chars == 20 && w->max_length == 180 && w->enabled && w->visible);
   assert(!strcmp(w->label, "Host"));
   assert(!rrui_layout_load(l, "ui.add(dict {kind:\"entry\",id:\"bad\",parent:\"missing\"});"));
   assert(rrui_layout_find(l, "host") == w);
   assert(!rrui_layout_load(l, "ui.add(dict {kind:\"dialog\",id:\"x\"}); ui.add(dict {kind:\"panel\",id:\"x\"});"));
   assert(rrui_layout_count(l) == 2);
   assert(!rrui_layout_load(l, "ui.add(dict {kind:\"dialog\",id:\"x\",width_chars:-1});"));
   assert(!rrui_layout_load(l, "ui.add(dict {kind:\"dialog\",id:\"x\"}); missing();"));
   assert(rrui_layout_count(l) == 2);
   assert(rrui_layout_load(l, "ui.add(dict {kind=\"dialog\";id=\"d\";layout=\"flow\";});"
                              "ui.add(dict {kind=\"slider\";id=\"s\";});"
                              "ui.add(dict {kind=\"row\";id=\"r\";parent=\"d\";});"
                              "ui.pack(\"r\",\"s\",dict {padding=1;expand=true;});"
                              "ui.set(\"s\",\"orientation\",\"vertical\");"
                              "ui.add(dict {kind=\"label\";id=\"temp\";parent=\"d\";});ui.remove(\"temp\");"));
   assert(rrui_layout_count(l) == 3);
   w = rrui_layout_at(l, 2);
   assert(!strcmp(w->id, "s") && !strcmp(w->parent, "r") && w->vertical && w->pack.padding == 1 && w->pack.expand);
   assert(rrui_layout_at(l, 0)->layout == RRUI_PACK_FLOW);
   assert(!rrui_layout_load(l, "ui.add(dict {kind=\"panel\";id=\"a\";});ui.add(dict {kind=\"row\";id=\"b\";parent=\"a\";});ui.pack(\"b\",\"a\");"));
   assert(rrui_layout_count(l) == 3);
   assert(rrui_layout_load(l,
       "widget root = ui.widget.create(dict {kind=\"dialog\";id=\"typed\";});"
       "widget row = ui.widget.create(dict {kind=\"row\";id=\"items\";parent=\"typed\";});"
       "widget field = ui.widget.create(dict {kind=\"entry\";id=\"name\";parent=\"items\";});"
       "row.pack(field,dict {expand=true;fill=true;padding=4;});"));
   assert(rrui_layout_count(l) == 3);
   w = rrui_layout_find(l, "name");
   assert(w && w->pack.expand && w->pack.fill && w->pack.padding == 4);
   assert(!strcmp(w->parent, "items"));
   rrui_layout_free(l);
   l = rrui_layout_new(RRUI_GTK3);
   assert(rrui_layout_load(l, source));
   assert(rrui_layout_count(l) == 3 && rrui_layout_find(l, "graph"));
   assert(!rrui_capability(RRUI_TUI, "spectrum"));
   rrui_layout_free(l);
   puts("PASS: shared RustyScript layout, property blocks, backend selection and atomic reload");
   return 0;
}
