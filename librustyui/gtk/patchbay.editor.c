/* SPDX-License-Identifier: MIT */
#include <librustyui/gtk.patchbay.editor.h>

void rrui_gtk_patch_editor_redraw(rrui_gtk_patch_editor_t *editor) {
   if (editor && GTK_IS_WIDGET(editor->canvas))
      gtk_widget_queue_draw(editor->canvas);
}

void rrui_gtk_patch_editor_resize(rrui_gtk_patch_editor_t *e,
                                                double width,double height) {
   if(!e)return;
   rrui_patch_view_resize(&e->view,width,height,
      gtk_widget_get_allocated_width(e->canvas),
      gtk_widget_get_allocated_height(e->canvas));
   rrui_gtk_patch_editor_redraw(e);
}

gboolean rrui_gtk_patch_editor_draw(GtkWidget *canvas,cairo_t *cr,
                                                  gpointer data) {
   rrui_gtk_patch_editor_t *e=data;
   rrui_patch_view_resize(&e->view,e->view.width,e->view.height,
      gtk_widget_get_allocated_width(canvas),gtk_widget_get_allocated_height(canvas));
   /* Schematic recordings have transparent regions. Clear the entire
    * invalidated device-space clip before painting the shifted recording,
    * otherwise old pixels survive when panning exposes empty paper. A
    * bright CAD sheet also keeps dark ink legible in dark GTK themes. */
   if (e->kind==RRUI_VIEW_SCHEMATIC) {
      cairo_save(cr);
      cairo_set_source_rgb(cr,.985,.99,1.);
      cairo_paint(cr);
      cairo_restore(cr);
   }
   cairo_save(cr);
   cairo_translate(cr,-e->view.x,-e->view.y);
   cairo_scale(cr,e->view.zoom,e->view.zoom);
   if (e->kind!=RRUI_VIEW_RACKBAY && e->grid_visible[e->kind])
      rrui_gtk_patch_grid_draw(cr,e->view.grid,e->view.zoom,e->kind==RRUI_VIEW_SCHEMATIC);
   if(e->backend.draw)e->backend.draw(cr,&e->view,e->user);
   if(e->marquee_active) {
      double x=fmin(e->marquee_x0,e->marquee_x1);
      double y=fmin(e->marquee_y0,e->marquee_y1);
      cairo_save(cr);
      cairo_rectangle(cr,x,y,fabs(e->marquee_x1-e->marquee_x0),
                     fabs(e->marquee_y1-e->marquee_y0));
      cairo_set_source_rgba(cr,.20,.66,.96,.18);
      cairo_fill_preserve(cr);
      cairo_set_source_rgba(cr,.33,.78,1.,.95);
      cairo_set_line_width(cr,1.4/fmax(.1,e->view.zoom));
      cairo_stroke(cr);
      cairo_restore(cr);
   }
   cairo_restore(cr);
   return FALSE;
}

static void rrui_gtk_patch_editor_view_pan(double dx,double dy,void *user) {
   rrui_gtk_patch_editor_t *e=user;
   rrui_patch_scroll(&e->view,dx*48.,dy*48.);
   rrui_gtk_patch_editor_redraw(e);
}
static void rrui_gtk_patch_editor_view_zoom(double factor,double x,double y,void *user) {
   rrui_gtk_patch_editor_t *e=user;
   rrui_patch_zoom_at(&e->view,factor,x,y);
   rrui_gtk_patch_editor_redraw(e);
}
gboolean rrui_gtk_patch_editor_scroll(GtkWidget *canvas,GdkEventScroll *event,
                                                     gpointer data) {
   (void)canvas;
   rrui_gtk_patch_editor_t *e=data;
   if (!e) return FALSE;
   /* Same dispatcher as local Routing and SrvRouting. */
   const rrui_gtk_patch_viewport_backend_t backend={
      .user=e,.pan=rrui_gtk_patch_editor_view_pan,
      .zoom=rrui_gtk_patch_editor_view_zoom
   };
   return rrui_gtk_patch_viewport_scroll(event,&backend);
}

void rrui_gtk_patch_editor_select(rrui_gtk_patch_editor_t *e,unsigned mode) {
   const rrui_patch_block_t *nodes=NULL;
   size_t count=e->backend.nodes?e->backend.nodes(e->user,&nodes):0;
   if(!nodes || count>65536)return;
   rrui_patch_selection_t next={0};
   for(size_t i=0;i<count;i++){
      if(!nodes[i].id)continue;
      rrui_patch_select_item_t item={
         .visible=true,
         .selected=rrui_patch_selection_has(&e->selection,nodes[i].id),
         .connected=e->backend.connected?e->backend.connected(nodes[i].id,e->user):false,
         .inactive=e->backend.inactive?e->backend.inactive(nodes[i].id,e->user):false
      };
      if(rrui_patch_select_match((rrui_patch_select_mode_t)mode,item))
         rrui_patch_selection_set(&next,nodes[i].id,true);
   }
   e->selection=next;
   rrui_gtk_patch_editor_redraw(e);
}

void rrui_gtk_patch_editor_zoom_action(GtkMenuItem *item,gpointer data) {
   rrui_gtk_patch_editor_t *e=data;
   unsigned pct=GPOINTER_TO_UINT(g_object_get_data(G_OBJECT(item),"rrui-menu-action"));
   if(pct) {
      rrui_patch_zoom_at(&e->view,((double)pct/100.)/e->view.zoom,
                        gtk_widget_get_allocated_width(e->canvas)/2.,
                        gtk_widget_get_allocated_height(e->canvas)/2.);
      rrui_gtk_patch_editor_redraw(e);
   }
}

void rrui_gtk_patch_editor_select_action(GtkMenuItem *item,gpointer data) {
   rrui_gtk_patch_editor_t *e=data;
   rrui_gtk_patch_editor_select(e,
      GPOINTER_TO_UINT(g_object_get_data(G_OBJECT(item),"rrui-menu-action")));
}

void rrui_gtk_patch_editor_page_action(GtkMenuItem *item,gpointer data) {
   (void)item;
   rrui_gtk_patch_editor_t *e=data;
   if(e->kind!=RRUI_VIEW_SCHEMATIC && e->backend.command)e->backend.command(RRUI_GTK_PATCH_PAGE_PROPERTIES,NULL,0,0,e->user);
}

void rrui_gtk_patch_editor_menu_action(GtkMenuItem *item,gpointer data) {
   rrui_gtk_patch_editor_t *e=data;
   rrui_gtk_patch_command_t cmd=
      (rrui_gtk_patch_command_t)GPOINTER_TO_UINT(g_object_get_data(G_OBJECT(item),"rrui-menu-action"));
   const char *id=g_object_get_data(G_OBJECT(item),"rrui-compound-id");
   const bool hierarchical=cmd>=RRUI_GTK_PATCH_COMPOUND_ENTER &&
                           cmd<=RRUI_GTK_PATCH_COMPOUND_INDEPENDENT;
   if((hierarchical || e->kind!=RRUI_VIEW_SCHEMATIC) && e->backend.command)
      e->backend.command(cmd,id,e->drag.start_x,e->drag.start_y,e->user);
   if (hierarchical) rrui_gtk_patch_editor_redraw(e);
}
static void rrui_gtk_patch_editor_compound_item(rrui_gtk_patch_editor_t *e,
      GtkWidget *menu, const char *label, rrui_gtk_patch_command_t command,
      const char *id) {
   GtkWidget *item=gtk_menu_item_new_with_label(label);
   g_object_set_data(G_OBJECT(item),"rrui-menu-action",GUINT_TO_POINTER(command));
   if (id) g_object_set_data_full(G_OBJECT(item),"rrui-compound-id",g_strdup(id),g_free);
   g_signal_connect(item,"activate",G_CALLBACK(rrui_gtk_patch_editor_menu_action),e);
   gtk_menu_shell_append(GTK_MENU_SHELL(menu),item);
}
static void rrui_gtk_patch_editor_collapse_action(GtkMenuItem *item,gpointer data) {
   (void)item;
   rrui_gtk_patch_editor_t *e=data;
   if (!e->backend.collapse_selection || !e->backend.nodes) return;
   const rrui_patch_block_t *nodes=NULL;
   size_t count=e->backend.nodes(e->user,&nodes), n=0;
   if (!nodes || count>4096) return;
   const char **ids=g_new0(const char *,count);
   for(size_t i=0;i<count;i++)
      if (nodes[i].id && rrui_patch_selection_has(&e->selection,nodes[i].id))
         ids[n++]=nodes[i].id;
   if (n>0 && e->backend.collapse_selection(ids,n,e->user)) {
      rrui_patch_selection_clear(&e->selection);
      rrui_gtk_patch_editor_redraw(e);
   }
   g_free(ids);
}

static void rrui_gtk_patch_editor_movement_action(GtkCheckMenuItem *item,gpointer data) {
   rrui_gtk_patch_editor_t *e=data;
   if (!gtk_check_menu_item_get_active(item)) return;
   unsigned mode=GPOINTER_TO_UINT(g_object_get_data(G_OBJECT(item),"rrui-movement-mode"));
   if (mode>RRUI_PATCH_HYBRID) return;
   e->move_policy.obstacles=(rrui_patch_obstacle_t)mode;
}

void rrui_gtk_patch_editor_menu(rrui_gtk_patch_editor_t *e,double sx,double sy,
                                               GdkEvent *event) {
   double gx=0,gy=0;
   rrui_patch_to_graph(&e->view,sx,sy,&gx,&gy);
   e->drag.start_x=gx; e->drag.start_y=gy;
   GtkWidget *menu=gtk_menu_new();
   if (e->kind!=RRUI_VIEW_SCHEMATIC)
      rrui_gtk_patch_menu_item(menu,"Add",RRUI_GTK_PATCH_ADD,
         G_CALLBACK(rrui_gtk_patch_editor_menu_action),e);
   rrui_gtk_patch_view_menu(menu,
       G_CALLBACK(rrui_gtk_patch_editor_zoom_action),
       G_CALLBACK(rrui_gtk_patch_editor_select_action),
       e->kind==RRUI_VIEW_SCHEMATIC?NULL:G_CALLBACK(rrui_gtk_patch_editor_page_action),e);
   if (e->kind!=RRUI_VIEW_SCHEMATIC) {
      GtkWidget *parent=gtk_menu_item_new_with_label("Block Movement Mode");
      GtkWidget *submenu=gtk_menu_new();
      GSList *group=NULL;
      const char *const labels[]={"Avoid (stop at blocks)","Shove (push neighbors)","Hybrid (push or jump)"};
      for (unsigned mode=0;mode<=RRUI_PATCH_HYBRID;mode++) {
         GtkWidget *option=gtk_radio_menu_item_new_with_label(group,labels[mode]);
         group=gtk_radio_menu_item_get_group(GTK_RADIO_MENU_ITEM(option));
         g_object_set_data(G_OBJECT(option),"rrui-movement-mode",GUINT_TO_POINTER(mode));
         gtk_check_menu_item_set_active(GTK_CHECK_MENU_ITEM(option),e->move_policy.obstacles==(rrui_patch_obstacle_t)mode);
         g_signal_connect(option,"toggled",G_CALLBACK(rrui_gtk_patch_editor_movement_action),e);
         gtk_menu_shell_append(GTK_MENU_SHELL(submenu),option);
      }
      gtk_menu_item_set_submenu(GTK_MENU_ITEM(parent),submenu);
      gtk_menu_shell_append(GTK_MENU_SHELL(menu),parent);
   }
   if (e->backend.inside_compound && e->backend.inside_compound(e->user))
      rrui_gtk_patch_editor_compound_item(e,menu,"Return to Parent",
         RRUI_GTK_PATCH_COMPOUND_EXIT,NULL);
   if (e->backend.is_compound && e->backend.command && e->backend.hit) {
      const char *instance=NULL;
      if (e->backend.hit(gx,gy,&instance,e->user)==RRUI_PATCH_BLOCK &&
          instance && e->backend.is_compound(instance,e->user)) {
         rrui_gtk_patch_editor_compound_item(e,menu,"Open Internal Schematic",
            RRUI_GTK_PATCH_COMPOUND_ENTER,instance);
         rrui_gtk_patch_editor_compound_item(e,menu,"Edit Shared Definition",
            RRUI_GTK_PATCH_COMPOUND_EDIT_DEFINITION,instance);
         if (!e->backend.compound_writable ||
              e->backend.compound_writable(e->user))
            rrui_gtk_patch_editor_compound_item(e,menu,"Edit Instance Label…",
               RRUI_GTK_PATCH_COMPOUND_EDIT_LABEL,instance);
         if (!e->backend.compound_writable ||
              e->backend.compound_writable(e->user))
            rrui_gtk_patch_editor_compound_item(e,menu,"Make Independent Copy",
               RRUI_GTK_PATCH_COMPOUND_INDEPENDENT,instance);
      }
   }
   if (e->backend.collapse_selection && e->backend.nodes) {
      const rrui_patch_block_t *blocks=NULL;
      size_t n=e->backend.nodes(e->user,&blocks),selected=0;
      if (blocks && n<=4096) for (size_t i=0;i<n;i++)
         if (blocks[i].id && rrui_patch_selection_has(&e->selection,blocks[i].id))
            selected++;
      if (selected>0) {
         GtkWidget *collapse=gtk_menu_item_new_with_label(selected==1?
            "Create IC from Selected Block…":"Collapse Selection into Compound…");
         g_signal_connect(collapse,"activate",
                          G_CALLBACK(rrui_gtk_patch_editor_collapse_action),e);
         gtk_menu_shell_append(GTK_MENU_SHELL(menu),collapse);
      }
   }
   if (e->kind==RRUI_VIEW_SCHEMATIC && e->backend.block_rotate) {
      const char *id=NULL;
      if (e->backend.hit && e->backend.hit(gx,gy,&id,e->user)==RRUI_PATCH_BLOCK && id) {
         if (!rrui_patch_selection_has(&e->selection,id)) {
            rrui_patch_selection_clear(&e->selection);
            rrui_patch_selection_click(&e->selection,id,FALSE,FALSE);
         }
         GtkWidget *rotate=gtk_menu_item_new_with_label("Rotate 90°");
         g_signal_connect_swapped(rotate,"activate",G_CALLBACK(e->backend.block_rotate),e->user);
         gtk_menu_shell_append(GTK_MENU_SHELL(menu),rotate);
      }
   }
   rrui_gtk_patch_menu_item(menu,"Refresh",RRUI_GTK_PATCH_REFRESH,
       G_CALLBACK(rrui_gtk_patch_editor_menu_action),e);
   const rrui_gtk_patch_menu_extension_t *extension=g_object_get_data(
      G_OBJECT(e->canvas),"rrui-patch-menu-extension");
   if (extension && extension->append) {
      extension->append(menu,extension->user);
   }
   gtk_widget_show_all(menu);
   gtk_menu_popup_at_pointer(GTK_MENU(menu),event);
   g_signal_connect_swapped(menu,"selection-done",G_CALLBACK(gtk_widget_destroy),menu);
}

void rrui_gtk_patch_editor_drag_clear(rrui_gtk_patch_editor_t *e) {
   g_clear_pointer(&e->group,rrui_patch_group_free);
   if(!e->drag_blocks)return;
   for(guint i=0;i<e->drag_blocks->len;i++){
      rrui_patch_block_t *b=&g_array_index(e->drag_blocks,rrui_patch_block_t,i);
      g_free((gpointer)b->id);
   }
   g_array_free(e->drag_blocks,TRUE);
   e->drag_blocks=NULL;
}

void rrui_gtk_patch_editor_drag_capture(rrui_gtk_patch_editor_t *e,
                                                         const char *anchor,
                                                         double pointer_x,double pointer_y) {
   rrui_gtk_patch_editor_drag_clear(e);
   const rrui_patch_block_t *nodes=NULL;
   size_t count=e->backend.nodes?e->backend.nodes(e->user,&nodes):0;
   if(!nodes || !count || count>4096 || !anchor)return;
   e->drag_blocks=g_array_new(FALSE,FALSE,sizeof(rrui_patch_block_t));
   rrui_patch_box_t *boxes=g_new0(rrui_patch_box_t,count);
   size_t anchor_index=count;
   for(size_t i=0;i<count;i++){
      rrui_patch_block_t block=nodes[i];
      block.id=g_strdup(nodes[i].id);
      g_array_append_val(e->drag_blocks,block);
      boxes[i]=(rrui_patch_box_t){.x=nodes[i].x,.y=nodes[i].y,
         .w=nodes[i].width,.h=nodes[i].height,
         .selected=nodes[i].id &&
            rrui_patch_selection_has(&e->selection,nodes[i].id)};
      if(nodes[i].id&&!strcmp(nodes[i].id,anchor))anchor_index=i;
   }
   if(anchor_index<count)
      e->group=rrui_patch_group_begin(boxes,count,anchor_index,pointer_x,pointer_y);
   g_free(boxes);
   if(!e->group) {
      rrui_gtk_patch_editor_drag_clear(e);
   } else if (e->backend.layout_begin) {
      e->backend.layout_begin(e->user);
   }
}

void rrui_gtk_patch_editor_marquee_update(rrui_gtk_patch_editor_t *e) {
   const rrui_patch_block_t *nodes=NULL;
   size_t count=e->backend.nodes?e->backend.nodes(e->user,&nodes):0;
   if(!nodes || count>65536)return;
   e->selection=e->marquee_base;
   for(size_t i=0;i<count;i++){
      if(nodes[i].id && rrui_patch_marquee_contains(
             e->marquee_x0,e->marquee_y0,e->marquee_x1,e->marquee_y1,
             nodes[i].x,nodes[i].y,nodes[i].width,nodes[i].height))
         rrui_patch_selection_set(&e->selection,nodes[i].id,true);
   }
}

/* Schematic documentation layout is independent of the executing graph.
 * Arrow-key nudges use the same move_group/layout transaction as mouse drag,
 * so connected routes redraw with the moved symbols and undo works. */
static gboolean rrui_gtk_patch_editor_nudge(rrui_gtk_patch_editor_t *e,
                                            GdkEventKey *event) {
   if(e->kind!=RRUI_VIEW_SCHEMATIC || e->group || e->drag.action!=RRUI_PATCH_IDLE)
      return FALSE;
   if(event->state & (GDK_CONTROL_MASK|GDK_MOD1_MASK|GDK_SUPER_MASK))
      return FALSE;
   double dx=0.,dy=0.;
   const double step=(e->view.snap && e->view.grid>0.)?e->view.grid:5.;
   switch(event->keyval) {
      case GDK_KEY_Left: dx=-step;break;
      case GDK_KEY_Right:dx=step;break;
      case GDK_KEY_Up:   dy=-step;break;
      case GDK_KEY_Down: dy=step;break;
      default:return FALSE;
   }
   if(!e->backend.nodes || (!e->backend.move_group && !e->backend.move))
      return FALSE;
   const rrui_patch_block_t *nodes=NULL;
   size_t count=e->backend.nodes(e->user,&nodes), selected=0;
   if(!nodes || count>4096)return FALSE;
   for(size_t i=0;i<count;i++)
      if(nodes[i].id && rrui_patch_selection_has(&e->selection,nodes[i].id))
         selected++;
   if(!selected)return FALSE;
   rrui_patch_block_t *changed=g_new(rrui_patch_block_t,selected);
   size_t n=0;
   for(size_t i=0;i<count;i++) {
      if(!nodes[i].id || !rrui_patch_selection_has(&e->selection,nodes[i].id))
         continue;
      changed[n]=nodes[i];
      changed[n].x+=dx;
      changed[n].y+=dy;
      n++;
   }
   if(e->backend.layout_begin)e->backend.layout_begin(e->user);
   gboolean moved=e->backend.move_group?
      e->backend.move_group(changed,n,e->user):
      (n==1 && e->backend.move(changed[0].id,changed[0].x,
                               changed[0].y,e->user));
   if(e->backend.layout_end)e->backend.layout_end(moved,e->user);
   g_free(changed);
   if(moved)rrui_gtk_patch_editor_redraw(e);
   return moved;
}

gboolean rrui_gtk_patch_editor_key(GtkWidget *canvas,
                                                  GdkEventKey *event,gpointer data) {
   (void)canvas;
   rrui_gtk_patch_editor_t *e=data;
   if(rrui_gtk_patch_editor_nudge(e,event))return TRUE;
   switch(rrui_gtk_patch_key_action(event)) {
      case RRUI_GTK_PATCH_KEY_CANCEL:
         e->marquee_active=FALSE;
         /* Movement previews are already applied to the host's layout.
          * Finish the transaction before discarding the drag controller,
          * including when Escape is used rather than button release. */
         if (e->group && e->backend.layout_end)
            e->backend.layout_end(rrui_patch_group_moved(e->group),e->user);
         rrui_patch_cancel(&e->drag);
         rrui_gtk_patch_editor_drag_clear(e);
         rrui_patch_selection_clear(&e->selection);
         break;
      case RRUI_GTK_PATCH_KEY_SELECT_ALL:
         rrui_gtk_patch_editor_select(e,RRUI_PATCH_SELECT_ALL);
         break;
      case RRUI_GTK_PATCH_KEY_UNDO:
         if (!e->backend.layout_undo || !e->backend.layout_undo(e->user)) return FALSE;
         break;
      case RRUI_GTK_PATCH_KEY_REDO:
         if (!e->backend.layout_redo || !e->backend.layout_redo(e->user)) return FALSE;
         break;
      default: return FALSE;
   }
   rrui_gtk_patch_editor_redraw(e);
   return TRUE;
}

gboolean rrui_gtk_patch_editor_press(GtkWidget *canvas,GdkEventButton *event,
                                                    gpointer data) {
   (void)canvas;
   rrui_gtk_patch_editor_t *e=data;
   if(event->type==GDK_2BUTTON_PRESS && event->button==GDK_BUTTON_PRIMARY){
      /* Compound navigation takes precedence over ordinary block
       * properties in Hybrid and over the schematic context menu. */
      if (e->backend.is_compound && e->backend.command && e->backend.hit) {
         double x=0.,y=0.;const char *id=NULL;
         rrui_patch_to_graph(&e->view,event->x,event->y,&x,&y);
         if(e->backend.hit(x,y,&id,e->user)==RRUI_PATCH_BLOCK &&
            id && e->backend.is_compound(id,e->user)) {
            gboolean ok=e->backend.command(RRUI_GTK_PATCH_COMPOUND_ENTER,
                                            id,x,y,e->user);
            if(ok) rrui_gtk_patch_editor_redraw(e);
            return ok;
         }
      }
      if (e->kind==RRUI_VIEW_SCHEMATIC) {
         double x=0.,y=0.;
         const char *id=NULL;
         rrui_patch_to_graph(&e->view,event->x,event->y,&x,&y);
         if (e->backend.hit && e->backend.hit(x,y,&id,e->user)==RRUI_PATCH_BLOCK) {
            rrui_gtk_patch_editor_menu(e,event->x,event->y,(GdkEvent *)event);
         }
         return TRUE;
      }
      double x=0.,y=0.;const char *id=NULL;
      rrui_patch_to_graph(&e->view,event->x,event->y,&x,&y);
      if(e->backend.hit && e->backend.hit(x,y,&id,e->user)==RRUI_PATCH_BLOCK &&
         id && e->backend.command)
         return e->backend.command(RRUI_GTK_PATCH_BLOCK_PROPERTIES,id,x,y,e->user);
      return FALSE;
   }
   if(event->type!=GDK_BUTTON_PRESS)return FALSE;
   gtk_widget_grab_focus(canvas);
   if(event->button==GDK_BUTTON_SECONDARY){
      rrui_gtk_patch_editor_menu(e,event->x,event->y,(GdkEvent *)event);
      return TRUE;
   }
   double gx=0,gy=0;
   rrui_patch_to_graph(&e->view,event->x,event->y,&gx,&gy);
   const char *id=NULL;
   rrui_patch_target_t target=e->backend.hit?e->backend.hit(gx,gy,&id,e->user):RRUI_PATCH_EMPTY;
   if (e->kind==RRUI_VIEW_SCHEMATIC && target!=RRUI_PATCH_BLOCK)
      target=RRUI_PATCH_EMPTY;
   g_clear_pointer(&e->drag_id,g_free);
   rrui_gtk_patch_editor_drag_clear(e);
   if(target==RRUI_PATCH_BLOCK && id && *id){
      rrui_patch_selection_click(&e->selection,id,
          (event->state&GDK_SHIFT_MASK)!=0,(event->state&GDK_CONTROL_MASK)!=0);
      e->drag_id=g_strdup(id);
      if(!(event->state&(GDK_SHIFT_MASK|GDK_CONTROL_MASK))) {
         const rrui_patch_block_t *nodes=NULL;
         size_t count=e->backend.nodes?e->backend.nodes(e->user,&nodes):0;
         for(size_t i=0;nodes&&i<count;i++)
            if(nodes[i].id&&!strcmp(nodes[i].id,id)){
               e->drag_origin_x=nodes[i].x;e->drag_origin_y=nodes[i].y;
               break;
            }
         rrui_gtk_patch_editor_drag_capture(e,id,gx,gy);
      }
   } else if(target==RRUI_PATCH_EMPTY) {
      if(event->button==GDK_BUTTON_PRIMARY && (event->state&GDK_SHIFT_MASK)){
         e->marquee_active=TRUE;
         e->marquee_base=e->selection;
         if(!(event->state&GDK_CONTROL_MASK))
            rrui_patch_selection_clear(&e->marquee_base);
         e->marquee_x0=e->marquee_x1=gx;
         e->marquee_y0=e->marquee_y1=gy;
      } else if(!(event->state&(GDK_SHIFT_MASK|GDK_CONTROL_MASK)))
         rrui_patch_selection_clear(&e->selection);
   }
   rrui_patch_pointer_down(&e->drag,&e->view,event->button,
        (event->state&GDK_MOD1_MASK)!=0,
        (event->state&GDK_SHIFT_MASK)!=0,target,event->x,event->y);
   if(e->marquee_active) e->drag.action=RRUI_PATCH_MARQUEE;
   rrui_gtk_patch_editor_redraw(e);
   return target!=RRUI_PATCH_EMPTY || e->drag.action!=RRUI_PATCH_IDLE;
}

gboolean rrui_gtk_patch_editor_motion(GtkWidget *canvas,GdkEventMotion *event,
                                                     gpointer data) {
   (void)canvas;
   rrui_gtk_patch_editor_t *e=data;
   double dx=0.,dy=0.;
   if(!rrui_patch_pointer_move(&e->drag,&e->view,event->x,event->y,&dx,&dy))
      return FALSE;
   if(e->marquee_active) {
      rrui_patch_to_graph(&e->view,event->x,event->y,
                          &e->marquee_x1,&e->marquee_y1);
      rrui_gtk_patch_editor_marquee_update(e);
   } else if(e->drag.action==RRUI_PATCH_MOVE && e->group &&
             e->drag_blocks && e->drag_blocks->len) {
      double x=0.,y=0.;
      rrui_patch_to_graph(&e->view,event->x,event->y,&x,&y);
      rrui_patch_group_policy_t policy=e->move_policy;
      policy.zoom=e->view.zoom;
      policy.snap=e->view.snap;
      policy.grid=e->view.grid;
      if(policy.limit_x<=0.) policy.limit_x=fmax(e->view.width,1.);
      if(policy.limit_y<=0.) policy.limit_y=fmax(e->view.height,1.);
      if(rrui_patch_group_motion(e->group,x,y,
             (event->state&GDK_SHIFT_MASK)!=0,g_get_monotonic_time(),&policy)) {
         guint n=e->drag_blocks->len;
         rrui_patch_block_t *changed=g_new(rrui_patch_block_t,n);
         size_t count=0;
         for(guint i=0;i<n;i++){
            double nx=0.,ny=0.;
            bool moved=false;
            if(!rrui_patch_group_position(e->group,i,&nx,&ny,&moved) || !moved)
               continue;
            const rrui_patch_block_t *b=
               &g_array_index(e->drag_blocks,rrui_patch_block_t,i);
            changed[count]=*b;
            changed[count].x=nx;changed[count].y=ny;
            count++;
         }
         if(count && e->backend.move_group)
            e->backend.move_group(changed,count,e->user);
         else if(count==1 && e->backend.move)
            e->backend.move(changed[0].id,changed[0].x,
                            changed[0].y,e->user);
         g_free(changed);
      }
   }
   rrui_gtk_patch_editor_redraw(e);
   return TRUE;
}

gboolean rrui_gtk_patch_editor_release(GtkWidget *canvas,GdkEventButton *event,
                                                      gpointer data) {
   (void)canvas;
   rrui_gtk_patch_editor_t *e=data;
   if(e->marquee_active && event->button==GDK_BUTTON_PRIMARY){
      e->marquee_active=FALSE;
      rrui_gtk_patch_editor_marquee_update(e);
      rrui_patch_cancel(&e->drag);
      rrui_gtk_patch_editor_redraw(e);
      return TRUE;
   }
   gboolean handled=rrui_patch_pointer_up(&e->drag,event->button);
   if(handled){
      if (e->group && e->backend.layout_end)
         e->backend.layout_end(rrui_patch_group_moved(e->group),e->user);
      rrui_gtk_patch_editor_drag_clear(e);
      g_clear_pointer(&e->drag_id,g_free);
      rrui_gtk_patch_editor_redraw(e);
   }
   return handled;
}

void rrui_gtk_patch_editor_long_press(GtkGestureLongPress *gesture,
                                                    gdouble x,gdouble y,gpointer data) {
   (void)gesture;
   rrui_gtk_patch_editor_t *e=data;
   if (e->group && e->backend.layout_end)
      e->backend.layout_end(rrui_patch_group_moved(e->group),e->user);
   rrui_patch_cancel(&e->drag);
   e->marquee_active=FALSE;
   rrui_gtk_patch_editor_drag_clear(e);
   rrui_gtk_patch_editor_menu(e,x,y,NULL);
}

void rrui_gtk_patch_editor_destroy(GtkWidget *canvas,gpointer data) {
   rrui_gtk_patch_editor_t *e=data;
   g_object_set_data(G_OBJECT(canvas),"rrui-patch-editor",NULL);
   if (e->group && e->backend.layout_end)
      e->backend.layout_end(rrui_patch_group_moved(e->group),e->user);
   rrui_gtk_patch_editor_drag_clear(e);
   g_free(e->drag_id);
   g_free(e);
}

bool rrui_gtk_patch_editor_set_view(rrui_gtk_patch_editor_t *e,rrui_gtk_patch_view_kind_t kind) {
   if (!e || (unsigned)kind>=RRUI_VIEW_COUNT) return false;
   if (kind==e->kind) return true;
   if (!e->backend.view_changed || !e->backend.view_changed(kind,e->user)) return false;
   if (e->group && e->backend.layout_end)
      e->backend.layout_end(rrui_patch_group_moved(e->group),e->user);
   rrui_patch_cancel(&e->drag);
   rrui_gtk_patch_editor_drag_clear(e);
   g_clear_pointer(&e->drag_id,g_free);
   e->marquee_active=FALSE;
   rrui_patch_selection_clear(&e->selection);
   e->saved_views[e->kind]=e->view;
   e->kind=kind;
   e->view=e->saved_views[kind];
   rrui_gtk_patch_editor_redraw(e);
   return true;
}

void rrui_gtk_patch_editor_set_grid(rrui_gtk_patch_editor_t *e,bool visible) {
   if (!e || e->kind==RRUI_VIEW_RACKBAY || e->grid_visible[e->kind]==visible) return;
   e->grid_visible[e->kind]=visible;
   if (e->backend.grid_changed) e->backend.grid_changed(e->kind,visible,e->user);
   rrui_gtk_patch_editor_redraw(e);
}

GtkWidget *rrui_gtk_patch_editor_new(const rrui_gtk_patch_backend_t *backend,
                                                   void *user) {
   if(!backend || !backend->draw)return NULL;
   rrui_gtk_patch_editor_t *e=g_new0(rrui_gtk_patch_editor_t,1);
   e->backend=*backend;e->user=user;
   rrui_patch_view_init(&e->view);
   e->view.grid=20.;
   for (unsigned i=0;i<RRUI_VIEW_COUNT;i++) e->saved_views[i]=e->view;
   e->grid_visible[RRUI_VIEW_SCHEMATIC]=true;
   e->move_policy=(rrui_patch_group_policy_t){
      .grid=16.,.zoom=1.,.snap=true,.max_step_px=24.,
      .push_threshold=28.,.obstacles=RRUI_PATCH_HYBRID,
      .hybrid_delay_us=500000
   };
   e->canvas=gtk_drawing_area_new();
   g_object_set_data(G_OBJECT(e->canvas),"rrui-patch-editor",e);
   gtk_widget_set_can_focus(e->canvas,TRUE);
   gtk_widget_add_events(e->canvas,GDK_BUTTON_PRESS_MASK|GDK_BUTTON_RELEASE_MASK|
      GDK_POINTER_MOTION_MASK|GDK_SCROLL_MASK|GDK_SMOOTH_SCROLL_MASK);
   g_signal_connect(e->canvas,"draw",G_CALLBACK(rrui_gtk_patch_editor_draw),e);
   g_signal_connect(e->canvas,"button-press-event",G_CALLBACK(rrui_gtk_patch_editor_press),e);
   g_signal_connect(e->canvas,"button-release-event",G_CALLBACK(rrui_gtk_patch_editor_release),e);
   g_signal_connect(e->canvas,"motion-notify-event",G_CALLBACK(rrui_gtk_patch_editor_motion),e);
   g_signal_connect(e->canvas,"scroll-event",G_CALLBACK(rrui_gtk_patch_editor_scroll),e);
   g_signal_connect(e->canvas,"key-press-event",G_CALLBACK(rrui_gtk_patch_editor_key),e);
   GtkGesture *long_press=gtk_gesture_long_press_new(e->canvas);
   gtk_gesture_single_set_touch_only(GTK_GESTURE_SINGLE(long_press),FALSE);
   g_signal_connect(long_press,"pressed",G_CALLBACK(rrui_gtk_patch_editor_long_press),e);
   g_object_set_data_full(G_OBJECT(e->canvas),"rrui-long-press",long_press,g_object_unref);
   g_signal_connect(e->canvas,"destroy",G_CALLBACK(rrui_gtk_patch_editor_destroy),e);
   return e->canvas;
}

rrui_gtk_patch_editor_t *rrui_gtk_patch_editor_get(GtkWidget *canvas) {
   /* Use g_object_set_data on the widget rather than assuming a GTK subclass. */
   return canvas?g_object_get_data(G_OBJECT(canvas),"rrui-patch-editor"):NULL;
}
