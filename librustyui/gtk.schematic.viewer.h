/* SPDX-License-Identifier: MIT */
#ifndef RRUI_GTK_SCHEMATIC_VIEWER_H
#define RRUI_GTK_SCHEMATIC_VIEWER_H
#include <librustyui/gtk.schematic.h>
#include <librustyui/gtk.patchbay.editor.h>
#include <librustyui/gtk.patchbay.render.h>
#include <librustyui/patchbay.arrange.h>
#include <string.h>
#include <cairo-svg.h>
#include <pango/pangocairo.h>
/* A documentation snapshot, deliberately independent of the live editor.
 * The host provides stable node keys and persistence callbacks. */
typedef bool (*rrui_schematic_load_fn)(const char *scope,const char *id,double *x,double *y,void *user);
typedef void (*rrui_schematic_save_fn)(const char *scope,const char *id,double x,double y,void *user);
typedef unsigned (*rrui_schematic_rotation_load_fn)(const char *scope,const char *id,void *user);
typedef void (*rrui_schematic_rotation_save_fn)(const char *scope,const char *id,unsigned turns,void *user);
typedef struct {
   size_t node;
   char *peer_id;
} rrui_schematic_offpage_ref_t;
static inline void rrui_schematic_offpage_ref_free(gpointer data) {
   rrui_schematic_offpage_ref_t *ref=data;
   g_free(ref->peer_id);
   g_free(ref);
}
typedef struct {
   char *scope;
   rrui_schematic_node_t *nodes;
   rrui_schematic_spec_t *specs;
   rrui_schematic_edge_t *edges;
   rrui_patch_block_t *blocks;
   size_t count,edge_count;
   GPtrArray *offpage_refs; /* Paired trunks: labels, never executable cables. */
   rrui_schematic_save_fn save;
   rrui_schematic_rotation_save_fn save_rotation;
   void *user;
   GtkWidget *canvas;
   cairo_surface_t *drawing; /* Immutable graph-space recording, no selection/grid. */
   double prepared_text_scale; /* Invalidate cache and recalc bounds on preference change. */
   unsigned omitted;
   /* Each entry is a complete immutable layout snapshot. The cursor
    * permits undo/redo without touching the host signal graph. */
   GPtrArray *history;
   guint history_index;
   bool gesture_active;
   bool preview_without_wires;
   double *gesture_xy;
   GtkWidget *undo_button, *redo_button, *status_label, *zoom_slider;
   GtkWidget *history_popover, *history_box;
   GtkWidget *grid_checkbox, *grid_size_spin;
   void (*grid_save)(bool visible,double size,void *user);
} rrui_schematic_viewer_t;
static inline void rrui_schematic_viewer_clear_graph(rrui_schematic_viewer_t *v) {
   for (size_t i=0;i<v->count;i++) {
      rrui_schematic_node_t *n=&v->nodes[i];
      g_free((gpointer)n->id);
      g_free((gpointer)n->label);
      for (size_t j=0;j<n->socket_count;j++)
         g_free((gpointer)n->sockets[j].label);
      g_free((gpointer)n->sockets);
      g_free((gpointer)v->specs[i].symbol_ref);
      g_free((gpointer)v->specs[i].pins);
      g_free((gpointer)v->specs[i].path);
   }
   for (size_t i=0;i<v->edge_count;i++) {
      g_free((gpointer)v->edges[i].net_id);
      g_free((gpointer)v->edges[i].net_label);
   }
   g_free(v->nodes);g_free(v->specs);g_free(v->edges);g_free(v->blocks);
   if (v->offpage_refs) g_ptr_array_unref(v->offpage_refs);
   v->offpage_refs=NULL;
   v->nodes=NULL;v->specs=NULL;v->edges=NULL;v->blocks=NULL;
   v->count=v->edge_count=0;
   if (v->drawing) {
      cairo_surface_destroy(v->drawing);
      v->drawing=NULL;
   }
}
static inline void rrui_schematic_viewer_free(gpointer data) {
   rrui_schematic_viewer_t *v=data;
   rrui_schematic_viewer_clear_graph(v);
   if (v->history) g_ptr_array_unref(v->history);
   g_free(v->gesture_xy);
   if (v->history_popover) gtk_widget_destroy(v->history_popover);
   g_free(v->scope);g_free(v);
}
static inline const char *rrui_schematic_viewer_symbol(rr_gtk_graph_shape_t shape) {
   switch (shape) {
      case RR_GTK_GRAPH_SHAPE_AND: return "builtin:and";
      case RR_GTK_GRAPH_SHAPE_NAND: return "builtin:nand";
      case RR_GTK_GRAPH_SHAPE_OR: return "builtin:or";
      case RR_GTK_GRAPH_SHAPE_NOR: return "builtin:nor";
      case RR_GTK_GRAPH_SHAPE_XOR: return "builtin:xor";
      case RR_GTK_GRAPH_SHAPE_XNOR: return "builtin:xnor";
      case RR_GTK_GRAPH_SHAPE_NOT: return "builtin:not";
      default: return "builtin:box";
   }
}
static inline size_t rrui_schematic_viewer_nodes(void *user,const rrui_patch_block_t **out) {
   rrui_schematic_viewer_t *v=user;
   *out=v->blocks;
   return v->count;
}
/* Represent an off-page trunk as a labeled reference on each visible
 * endpoint. Without a verified destination page, show the stable peer ID
 * rather than guessing. No electrical junction or wire is invented. */
static inline void rrui_schematic_viewer_draw_references(cairo_t *cr,
                                                         const rrui_schematic_viewer_t *v) {
   if (!v->offpage_refs || !v->offpage_refs->len) return;
   guint *rows=g_new0(guint,v->count);
   cairo_save(cr);
   cairo_set_line_width(cr,1.);
   for (guint i=0;i<v->offpage_refs->len;i++) {
      const rrui_schematic_offpage_ref_t *ref=g_ptr_array_index(v->offpage_refs,i);
      if (ref->node>=v->count) continue;
      const rrui_shape_bounds_t b=v->nodes[ref->node].bounds;
      double x=b.x+5.,y=b.y+b.h+12.+22.*rows[ref->node]++;
      char *text=g_strdup_printf("TRUNK: %s",ref->peer_id?ref->peer_id:"?");
      PangoLayout *layout=pango_cairo_create_layout(cr);
      pango_layout_set_text(layout,text,-1);
      PangoFontDescription *font=pango_font_description_from_string("Sans 9");
      pango_font_description_set_size(font,
         (int)round(pango_font_description_get_size(font) * rrui_gtk_schematic_text_scale()));
      pango_layout_set_font_description(layout,font);
      int width=0,height=0;
      pango_layout_get_pixel_size(layout,&width,&height);
      cairo_set_source_rgb(cr,1.,1.,1.);
      cairo_rectangle(cr,x-3.,y-3.,width+7.,height+5.);
      cairo_fill_preserve(cr);
      cairo_set_source_rgb(cr,.24,.24,.24);
      cairo_stroke(cr);
      cairo_move_to(cr,x,y);
      pango_cairo_show_layout(cr,layout);
      g_object_unref(layout);
      pango_font_description_free(font);
      g_free(text);
   }
   cairo_restore(cr);
   g_free(rows);
}
/* Text measurement matches the in-block Pango drawing: grow vertically
 * for wrapped names instead of placing them outside the symbol envelope. */
static inline double rrui_schematic_viewer_block_height(const char *label,size_t sockets) {
   cairo_surface_t *surface=cairo_image_surface_create(CAIRO_FORMAT_ARGB32,1,1);
   cairo_t *cr=cairo_create(surface);
   PangoLayout *layout=pango_cairo_create_layout(cr);
   PangoFontDescription *font=pango_font_description_from_string("Sans Bold 9");
   pango_font_description_set_size(font,
      (int)round(pango_font_description_get_size(font) * rrui_gtk_schematic_text_scale()));
   pango_layout_set_font_description(layout,font);
   pango_layout_set_width(layout,96*PANGO_SCALE);
   pango_layout_set_wrap(layout,PANGO_WRAP_WORD_CHAR);
   pango_layout_set_text(layout,label?label:"",-1);
   int height=0;
   pango_layout_get_pixel_size(layout,NULL,&height);
   pango_font_description_free(font);
   g_object_unref(layout);
   cairo_destroy(cr);
   cairo_surface_destroy(surface);
   return MAX(96.,MAX(20.+10.*sockets,54.+height));
}
/* Adjust in-memory documentation bounds when font scale changes. Wire
 * terminals resolve from the same rectangle, so this does not alter saved
 * positions, graph routing, or undo history. */
static inline void rrui_schematic_viewer_scale_sync(rrui_schematic_viewer_t *v) {
   const double scale = rrui_gtk_schematic_text_scale();
   if (fabs(v->prepared_text_scale - scale) < .001) {
      return;
   }
   v->prepared_text_scale = scale;
   for (size_t i = 0; i < v->count; i++) {
      const double height = rrui_schematic_viewer_block_height(
         v->nodes[i].label, v->nodes[i].socket_count);
      v->nodes[i].bounds.h = height;
      v->blocks[i].height = height;
   }
   if (v->drawing) {
      cairo_surface_destroy(v->drawing);
      v->drawing = NULL;
   }
}
/* Cache the complete vector drawing, including computed routes. Zoom,
 * panning, grid toggles, selection and export reuse the same recording.
 * Geometry or typography changes discard it. */
static inline cairo_surface_t *rrui_schematic_viewer_record(rrui_schematic_viewer_t *v) {
   rrui_schematic_viewer_scale_sync(v);
   if (!v->drawing) {
      v->drawing=cairo_recording_surface_create(CAIRO_CONTENT_COLOR_ALPHA,NULL);
      cairo_t *cr=cairo_create(v->drawing);
      rrui_gtk_schematic_draw(cr,v->nodes,v->count,
         v->preview_without_wires?NULL:v->edges,
         v->preview_without_wires?0:v->edge_count,true);
      rrui_schematic_viewer_draw_references(cr,v);
      cairo_destroy(cr);
   }
   return v->drawing;
}
static inline void rrui_schematic_viewer_draw(cairo_t *cr,const rrui_patch_view_t *view,void *user) {
   rrui_schematic_viewer_t *v=user;
   rrui_schematic_viewer_scale_sync(v);
   rrui_gtk_patch_editor_t *e=rrui_gtk_patch_editor_get(v->canvas);
   cairo_save(cr);
   /* Drawing the cached unbounded recording surface into a translated
    * X11/GTK window can leave speckled stale tiles after panning. Replay
    * through the current device-space clip directly instead. Keep the
    * recording surface for vector SVG export only. */
   rrui_gtk_schematic_draw(cr,v->nodes,v->count,
      v->preview_without_wires?NULL:v->edges,
      v->preview_without_wires?0:v->edge_count,true);
   rrui_schematic_viewer_draw_references(cr,v);
   cairo_set_source_rgb(cr,.16,.45,.70);
   cairo_set_line_width(cr,1.4/fmax(.1,view->zoom));
   const double dash[]={3./fmax(.1,view->zoom),3./fmax(.1,view->zoom)};
   cairo_set_dash(cr,dash,2,0.);
   for (size_t i=0;e && i<v->count;i++) {
      if (!rrui_patch_selection_has(&e->selection,v->nodes[i].id)) continue;
      rrui_shape_bounds_t b=v->nodes[i].bounds;
      cairo_rectangle(cr,b.x-3.,b.y-3.,b.w+6.,b.h+6.);
      cairo_stroke(cr);
   }
   cairo_restore(cr);
}
/* Identical vector output for saving and copying. The clipboard provides
 * image/svg+xml for vector applications and UTF-8 source for text editors. */
static cairo_status_t rrui_schematic_svg_write(void *closure,const unsigned char *bytes,unsigned length) {
   g_string_append_len((GString *)closure,(const char *)bytes,length);
   return CAIRO_STATUS_SUCCESS;
}
static inline cairo_status_t rrui_schematic_viewer_svg(rrui_schematic_viewer_t *v,
                                                       const char *path,GString *xml) {
   cairo_surface_t *drawing=rrui_schematic_viewer_record(v);
   double x,y,w,h;
   cairo_recording_surface_ink_extents(drawing,&x,&y,&w,&h);
   cairo_surface_t *svg=path?
      cairo_svg_surface_create(path,fmax(1.,w)+48.,fmax(1.,h)+80.):
      cairo_svg_surface_create_for_stream(rrui_schematic_svg_write,xml,
                                         fmax(1.,w)+48.,fmax(1.,h)+80.);
   cairo_t *cr=cairo_create(svg);
   cairo_set_source_rgb(cr,1.,1.,1.);
   cairo_paint(cr);
   cairo_translate(cr,24.-x,24.-y);
   cairo_set_source_surface(cr,drawing,0.,0.);
   cairo_paint(cr);
   cairo_set_source_rgb(cr,.2,.2,.2);
   cairo_select_font_face(cr,"Sans",CAIRO_FONT_SLANT_NORMAL,CAIRO_FONT_WEIGHT_NORMAL);
   cairo_set_font_size(cr,10.);
   cairo_move_to(cr,x,y+h+20.);
   char *note=g_strdup_printf("Documentation snapshot; %u unsupported connections omitted.",v->omitted);
   cairo_show_text(cr,note);
   g_free(note);
   cairo_status_t status=cairo_status(cr);
   cairo_destroy(cr);
   cairo_surface_finish(svg);
   if (status==CAIRO_STATUS_SUCCESS) status=cairo_surface_status(svg);
   cairo_surface_destroy(svg);
   return status;
}
static inline void rrui_schematic_viewer_error(GtkWidget *button,const char *action,
                                                 cairo_status_t status) {
   GtkWidget *top=gtk_widget_get_toplevel(button);
   GtkWidget *error=gtk_message_dialog_new(GTK_IS_WINDOW(top)?GTK_WINDOW(top):NULL,
      GTK_DIALOG_MODAL,GTK_MESSAGE_ERROR,GTK_BUTTONS_CLOSE,
      "%s failed: %s",action,cairo_status_to_string(status));
   gtk_dialog_run(GTK_DIALOG(error));
   gtk_widget_destroy(error);
}
static inline void rrui_schematic_clipboard_get(GtkClipboard *clipboard,
      GtkSelectionData *selection,guint info,gpointer data) {
   (void)clipboard;
   const char *svg=data;
   if (info==0)
      gtk_selection_data_set(selection,gdk_atom_intern_static_string("image/svg+xml"),
                             8,(const guchar *)svg,strlen(svg));
   else gtk_selection_data_set_text(selection,svg,-1);
}
static inline void rrui_schematic_clipboard_clear(GtkClipboard *clipboard,gpointer data) {
   (void)clipboard;
   g_free(data);
}
static inline void rrui_schematic_viewer_copy(GtkButton *button,gpointer user) {
   rrui_schematic_viewer_t *v=user;
   GString *xml=g_string_new(NULL);
   cairo_status_t status=rrui_schematic_viewer_svg(v,NULL,xml);
   if (status!=CAIRO_STATUS_SUCCESS) {
      rrui_schematic_viewer_error(GTK_WIDGET(button),"Copy SVG",status);
      g_string_free(xml,TRUE);
      return;
   }
   static GtkTargetEntry targets[]={
      {"image/svg+xml",0,0},{"UTF8_STRING",0,1},
      {"text/plain;charset=utf-8",0,1},{"text/plain",0,1}
   };
   GtkClipboard *clipboard=gtk_clipboard_get(GDK_SELECTION_CLIPBOARD);
   char *contents=g_string_free(xml,FALSE);
   if (!gtk_clipboard_set_with_data(clipboard,targets,G_N_ELEMENTS(targets),
                                   rrui_schematic_clipboard_get,
                                   rrui_schematic_clipboard_clear,contents)) {
      g_free(contents);
      return;
   }
   if (v->status_label) gtk_label_set_text(GTK_LABEL(v->status_label),"SVG copied to clipboard");
}
static inline void rrui_schematic_viewer_export(GtkButton *button,gpointer user) {
   rrui_schematic_viewer_t *v=user;
   GtkWidget *top=gtk_widget_get_toplevel(GTK_WIDGET(button));
   GtkWidget *dialog=gtk_file_chooser_dialog_new("Export schematic SVG",
      GTK_IS_WINDOW(top)?GTK_WINDOW(top):NULL,
      GTK_FILE_CHOOSER_ACTION_SAVE,"Cancel",GTK_RESPONSE_CANCEL,"Export",GTK_RESPONSE_ACCEPT,NULL);
   gtk_file_chooser_set_do_overwrite_confirmation(GTK_FILE_CHOOSER(dialog),TRUE);
   gtk_file_chooser_set_current_name(GTK_FILE_CHOOSER(dialog),"schematic.svg");
   if (gtk_dialog_run(GTK_DIALOG(dialog))==GTK_RESPONSE_ACCEPT) {
      char *path=gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(dialog));
      if (path) {
         cairo_status_t status=rrui_schematic_viewer_svg(v,path,NULL);
         if (status!=CAIRO_STATUS_SUCCESS)
            rrui_schematic_viewer_error(GTK_WIDGET(button),"SVG export",status);
         else if (v->status_label) gtk_label_set_text(GTK_LABEL(v->status_label),"SVG exported");
         g_free(path);
      }
   }
   gtk_widget_destroy(dialog);
}
static inline rrui_patch_target_t rrui_schematic_viewer_hit(double x,double y,const char **id,void *user) {
   rrui_schematic_viewer_t *v=user;
   for (size_t i=v->count;i>0;i--) {
      const rrui_patch_block_t *b=&v->blocks[i-1];
      if (x>=b->x && x<=b->x+b->width && y>=b->y && y<=b->y+b->height) {
         *id=b->id;
         return RRUI_PATCH_BLOCK;
      }
   }
   return RRUI_PATCH_EMPTY;
}
/* History stores x,y,rotation per block. Stable IDs and topology do
 * not change during this documentation snapshot. */
static inline double *rrui_schematic_layout_capture(const rrui_schematic_viewer_t *v) {
   double *snapshot=g_new(double,MAX((size_t)1,3*v->count));
   for (size_t i=0;i<v->count;i++) {
      snapshot[3*i]=v->blocks[i].x;
      snapshot[3*i+1]=v->blocks[i].y;
      snapshot[3*i+2]=(double)v->nodes[i].quarter_turns;
   }
   return snapshot;
}
static inline void rrui_schematic_history_buttons(rrui_schematic_viewer_t *v) {
   if (v->undo_button) gtk_widget_set_sensitive(v->undo_button,v->history_index>0);
   if (v->redo_button) gtk_widget_set_sensitive(v->redo_button,
      v->history && v->history_index+1<v->history->len);
}
static inline void rrui_schematic_layout_commit(rrui_schematic_viewer_t *v) {
   double *next=rrui_schematic_layout_capture(v);
   if (!v->history) v->history=g_ptr_array_new_with_free_func(g_free);
   if (v->history->len) {
      double *previous=g_ptr_array_index(v->history,v->history_index);
      if (!memcmp(previous,next,3*v->count*sizeof(double))) {
         g_free(next);
         return;
      }
   }
   while (v->history->len>v->history_index+1)
      g_ptr_array_remove_index(v->history,v->history->len-1);
   g_ptr_array_add(v->history,next);
   v->history_index=v->history->len-1;
   if (v->history->len>40) {
      g_ptr_array_remove_index(v->history,0);
      v->history_index--;
   }
   rrui_schematic_history_buttons(v);
}
static inline void rrui_schematic_layout_apply(rrui_schematic_viewer_t *v,const double *values) {
   bool changed=false;
   for (size_t i=0;i<v->count;i++) {
      double x=values[3*i],y=values[3*i+1];
      unsigned rotation=(unsigned)values[3*i+2]%4;
      if (v->blocks[i].x==x && v->blocks[i].y==y &&
          v->nodes[i].quarter_turns==rotation) continue;
      bool position_changed=v->blocks[i].x!=x || v->blocks[i].y!=y;
      bool rotation_changed=v->nodes[i].quarter_turns!=rotation;
      v->blocks[i].x=v->nodes[i].bounds.x=x;
      v->blocks[i].y=v->nodes[i].bounds.y=y;
      v->nodes[i].quarter_turns=rotation;
      if (position_changed && v->save)
         v->save(v->scope,v->blocks[i].id,x,y,v->user);
      if (rotation_changed && v->save_rotation)
         v->save_rotation(v->scope,v->blocks[i].id,rotation,v->user);
      changed=true;
   }
   if (changed && v->drawing) {
      cairo_surface_destroy(v->drawing);
      v->drawing=NULL;
   }
   if (changed) rrui_gtk_patch_editor_redraw(rrui_gtk_patch_editor_get(v->canvas));
}
/* Schematic-only arrangement changes saved x/y, never topology, PCM or
 * rotations. Reuse the same toolkit-neutral algorithm as Routing/Rackbay.
 * Selection, history, hit coordinates and persistence stay synchronized. */
static inline bool rrui_schematic_viewer_arrange(rrui_schematic_viewer_t *v,
                                                  rrui_patch_arrange_action_t action) {
   if (!v || !v->canvas || v->gesture_active || v->count < 2)
      return false;
   rrui_gtk_patch_editor_t *editor=rrui_gtk_patch_editor_get(v->canvas);
   if (!editor) return false;
   rrui_patch_arrange_box_t *boxes=g_new(rrui_patch_arrange_box_t,v->count);
   size_t *indexes=g_new(size_t,v->count);
   size_t selected=0;
   for (size_t i=0;i<v->count;i++) {
      if (!rrui_patch_selection_has(&editor->selection,v->blocks[i].id))
         continue;
      indexes[selected]=i;
      boxes[selected++]=(rrui_patch_arrange_box_t){
         v->blocks[i].x,v->blocks[i].y,v->blocks[i].width,v->blocks[i].height};
   }
   bool changed=false;
   if (selected>=2 &&
       rrui_patch_arrange(boxes,selected,action,20.)) {
      double *positions=rrui_schematic_layout_capture(v);
      for (size_t j=0;j<selected;j++) {
         size_t i=indexes[j];
         if (fabs(positions[3*i]-boxes[j].x)>.001 ||
             fabs(positions[3*i+1]-boxes[j].y)>.001) {
            positions[3*i]=MAX(0.,boxes[j].x);
            positions[3*i+1]=MAX(0.,boxes[j].y);
            changed=true;
         }
      }
      if (changed) {
         rrui_schematic_layout_apply(v,positions);
         rrui_schematic_layout_commit(v);
      }
      g_free(positions);
   }
   g_free(boxes);
   g_free(indexes);
   return changed;
}
static inline void rrui_schematic_viewer_arrange_activate(GtkMenuItem *item,gpointer user) {
   rrui_schematic_viewer_t *v=user;
   rrui_schematic_viewer_arrange(v,(rrui_patch_arrange_action_t)
      GPOINTER_TO_INT(g_object_get_data(G_OBJECT(item),"rrui-arrange-action")));
}
/* Separate constructor so embedded and detached schematic toolbars can
 * share one menu while resolving the live viewer from their own callbacks. */
static inline GtkWidget *rrui_schematic_viewer_arrange_menu(GCallback on_action,
                                                            gpointer user) {
   static const char *labels[]={"Align Left","Align Right","Align Top","Align Bottom",
      "Align Horizontal Centers","Align Vertical Centers",
      "Distribute Horizontally","Distribute Vertically",
      "Pack Horizontally","Pack Vertically"};
   GtkWidget *button=gtk_menu_button_new();
   gtk_button_set_label(GTK_BUTTON(button),"Align / Distribute");
   gtk_widget_set_tooltip_text(button,"Align or distribute selected schematic symbols (layout only)");
   GtkWidget *menu=gtk_menu_new();
   for (guint i=0;i<G_N_ELEMENTS(labels);i++) {
      GtkWidget *item=gtk_menu_item_new_with_label(labels[i]);
      g_object_set_data(G_OBJECT(item),"rrui-arrange-action",GINT_TO_POINTER(i));
      g_signal_connect(item,"activate",on_action,user);
      gtk_menu_shell_append(GTK_MENU_SHELL(menu),item);
   }
   gtk_widget_show_all(menu);
   gtk_menu_button_set_popup(GTK_MENU_BUTTON(button),menu);
   return button;
}
static inline bool rrui_schematic_viewer_history_step(rrui_schematic_viewer_t *v,bool undo) {
   if (!v->history || v->gesture_active) return false;
   if (undo && v->history_index) v->history_index--;
   else if (!undo && v->history_index+1<v->history->len) v->history_index++;
   else return false;
   rrui_schematic_layout_apply(v,g_ptr_array_index(v->history,v->history_index));
   rrui_schematic_history_buttons(v);
   return true;
}
static inline bool rrui_schematic_viewer_undo(void *user) {
   return rrui_schematic_viewer_history_step(user,true);
}
static inline bool rrui_schematic_viewer_redo(void *user) {
   return rrui_schematic_viewer_history_step(user,false);
}
static inline void rrui_schematic_viewer_history_action(GtkButton *button,gpointer user) {
   rrui_schematic_viewer_t *v=user;
   rrui_schematic_viewer_history_step(v,GTK_WIDGET(button)==v->undo_button);
}
static inline void rrui_schematic_viewer_history_pick(GtkButton *button,gpointer user) {
   rrui_schematic_viewer_t *v=user;
   guint index=GPOINTER_TO_UINT(g_object_get_data(G_OBJECT(button),"rrui-history-index"));
   if (!v->history || index>=v->history->len || v->gesture_active) return;
   v->history_index=index;
   rrui_schematic_layout_apply(v,g_ptr_array_index(v->history,index));
   rrui_schematic_history_buttons(v);
   if (v->history_popover) gtk_popover_popdown(GTK_POPOVER(v->history_popover));
}
static inline void rrui_schematic_viewer_history_show(GtkButton *button,gpointer user) {
   rrui_schematic_viewer_t *v=user;
   if (v->history_popover) gtk_widget_destroy(v->history_popover);
   v->history_popover=gtk_popover_new(GTK_WIDGET(button));
   g_object_add_weak_pointer(G_OBJECT(v->history_popover),(gpointer *)&v->history_popover);
   GtkWidget *scroll=gtk_scrolled_window_new(NULL,NULL);
   gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll),
      GTK_POLICY_NEVER,GTK_POLICY_AUTOMATIC);
   gtk_widget_set_size_request(scroll,230,MIN(320,50+(int)(v->history?v->history->len:0)*32));
   GtkWidget *items=gtk_box_new(GTK_ORIENTATION_VERTICAL,2);
   for (guint i=0;v->history && i<v->history->len;i++) {
      char *label=g_strdup_printf("%s Layout %u%s",i==v->history_index?"●":"  ",
                                  i+1,i==0?" (initial)":"");
      GtkWidget *choice=gtk_button_new_with_label(label);
      g_free(label);
      g_object_set_data(G_OBJECT(choice),"rrui-history-index",GUINT_TO_POINTER(i));
      g_signal_connect(choice,"clicked",G_CALLBACK(rrui_schematic_viewer_history_pick),v);
      gtk_box_pack_start(GTK_BOX(items),choice,FALSE,FALSE,0);
   }
   gtk_container_add(GTK_CONTAINER(scroll),items);
   gtk_container_add(GTK_CONTAINER(v->history_popover),scroll);
   gtk_widget_show_all(v->history_popover);
   gtk_popover_popup(GTK_POPOVER(v->history_popover));
}
static inline void rrui_schematic_viewer_layout_begin(void *user) {
   rrui_schematic_viewer_t *v=user;
   if (v->gesture_active) return;
   v->gesture_active=true;
   v->gesture_xy=rrui_schematic_layout_capture(v);
}
static inline void rrui_schematic_viewer_layout_end(bool moved,void *user) {
   rrui_schematic_viewer_t *v=user;
   if (!v->gesture_active) return;
   v->gesture_active=false;
   if (v->preview_without_wires) {
      v->preview_without_wires=false;
      if (v->drawing) {
         cairo_surface_destroy(v->drawing);
         v->drawing=NULL;
      }
      rrui_gtk_patch_editor_redraw(rrui_gtk_patch_editor_get(v->canvas));
   }
   if (moved && v->gesture_xy) {
      for (size_t i=0;i<v->count;i++) {
         if (v->blocks[i].x!=v->gesture_xy[3*i] ||
             v->blocks[i].y!=v->gesture_xy[3*i+1]) {
            if (v->save) v->save(v->scope,v->blocks[i].id,v->blocks[i].x,
                                v->blocks[i].y,v->user);
         }
      }
      rrui_schematic_layout_commit(v);
   }
   g_clear_pointer(&v->gesture_xy,g_free);
}
static inline void rrui_schematic_viewer_rotate(void *user) {
   rrui_schematic_viewer_t *v=user;
   rrui_gtk_patch_editor_t *e=rrui_gtk_patch_editor_get(v->canvas);
   if (!e || v->gesture_active) return;
   bool changed=false;
   for (size_t i=0;i<v->count;i++) {
      if (!rrui_patch_selection_has(&e->selection,v->nodes[i].id)) continue;
      v->nodes[i].quarter_turns=(v->nodes[i].quarter_turns+1)%4;
      if (v->save_rotation)
         v->save_rotation(v->scope,v->nodes[i].id,v->nodes[i].quarter_turns,v->user);
      changed=true;
   }
   if (!changed) return;
   if (v->drawing) {
      cairo_surface_destroy(v->drawing);
      v->drawing=NULL;
   }
   rrui_schematic_layout_commit(v);
   rrui_gtk_patch_editor_redraw(e);
}
static inline bool rrui_schematic_viewer_move_group(const rrui_patch_block_t *blocks,size_t count,void *user) {
   rrui_schematic_viewer_t *v=user;
   for (size_t i=0;i<count;i++) {
      if (!blocks[i].id || !isfinite(blocks[i].x) || !isfinite(blocks[i].y)) return false;
      bool found=false;
      for (size_t j=0;j<v->count;j++) {
         if (!strcmp(blocks[i].id,v->blocks[j].id)) {
            found=true;
            break;
         }
      }
      if (!found) return false;
   }
   for (size_t i=0;i<count;i++) {
      for (size_t j=0;j<v->count;j++) {
         if (strcmp(blocks[i].id,v->blocks[j].id)) continue;
         if (v->blocks[j].x==blocks[i].x && v->blocks[j].y==blocks[i].y) break;
         /* Wires disappear only during an actual move; they are restored
          * on release once the final positions are known. */
         v->preview_without_wires=v->gesture_active;
         if (v->drawing) {
            cairo_surface_destroy(v->drawing);
            v->drawing=NULL;
         }
         v->blocks[j].x=v->nodes[j].bounds.x=blocks[i].x;
         v->blocks[j].y=v->nodes[j].bounds.y=blocks[i].y;
         /* Transient drag preview: persistence occurs at release. */
         break;
      }
   }
   return true;
}
static inline bool rrui_schematic_viewer_mode(rrui_gtk_patch_view_kind_t kind,void *user) {
   (void)user;
   return kind==RRUI_VIEW_SCHEMATIC;
}
static inline void rrui_schematic_viewer_grid(GtkToggleButton *button,gpointer user) {
   rrui_schematic_viewer_t *v=user;
   rrui_gtk_patch_editor_t *e=rrui_gtk_patch_editor_get(v->canvas);
   if (!e) return;
   rrui_gtk_patch_editor_set_grid(e,gtk_toggle_button_get_active(button));
   if (v->grid_save) v->grid_save(e->grid_visible[RRUI_VIEW_SCHEMATIC],e->view.grid,v->user);
}
static inline void rrui_schematic_viewer_grid_size(GtkSpinButton *spin,gpointer user) {
   rrui_schematic_viewer_t *v=user;
   rrui_gtk_patch_editor_t *e=rrui_gtk_patch_editor_get(v->canvas);
   if (!e) return;
   e->view.grid=gtk_spin_button_get_value(spin);
   rrui_gtk_patch_editor_redraw(e);
   if (v->grid_save) v->grid_save(e->grid_visible[RRUI_VIEW_SCHEMATIC],e->view.grid,v->user);
}
static inline void rrui_schematic_viewer_grid_configure(rrui_schematic_viewer_t *v,
                                                        bool show,double step) {
   if (!v || !v->canvas) return;
   rrui_gtk_patch_editor_t *e=rrui_gtk_patch_editor_get(v->canvas);
   if (!e) return;
   step=CLAMP(step,8.,128.);
   rrui_gtk_patch_editor_set_grid(e,show);
   e->view.grid=step;
   if (v->grid_checkbox) {
      g_signal_handlers_block_by_func(v->grid_checkbox,G_CALLBACK(rrui_schematic_viewer_grid),v);
      gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(v->grid_checkbox),show);
      g_signal_handlers_unblock_by_func(v->grid_checkbox,G_CALLBACK(rrui_schematic_viewer_grid),v);
   }
   if (v->grid_size_spin) {
      g_signal_handlers_block_by_func(v->grid_size_spin,G_CALLBACK(rrui_schematic_viewer_grid_size),v);
      gtk_spin_button_set_value(GTK_SPIN_BUTTON(v->grid_size_spin),step);
      g_signal_handlers_unblock_by_func(v->grid_size_spin,G_CALLBACK(rrui_schematic_viewer_grid_size),v);
   }
   rrui_gtk_patch_editor_redraw(e);
}
static inline void rrui_schematic_viewer_grid_bind(rrui_schematic_viewer_t *v,
  bool show,double step,void (*save)(bool visible,double size,void *user)) {
   rrui_schematic_viewer_grid_configure(v,show,step);
   if (v) v->grid_save=save;
}
static inline void rrui_schematic_viewer_snap(GtkToggleButton *button,gpointer user) {
   rrui_schematic_viewer_t *v=user;
   rrui_gtk_patch_editor_t *e=rrui_gtk_patch_editor_get(v->canvas);
   if (e) e->view.snap=gtk_toggle_button_get_active(button);
}
/* The standalone window and in-tab viewer share the Routing zoom strip. */
static inline void rrui_schematic_viewer_zoom_set(rrui_schematic_viewer_t *v,double value) {
   rrui_gtk_patch_editor_t *e=rrui_gtk_patch_editor_get(v->canvas);
   if (!e) return;
   value=rrui_gtk_patch_zoom_clamp(value);
   double x=gtk_widget_get_allocated_width(v->canvas)/2.;
   double y=gtk_widget_get_allocated_height(v->canvas)/2.;
   rrui_patch_zoom_at(&e->view,value/e->view.zoom,x,y);
   if (v->zoom_slider) {
      g_signal_handlers_block_matched(v->zoom_slider,G_SIGNAL_MATCH_DATA,0,0,NULL,NULL,v);
      gtk_range_set_value(GTK_RANGE(v->zoom_slider),e->view.zoom);
      g_signal_handlers_unblock_matched(v->zoom_slider,G_SIGNAL_MATCH_DATA,0,0,NULL,NULL,v);
   }
   rrui_gtk_patch_editor_redraw(e);
}
static inline void rrui_schematic_viewer_zoom_changed(GtkRange *range,gpointer user) {
   rrui_schematic_viewer_zoom_set(user,gtk_range_get_value(range));
}
/* Keep the shared zoom slider in sync with Ctrl+wheel and context-menu zoom. */
static inline gboolean rrui_schematic_viewer_zoom_sync(GtkWidget *canvas,
                                                       cairo_t *cr,gpointer user) {
   (void)cr;
   rrui_schematic_viewer_t *v=user;
   rrui_gtk_patch_editor_t *e=rrui_gtk_patch_editor_get(canvas);
   if (v->zoom_slider && e &&
       fabs(gtk_range_get_value(GTK_RANGE(v->zoom_slider))-e->view.zoom)>.005) {
      g_signal_handlers_block_by_func(v->zoom_slider,
          G_CALLBACK(rrui_schematic_viewer_zoom_changed),v);
      gtk_range_set_value(GTK_RANGE(v->zoom_slider),e->view.zoom);
      g_signal_handlers_unblock_by_func(v->zoom_slider,
          G_CALLBACK(rrui_schematic_viewer_zoom_changed),v);
   }
   return FALSE;
}
static inline void rrui_schematic_viewer_zoom_step(GtkButton *button,gpointer direction) {
   rrui_schematic_viewer_t *v=g_object_get_data(G_OBJECT(button),"rrui-schematic-viewer");
   if (!v || !v->canvas) return;
   rrui_gtk_patch_editor_t *e=rrui_gtk_patch_editor_get(v->canvas);
   rrui_schematic_viewer_zoom_set(v,rrui_gtk_patch_zoom_step(e->view.zoom,GPOINTER_TO_INT(direction)));
}
static inline void rrui_schematic_viewer_zoom_reset(GtkButton *button,gpointer user) {
   (void)button;
   rrui_schematic_viewer_zoom_set(user,1.);
}
/* Translate exact socket indices or legacy typed lane ordinals, never captions. */
static inline unsigned rrui_schematic_viewer_port(const rr_gtk_graph_node_t *n,
   const rr_gtk_graph_edge_t *e,bool output) {
   bool exact=e->exact_ports || (output?e->exact_from:e->exact_to);
   if (exact) {
      unsigned i=output?e->from_port:e->to_port;
      if (!n->ports || i>=n->port_count || n->ports[i].output!=output) return 0;
      return n->ports[i].socket_id ? n->ports[i].socket_id : i+1;
   }
   rr_gtk_graph_signal_t signal=e->kind==RR_GTK_GRAPH_NUMBER?RR_GTK_GRAPH_SIGNAL_NUMBER:
      (e->kind==RR_GTK_GRAPH_CONTROL||e->kind==RR_GTK_GRAPH_COS)?RR_GTK_GRAPH_SIGNAL_BOOLEAN:RR_GTK_GRAPH_SIGNAL_AUDIO;
   unsigned ordinal=e->kind==RR_GTK_GRAPH_NUMBER&&!output?e->control_pin:
      (output?e->src_pin:e->dst_pin)==RR_GTK_GRAPH_PIN_RIGHT;
   if (!n->ports || !n->port_count) {
      if (signal!=RR_GTK_GRAPH_SIGNAL_AUDIO) return 0;
      return (output?3u:1u)+ordinal;
   }
   const rr_gtk_graph_port_t *p=rr_gtk_graph_find_port(n->ports,n->port_count,output,signal,ordinal);
   if (!p) p=rr_gtk_graph_find_port(n->ports,n->port_count,output,signal,0);
   return p?(p->socket_id?p->socket_id:(unsigned)(p-n->ports)+1):0;
}
/* Fast state-only refresh: keep layout history and vector routing cache
 * when the graph is structurally unchanged. Changes to labels or wire
 * readiness repaint the recording without resetting the undo stack.
 * Reordering still falls through to the full rebuild keyed by stable IDs. */
static inline bool rrui_schematic_viewer_update_if_same(rrui_schematic_viewer_t *v,
   const rr_gtk_graph_node_t *nodes,const char *const *ids,size_t count,
   const rr_gtk_graph_edge_t *edges,size_t edge_count) {
   size_t visible=0;
   bool repaint=false;
   if (fabs(v->prepared_text_scale - rrui_gtk_schematic_text_scale()) > .001) {
      rrui_schematic_viewer_scale_sync(v);
      repaint=true;
   }
   for (size_t i=0;i<count;i++) {
      const rr_gtk_graph_node_t *src=&nodes[i];
      if (src->hidden || src->ports_only || !ids[i] || !*ids[i]) continue;
      /* A malformed plugin descriptor must not drive an unbounded socket
       * walk during a live schematic refresh. Rebuild safely instead. */
      if (src->port_count>64) return false;
      if (visible>=v->count || strcmp(v->nodes[visible].id,ids[i])) return false;
      rrui_schematic_node_t *dst=&v->nodes[visible++];
      size_t ports=src->ports&&src->port_count?src->port_count:4;
      if (dst->socket_count!=ports) return false;
      const char *symbol=src->schematic && src->schematic->symbol_ref &&
         *src->schematic->symbol_ref?src->schematic->symbol_ref:
         rrui_schematic_viewer_symbol(src->shape);
      if (!dst->spec || g_strcmp0(dst->spec->symbol_ref,symbol)) return false;
      size_t pins=src->schematic && src->schematic->pins?src->schematic->pin_count:0;
      if (pins!=dst->spec->pin_count) return false;
      if (pins && memcmp(src->schematic->pins,dst->spec->pins,
          pins*sizeof(*src->schematic->pins))) return false;
      size_t paths=src->schematic && src->schematic->path &&
         src->schematic->path_count<=512?src->schematic->path_count:0;
      if (paths!=dst->spec->path_count) return false;
      if (paths && memcmp(src->schematic->path,dst->spec->path,
          paths*sizeof(*src->schematic->path))) return false;
      for (size_t k=0;k<ports;k++) {
         unsigned id=src->ports&&src->port_count&&src->ports[k].socket_id?
            src->ports[k].socket_id:(unsigned)(k+1);
         rrui_pin_direction_t direction=src->ports&&src->port_count?
            (src->ports[k].output?RRUI_PIN_OUTPUT:RRUI_PIN_INPUT):
            (k>=2?RRUI_PIN_OUTPUT:RRUI_PIN_INPUT);
         unsigned signal=src->ports&&src->port_count?
            src->ports[k].signal+1:RR_GTK_GRAPH_SIGNAL_AUDIO+1;
         if (dst->sockets[k].socket_id!=id ||
             dst->sockets[k].direction!=direction ||
             dst->sockets[k].signal_type!=signal) return false;
      }
   }
   if (visible!=v->count) return false;
   size_t expected=0;
   for (size_t i=0;i<edge_count;i++) {
      const rr_gtk_graph_edge_t *e=&edges[i];
      if (e->trunk_pair || e->from>=count || e->to>=count ||
          nodes[e->from].hidden || nodes[e->to].hidden ||
          nodes[e->from].ports_only || nodes[e->to].ports_only ||
          !ids[e->from] || !ids[e->to] ||
          !*ids[e->from] || !*ids[e->to]) continue;
      unsigned a=rrui_schematic_viewer_port(&nodes[e->from],e,true);
      unsigned b=rrui_schematic_viewer_port(&nodes[e->to],e,false);
      if (!a || !b) continue;
      if (expected>=v->edge_count) return false;
      rrui_schematic_edge_t *edge=&v->edges[expected++];
      /* Live topology changes may invalidate an earlier projection's
       * endpoint indices. Rebuild rather than dereferencing stale nodes. */
      if (edge->source>=v->count || edge->target>=v->count) return false;
      if (strcmp(v->nodes[edge->source].id,ids[e->from]) ||
          strcmp(v->nodes[edge->target].id,ids[e->to]) ||
          edge->source_socket!=a || edge->target_socket!=b) return false;
   }
   if (expected!=v->edge_count) return false;
   guint ref_index=0;
   for (size_t i=0;i<edge_count;i++) {
      const rr_gtk_graph_edge_t *e=&edges[i];
      if (!e->trunk_pair || e->from>=count || e->to>=count) continue;
      const unsigned endpoints[]={e->from,e->to};
      const unsigned peers[]={e->to,e->from};
      for (unsigned side=0;side<2;side++) {
         unsigned source=endpoints[side],peer=peers[side];
         if (nodes[source].hidden || nodes[source].ports_only ||
             !ids[source] || !*ids[source] || !ids[peer] || !*ids[peer]) continue;
         if (!v->offpage_refs || ref_index>=v->offpage_refs->len) return false;
         const rrui_schematic_offpage_ref_t *ref=g_ptr_array_index(v->offpage_refs,ref_index++);
         if (ref->node>=v->count || strcmp(v->nodes[ref->node].id,ids[source]) ||
             strcmp(ref->peer_id,ids[peer])) return false;
      }
   }
   if (ref_index!=(v->offpage_refs?v->offpage_refs->len:0)) return false;
   visible=0;
   for (size_t i=0;i<count;i++) {
      const rr_gtk_graph_node_t *src=&nodes[i];
      if (src->hidden || src->ports_only || !ids[i] || !*ids[i]) continue;
      rrui_schematic_node_t *dst=&v->nodes[visible++];
      const char *title=src->title?src->title:ids[i];
      if (g_strcmp0(dst->label,title)) {
         g_free((gpointer)dst->label);
         dst->label=g_strdup(title);
         double height=rrui_schematic_viewer_block_height(title,dst->socket_count);
         dst->bounds.h=height;
         v->blocks[visible-1].height=height;
         repaint=true;
      }
      for (size_t k=0;k<dst->socket_count;k++) {
         const char *label=src->ports&&src->port_count?
            src->ports[k].name:((k%2)?"R":"L");
         if (!g_strcmp0(dst->sockets[k].label,label)) continue;
         g_free((gpointer)dst->sockets[k].label);
         ((rrui_schematic_socket_t *)dst->sockets)[k].label=g_strdup(label);
         repaint=true;
      }
   }
   expected=0;
   for (size_t i=0;i<edge_count;i++) {
      const rr_gtk_graph_edge_t *e=&edges[i];
      if (e->trunk_pair || e->from>=count || e->to>=count ||
          nodes[e->from].hidden || nodes[e->to].hidden ||
          nodes[e->from].ports_only || nodes[e->to].ports_only ||
          !ids[e->from] || !ids[e->to] ||
          !*ids[e->from] || !*ids[e->to]) continue;
      unsigned a=rrui_schematic_viewer_port(&nodes[e->from],e,true);
      unsigned b=rrui_schematic_viewer_port(&nodes[e->to],e,false);
      if (!a || !b) continue;
      rrui_schematic_edge_t *link=&v->edges[expected++];
      bool inactive=e->pending||nodes[e->from].stale||nodes[e->to].stale||
         nodes[e->from].failed||nodes[e->to].failed;
      if (link->inactive!=inactive) {
         link->inactive=inactive;
         repaint=true;
      }
      const rrui_schematic_node_t *sender=&v->nodes[link->source];
      const char *label=NULL;
      for (size_t k=0;k<sender->socket_count;k++) {
         if (sender->sockets[k].socket_id==a) {
            label=sender->sockets[k].label;
            break;
         }
      }
      if (g_strcmp0(link->net_label,label)) {
         g_free((gpointer)link->net_label);
         link->net_label=label&&*label?g_strdup(label):NULL;
         repaint=true;
      }
   }
   if (repaint && v->drawing) {
      cairo_surface_destroy(v->drawing);
      v->drawing=NULL;
   }
   if (repaint && v->canvas) {
      rrui_gtk_patch_editor_t *editor=rrui_gtk_patch_editor_get(v->canvas);
      double width=1000.,height=700.;
      for (size_t i=0;i<v->count;i++) {
         width=MAX(width,v->blocks[i].x+v->blocks[i].width+240.);
         height=MAX(height,v->blocks[i].y+v->blocks[i].height+240.);
      }
      rrui_gtk_patch_editor_resize(editor,width,height);
   }
   return true;
}
/* Refresh from a newer graph snapshot without overwriting user-arranged
 * symbol positions or rotations. The caller owns input arrays; the viewer
 * copies everything it needs. A topology refresh invalidates old undo
 * snapshots because their node-index sets are no longer meaningful. */
typedef struct {
   double x,y;
   unsigned turns;
} rrui_schematic_saved_location_t;
static inline bool rrui_schematic_viewer_refresh(rrui_schematic_viewer_t *v,
    const rr_gtk_graph_node_t *nodes,const char *const *ids,size_t count,
    const rr_gtk_graph_edge_t *edges,size_t edge_count,
    rrui_schematic_load_fn load,rrui_schematic_rotation_load_fn load_rotation) {
   if (!v || v->gesture_active || !nodes || !ids || count>512 ||
       (edge_count && !edges)) return false;
   if (rrui_schematic_viewer_update_if_same(v,nodes,ids,count,edges,edge_count))
      return true;
   GHashTable *previous=g_hash_table_new_full(g_str_hash,g_str_equal,g_free,g_free);
   for (size_t i=0;i<v->count;i++) {
      rrui_schematic_saved_location_t *pos=g_new(rrui_schematic_saved_location_t,1);
      *pos=(rrui_schematic_saved_location_t){v->blocks[i].x,v->blocks[i].y,
         v->nodes[i].quarter_turns};
      g_hash_table_insert(previous,g_strdup(v->nodes[i].id),pos);
   }
   rrui_schematic_viewer_clear_graph(v);
   v->preview_without_wires=false;
   v->nodes=g_new0(rrui_schematic_node_t,count);
   v->specs=g_new0(rrui_schematic_spec_t,count);
   v->blocks=g_new0(rrui_patch_block_t,count);
   v->edges=g_new0(rrui_schematic_edge_t,edge_count);
   v->offpage_refs=g_ptr_array_new_with_free_func(rrui_schematic_offpage_ref_free);
   size_t *map=g_new(size_t,count);
   for (size_t i=0;i<count;i++) {
      map[i]=SIZE_MAX;
      const rr_gtk_graph_node_t *n=&nodes[i];
      if (n->hidden || n->ports_only || !ids[i] || !*ids[i]) continue;
      if (n->port_count>64) continue; /* Skip corrupt socket inventories. */
      size_t k=v->count++;
      map[i]=k;
      rrui_schematic_node_t *d=&v->nodes[k];
      d->id=g_strdup(ids[i]);d->label=g_strdup(n->title?n->title:ids[i]);
      if (n->schematic) {
         v->specs[k].symbol_ref=g_strdup(n->schematic->symbol_ref &&
            *n->schematic->symbol_ref?n->schematic->symbol_ref:
            rrui_schematic_viewer_symbol(n->shape));
         if (n->schematic->pins && n->schematic->pin_count &&
             n->schematic->pin_count<=512) {
            v->specs[k].pin_count=n->schematic->pin_count;
            v->specs[k].pins=g_memdup2(n->schematic->pins,
               n->schematic->pin_count*sizeof(*n->schematic->pins));
         }
         if (n->schematic->path && n->schematic->path_count<=512 &&
             n->schematic->path_count) {
            v->specs[k].path_count=n->schematic->path_count;
            v->specs[k].path=g_memdup2(n->schematic->path,
               n->schematic->path_count*sizeof(*n->schematic->path));
         }
      } else {
         v->specs[k].symbol_ref=g_strdup(rrui_schematic_viewer_symbol(n->shape));
      }
      d->spec=&v->specs[k];
      d->socket_count=n->ports&&n->port_count?n->port_count:4;
      rrui_schematic_socket_t *ports=g_new0(rrui_schematic_socket_t,d->socket_count);
      d->sockets=ports;
      for (size_t j=0;j<d->socket_count;j++) {
         ports[j].socket_id=n->ports&&n->port_count&&n->ports[j].socket_id?
            n->ports[j].socket_id:(unsigned)(j+1);
         ports[j].direction=n->ports&&n->port_count?(n->ports[j].output?RRUI_PIN_OUTPUT:RRUI_PIN_INPUT):
            (j>=2?RRUI_PIN_OUTPUT:RRUI_PIN_INPUT);
         ports[j].signal_type=n->ports&&n->port_count?n->ports[j].signal+1:RR_GTK_GRAPH_SIGNAL_AUDIO+1;
         ports[j].label=g_strdup(n->ports&&n->port_count?n->ports[j].name:((j%2)?"R":"L"));
      }
      double x=MAX(20.,n->x),y=MAX(20.,n->y);
      rrui_schematic_saved_location_t *old=g_hash_table_lookup(previous,ids[i]);
      if (old) {
         x=old->x;
         y=old->y;
         d->quarter_turns=old->turns;
      } else {
         if (load) load(v->scope,ids[i],&x,&y,v->user);
         if (load_rotation) d->quarter_turns=load_rotation(v->scope,ids[i],v->user)%4;
      }
      double height=rrui_schematic_viewer_block_height(d->label,d->socket_count);
      d->bounds=(rrui_shape_bounds_t){x,y,140.,height};
      v->blocks[k]=(rrui_patch_block_t){d->id,x,y,140.,height};
   }
   unsigned omitted=0;
   for (size_t i=0;i<edge_count;i++) {
      const rr_gtk_graph_edge_t *e=&edges[i];
      if (e->trunk_pair || e->from>=count || e->to>=count) continue;
      if (map[e->from]==SIZE_MAX || map[e->to]==SIZE_MAX) continue;
      unsigned a=rrui_schematic_viewer_port(&nodes[e->from],e,true);
      unsigned b=rrui_schematic_viewer_port(&nodes[e->to],e,false);
      if (!a || !b) {
         omitted++;
         continue;
      }
      rrui_schematic_edge_t *link=&v->edges[v->edge_count++];
      *link=(rrui_schematic_edge_t){.source=map[e->from],.target=map[e->to],
         .source_socket=a,.target_socket=b,
         .inactive=e->pending||nodes[e->from].stale||nodes[e->to].stale||
            nodes[e->from].failed||nodes[e->to].failed};
      /* The normalized source terminal is the net identity; the label
       * belongs to the sender, never derived from the receiver name.
       * Synthetic legacy socket indices remain explicitly provisional. */
      link->net_id=g_strdup_printf("%s/%u",ids[e->from],a);
      const rrui_schematic_node_t *sender=&v->nodes[map[e->from]];
      for (size_t k=0;k<sender->socket_count;k++) {
         if (sender->sockets[k].socket_id!=a) continue;
         if (sender->sockets[k].label && *sender->sockets[k].label)
            link->net_label=g_strdup(sender->sockets[k].label);
         break;
      }
   }
   for (size_t i=0;i<edge_count;i++) {
      const rr_gtk_graph_edge_t *e=&edges[i];
      if (!e->trunk_pair || e->from>=count || e->to>=count) continue;
      const unsigned endpoints[]={e->from,e->to};
      const unsigned peers[]={e->to,e->from};
      for (unsigned side=0;side<2;side++) {
         unsigned source=endpoints[side],peer=peers[side];
         if (map[source]==SIZE_MAX || !ids[peer] || !*ids[peer]) continue;
         rrui_schematic_offpage_ref_t *ref=g_new0(rrui_schematic_offpage_ref_t,1);
         ref->node=map[source];
         ref->peer_id=g_strdup(ids[peer]);
         g_ptr_array_add(v->offpage_refs,ref);
      }
   }
   g_free(map);
   v->omitted=omitted;

   g_hash_table_unref(previous);
   if (!v->history) v->history=g_ptr_array_new_with_free_func(g_free);
   else g_ptr_array_set_size(v->history,0);
   g_ptr_array_add(v->history,rrui_schematic_layout_capture(v));
   v->history_index=0;
   rrui_schematic_history_buttons(v);
   if (v->status_label) {
      char *note=g_strdup_printf("Documentation snapshot · layout only · %u unresolved connections omitted",v->omitted);
      gtk_label_set_text(GTK_LABEL(v->status_label),note);
      g_free(note);
   }
   if (v->canvas) {
      rrui_gtk_patch_editor_t *editor=rrui_gtk_patch_editor_get(v->canvas);
      double w=1000.,h=700.;
      for (size_t i=0;i<v->count;i++) {
         w=MAX(w,v->blocks[i].x+v->blocks[i].width+240.);
         h=MAX(h,v->blocks[i].y+v->blocks[i].height+240.);
      }
      rrui_gtk_patch_editor_resize(editor,w,h);
   }
   return true;
}
/* Standalone or inline embedding uses this exact same GTK controller and
 * layout model. The returned widget owns the schematic snapshot. */
/* A fully copied, ready-to-render snapshot can safely be turned into
 * GTK widgets from an idle callback, outside another canvas's draw event. */
static inline GtkWidget *rrui_gtk_schematic_viewer_widget_from_snapshot(
    rrui_schematic_viewer_t *v,bool snap,bool embedded) {
   if (!v) return NULL;
   unsigned omitted=v->omitted;
   GtkWidget *box=gtk_box_new(GTK_ORIENTATION_VERTICAL,4);
   if (!embedded) {
   GtkWidget *bar=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,8);
   gtk_box_pack_start(GTK_BOX(box),bar,FALSE,FALSE,4);
   GtkWidget *settings=gtk_menu_button_new();
   gtk_button_set_image(GTK_BUTTON(settings),
      gtk_image_new_from_icon_name("preferences-system-symbolic",GTK_ICON_SIZE_BUTTON));
   gtk_widget_set_tooltip_text(settings,"Schematic Window settings");
   GtkWidget *popover=gtk_popover_new(settings);
   GtkWidget *prefs=gtk_box_new(GTK_ORIENTATION_VERTICAL,5);
   gtk_container_set_border_width(GTK_CONTAINER(prefs),8);
   GtkWidget *grid=gtk_check_button_new_with_label("Show grid");
   v->grid_checkbox=grid;
   gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(grid),TRUE);
   g_signal_connect(grid,"toggled",G_CALLBACK(rrui_schematic_viewer_grid),v);
   gtk_box_pack_start(GTK_BOX(prefs),grid,FALSE,FALSE,0);
   GtkWidget *grid_size=gtk_spin_button_new_with_range(8.,128.,4.);
   v->grid_size_spin=grid_size;
   gtk_spin_button_set_value(GTK_SPIN_BUTTON(grid_size),20.);
   gtk_widget_set_tooltip_text(grid_size,"Grid spacing in schematic units");
   g_signal_connect(grid_size,"value-changed",G_CALLBACK(rrui_schematic_viewer_grid_size),v);
   GtkWidget *grid_row=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,6);
   gtk_box_pack_start(GTK_BOX(grid_row),gtk_label_new("Grid spacing"),FALSE,FALSE,0);
   gtk_box_pack_start(GTK_BOX(grid_row),grid_size,FALSE,FALSE,0);
   gtk_box_pack_start(GTK_BOX(prefs),grid_row,FALSE,FALSE,0);
   GtkWidget *snap_toggle=gtk_check_button_new_with_label("Snap to grid");
   gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(snap_toggle),snap);
   g_signal_connect(snap_toggle,"toggled",G_CALLBACK(rrui_schematic_viewer_snap),v);
   gtk_box_pack_start(GTK_BOX(prefs),snap_toggle,FALSE,FALSE,0);
   gtk_container_add(GTK_CONTAINER(popover),prefs);
   gtk_widget_show_all(prefs);
   gtk_menu_button_set_popover(GTK_MENU_BUTTON(settings),popover);
   gtk_box_pack_start(GTK_BOX(bar),settings,FALSE,FALSE,3);
   v->undo_button=gtk_button_new_from_icon_name("edit-undo-symbolic",GTK_ICON_SIZE_BUTTON);
   v->redo_button=gtk_button_new_from_icon_name("edit-redo-symbolic",GTK_ICON_SIZE_BUTTON);
   gtk_widget_set_tooltip_text(v->undo_button,"Undo schematic layout (Ctrl+Z)");
   gtk_widget_set_tooltip_text(v->redo_button,"Redo schematic layout (Ctrl+Shift+Z)");
   g_signal_connect(v->undo_button,"clicked",G_CALLBACK(rrui_schematic_viewer_history_action),v);
   g_signal_connect(v->redo_button,"clicked",G_CALLBACK(rrui_schematic_viewer_history_action),v);
   gtk_box_pack_start(GTK_BOX(bar),v->undo_button,FALSE,FALSE,2);
   gtk_box_pack_start(GTK_BOX(bar),v->redo_button,FALSE,FALSE,2);
   GtkWidget *arrange=rrui_schematic_viewer_arrange_menu(
      G_CALLBACK(rrui_schematic_viewer_arrange_activate),v);
   gtk_box_pack_start(GTK_BOX(bar),arrange,FALSE,FALSE,2);
   GtkWidget *history=gtk_button_new_with_label("History");
   g_signal_connect(history,"clicked",G_CALLBACK(rrui_schematic_viewer_history_show),v);
   gtk_box_pack_start(GTK_BOX(bar),history,FALSE,FALSE,2);
   rrui_schematic_history_buttons(v);
   GtkWidget *copy_button=gtk_button_new_with_label("Copy SVG");
   g_signal_connect(copy_button,"clicked",G_CALLBACK(rrui_schematic_viewer_copy),v);
   gtk_box_pack_start(GTK_BOX(bar),copy_button,FALSE,FALSE,4);
   GtkWidget *export_button=gtk_button_new_with_label("Export SVG");
   g_signal_connect(export_button,"clicked",G_CALLBACK(rrui_schematic_viewer_export),v);
   gtk_box_pack_start(GTK_BOX(bar),export_button,FALSE,FALSE,4);
   }
   rrui_gtk_patch_backend_t api={.nodes=rrui_schematic_viewer_nodes,.draw=rrui_schematic_viewer_draw,
      .hit=rrui_schematic_viewer_hit,.move_group=rrui_schematic_viewer_move_group,
      .view_changed=rrui_schematic_viewer_mode,.layout_begin=rrui_schematic_viewer_layout_begin,
      .layout_end=rrui_schematic_viewer_layout_end,
      .layout_undo=rrui_schematic_viewer_undo,.layout_redo=rrui_schematic_viewer_redo,
      .block_rotate=rrui_schematic_viewer_rotate};
   v->canvas=rrui_gtk_patch_editor_new(&api,v);
   rrui_gtk_patch_editor_t *editor=rrui_gtk_patch_editor_get(v->canvas);
   rrui_gtk_patch_editor_set_view(editor,RRUI_VIEW_SCHEMATIC);
   editor->view.snap=snap;
   editor->view.grid=20.;
   double w=1000.,h=700.;
   for (size_t i=0;i<v->count;i++) {
      w=MAX(w,v->blocks[i].x+v->blocks[i].width+240.);
      h=MAX(h,v->blocks[i].y+v->blocks[i].height+240.);
   }
   rrui_gtk_patch_editor_resize(editor,w,h);
   gtk_box_pack_start(GTK_BOX(box),v->canvas,TRUE,TRUE,0);
   /* Hosts can resolve the live drawing area through a GtkStack without
    * depending on viewer internals or stale canvas pointers. */
   g_object_set_data(G_OBJECT(box),"rr-focus-canvas",v->canvas);
   /* Embedded views inherit the host's status and zoom strip. */
   if (!embedded) {
   /* Status belongs in the same bottom strip as the shared zoom controls. */
   GtkWidget *footer=gtk_box_new(GTK_ORIENTATION_HORIZONTAL,4);
   char *note=g_strdup_printf("Documentation snapshot · layout only · %u unresolved connections omitted",omitted);
   v->status_label=gtk_label_new(note);
   g_free(note);
   gtk_label_set_xalign(GTK_LABEL(v->status_label),0.);
   gtk_label_set_ellipsize(GTK_LABEL(v->status_label),PANGO_ELLIPSIZE_END);
   gtk_widget_set_hexpand(v->status_label,TRUE);
   gtk_box_pack_start(GTK_BOX(footer),v->status_label,TRUE,TRUE,0);
   rrui_gtk_patch_zoom_bar_t zoom=rrui_gtk_patch_zoom_bar_new(
      editor->view.zoom,G_CALLBACK(rrui_schematic_viewer_zoom_step),
      G_CALLBACK(rrui_schematic_viewer_zoom_reset),
      G_CALLBACK(rrui_schematic_viewer_zoom_changed),v);
   v->zoom_slider=zoom.slider;
   g_signal_connect_after(v->canvas,"draw",
      G_CALLBACK(rrui_schematic_viewer_zoom_sync),v);
   g_object_set_data(G_OBJECT(zoom.zoom_out),"rrui-schematic-viewer",v);
   g_object_set_data(G_OBJECT(zoom.zoom_in),"rrui-schematic-viewer",v);
   gtk_box_pack_start(GTK_BOX(footer),zoom.bar,FALSE,FALSE,0);
   gtk_box_pack_start(GTK_BOX(box),footer,FALSE,FALSE,0);
   }
   GtkCssProvider *css=gtk_css_provider_new();
   gtk_css_provider_load_from_data(css,"drawingarea { background-color: #f5f4ec; }",-1,NULL);
   gtk_style_context_add_provider(gtk_widget_get_style_context(v->canvas),GTK_STYLE_PROVIDER(css),GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
   g_object_unref(css);
   g_object_set_data_full(G_OBJECT(box),"rrui-schematic-viewer",v,rrui_schematic_viewer_free);
   gtk_widget_show_all(box);
   return box;
}
/* When embedded in the host Routing tab, that tab already provides the
 * toolbar and zoom/status strips. Keep this viewer's action handlers and
 * canvas intact, but never render a second top/bottom toolbar. The host
 * forwards its Copy/Export actions to the active viewer instance. */
static inline void rrui_schematic_viewer_embed_existing(GtkWidget *box) {
   if (!box) return;
   GList *children=gtk_container_get_children(GTK_CONTAINER(box));
   if (g_list_length(children)>=3) {
      GtkWidget *top=GTK_WIDGET(children->data);
      GtkWidget *footer=GTK_WIDGET(g_list_last(children)->data);
      gtk_widget_set_no_show_all(top,TRUE);
      gtk_widget_set_no_show_all(footer,TRUE);
      gtk_widget_hide(top);
      gtk_widget_hide(footer);
   }
   g_list_free(children);
}
static inline GtkWidget *rrui_gtk_schematic_viewer_embedded_from_snapshot(
    rrui_schematic_viewer_t *v,bool snap) {
   return rrui_gtk_schematic_viewer_widget_from_snapshot(v,snap,true);
}
static inline GtkWidget *rrui_gtk_schematic_viewer_widget_new(const char *scope,
    const rr_gtk_graph_node_t *nodes,const char *const *ids,size_t count,
    const rr_gtk_graph_edge_t *edges,size_t edge_count,bool snap,
    rrui_schematic_load_fn load,rrui_schematic_save_fn save,
    rrui_schematic_rotation_load_fn load_rotation,
    rrui_schematic_rotation_save_fn save_rotation,void *user) {
   if (!nodes || !ids || !count || count>512 || (edge_count&&!edges)) return NULL;
   rrui_schematic_viewer_t *v=g_new0(rrui_schematic_viewer_t,1);
   v->scope=g_strdup(scope);v->save=save;v->save_rotation=save_rotation;v->user=user;
   if (!rrui_schematic_viewer_refresh(v,nodes,ids,count,edges,edge_count,load,load_rotation)) {
      rrui_schematic_viewer_free(v);
      return NULL;
   }
   return rrui_gtk_schematic_viewer_widget_from_snapshot(v,snap,false);
}
/* Embedded construction skips the standalone toolbar and footer entirely. */
static inline GtkWidget *rrui_gtk_schematic_viewer_widget_new_embedded(const char *scope,
    const rr_gtk_graph_node_t *nodes,const char *const *ids,size_t count,
    const rr_gtk_graph_edge_t *edges,size_t edge_count,bool snap,
    rrui_schematic_load_fn load,rrui_schematic_save_fn save,
    rrui_schematic_rotation_load_fn load_rotation,
    rrui_schematic_rotation_save_fn save_rotation,void *user) {
   if (!nodes || !ids || !count || count>512 || (edge_count&&!edges)) return NULL;
   rrui_schematic_viewer_t *v=g_new0(rrui_schematic_viewer_t,1);
   v->scope=g_strdup(scope);v->save=save;v->save_rotation=save_rotation;v->user=user;
   if (!rrui_schematic_viewer_refresh(v,nodes,ids,count,edges,edge_count,load,load_rotation)) {
      rrui_schematic_viewer_free(v);
      return NULL;
   }
   return rrui_gtk_schematic_viewer_widget_from_snapshot(v,snap,true);
}
static inline GtkWidget *rrui_gtk_schematic_viewer_window_from_widget(
    GtkWindow *parent,GtkWidget *box) {
   if (!box) return NULL;
   GtkWidget *window=gtk_window_new(GTK_WINDOW_TOPLEVEL);
   gtk_window_set_title(GTK_WINDOW(window),"Schematic — read-only topology");
   gtk_window_set_default_size(GTK_WINDOW(window),960,650);
   if (parent) {
      gtk_window_set_transient_for(GTK_WINDOW(window),parent);
      gtk_window_set_destroy_with_parent(GTK_WINDOW(window),TRUE);
   }
   gtk_container_add(GTK_CONTAINER(window),box);
   g_object_set_data(G_OBJECT(window),"rrui-schematic-viewer",
      g_object_get_data(G_OBJECT(box),"rrui-schematic-viewer"));
   gtk_widget_show_all(window);
   return window;
}
static inline GtkWidget *rrui_gtk_schematic_viewer_window_from_snapshot(
    GtkWindow *parent,rrui_schematic_viewer_t *v,bool snap) {
   return rrui_gtk_schematic_viewer_window_from_widget(parent,
      rrui_gtk_schematic_viewer_widget_from_snapshot(v,snap,false));
}
/* The floating window is just a thin container for the embeddable viewer.
 * Keeping the snapshot lifetime on the child allows in-tab presentations
 * to reuse the same implementation without a second editor. */
static inline GtkWidget *rrui_gtk_schematic_viewer_open_ex(GtkWindow *parent,const char *scope,
    const rr_gtk_graph_node_t *nodes,const char *const *ids,size_t count,
    const rr_gtk_graph_edge_t *edges,size_t edge_count,bool snap,
    rrui_schematic_load_fn load,rrui_schematic_save_fn save,
    rrui_schematic_rotation_load_fn load_rotation,
    rrui_schematic_rotation_save_fn save_rotation,void *user) {
   GtkWidget *box=rrui_gtk_schematic_viewer_widget_new(scope,nodes,ids,count,
      edges,edge_count,snap,load,save,load_rotation,save_rotation,user);
   if (!box) return NULL;
   return rrui_gtk_schematic_viewer_window_from_widget(parent,box);
}
/* Preserve existing callers; view-specific rotation persistence is
 * opt-in, without requiring executable graph schema changes. */
static inline void rrui_gtk_schematic_viewer_open(GtkWindow *parent,const char *scope,
    const rr_gtk_graph_node_t *nodes,const char *const *ids,size_t count,
    const rr_gtk_graph_edge_t *edges,size_t edge_count,bool snap,
    rrui_schematic_load_fn load,rrui_schematic_save_fn save,void *user) {
   rrui_gtk_schematic_viewer_open_ex(parent,scope,nodes,ids,count,edges,edge_count,
      snap,load,save,NULL,NULL,user);
}
#endif
