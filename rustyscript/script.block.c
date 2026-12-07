/* SPDX-License-Identifier: MIT */
#include "script.block.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#define BLOCK_MAX_PINS 32
#define BLOCK_NAME 64
typedef struct {
   char name[BLOCK_NAME];
   rrs_type_t type;
   rrs_script_pin_dir_t direction;
   rrs_value_t *value;
} block_pin_t;
struct rrs_script_block {
   rrs_vm_t *vm;
   char id[BLOCK_NAME];
   block_pin_t pins[BLOCK_MAX_PINS];
   size_t count;
   bool initializing;
   bool dispatching;
   unsigned budget;
   rrs_script_block_output_fn output;
   void *user;
   char error[256];
};
static bool valid_name(const char *name) {
   if (!name || !*name || strlen(name) >= BLOCK_NAME) return false;
   for (const unsigned char *p=(const unsigned char *)name; *p; p++)
      if (!((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') ||
            (*p >= '0' && *p <= '9') || *p == '_' || *p == '-' || *p == '.')) return false;
   return true;
}
static block_pin_t *find_pin(rrs_script_block_t *b,const char *name) {
   if (!b || !name) return NULL;
   for(size_t i=0;i<b->count;i++)
      if(!strcmp(b->pins[i].name,name))return &b->pins[i];
   return NULL;
}
static rrs_type_t parse_type(const char *s) {
   if (!strcmp(s,"bool")) return RRS_BOOL;
   if (!strcmp(s,"int")) return RRS_INT;
   if (!strcmp(s,"float")) return RRS_FLOAT;
   return RRS_NULL;
}
static bool type_matches(rrs_type_t type,const rrs_value_t *value) {
   if (!value) return false;
   return rrs_value_type(value)==type ||
          (type==RRS_FLOAT && rrs_value_type(value)==RRS_INT);
}
static bool same_value(rrs_type_t type,const rrs_value_t *a,const rrs_value_t *b) {
   if (!a || !b) return a==b;
   if(type==RRS_BOOL)return rrs_value_bool(a)==rrs_value_bool(b);
   if(type==RRS_INT)return rrs_value_int(a)==rrs_value_int(b);
   double x=rrs_value_type(a)==RRS_INT?(double)rrs_value_int(a):rrs_value_float(a);
   double y=rrs_value_type(b)==RRS_INT?(double)rrs_value_int(b):rrs_value_float(b);
   return x==y;
}
static rrs_value_t *pin_declare(rrs_vm_t *vm,int argc,const rrs_value_t *const argv[],void *user) {
   rrs_script_block_t *b=user;
   if (!b->initializing || argc!=2 || rrs_value_type(argv[0])!=RRS_STRING ||
       rrs_value_type(argv[1])!=RRS_STRING) {
      rrs_vm_raise(vm,"block.input/output(name, type) only during script.init");
      return NULL;
   }
   const char *name=rrs_value_string(argv[0]);
   rrs_type_t type=parse_type(rrs_value_string(argv[1]));
   if (!valid_name(name) || type==RRS_NULL || b->count==BLOCK_MAX_PINS || find_pin(b,name)) {
      rrs_vm_raise(vm,"Invalid or duplicate script block pin (max 32)");
      return NULL;
   }
   block_pin_t *p=&b->pins[b->count++];
   strcpy(p->name,name);
   p->type=type;
   /* The registration closure is identified by its separate native callback. */
   return rrs_boolean(true);
}
static rrs_value_t *pin_input_declare(rrs_vm_t *vm,int argc,const rrs_value_t *const argv[],void *user) {
   rrs_script_block_t *b=user;
   rrs_value_t *result=pin_declare(vm,argc,argv,user);
   if(result)b->pins[b->count-1].direction=RRS_SCRIPT_PIN_INPUT;
   return result;
}
static rrs_value_t *pin_output_declare(rrs_vm_t *vm,int argc,const rrs_value_t *const argv[],void *user) {
   rrs_script_block_t *b=user;
   rrs_value_t *result=pin_declare(vm,argc,argv,user);
   if(result)b->pins[b->count-1].direction=RRS_SCRIPT_PIN_OUTPUT;
   return result;
}
static rrs_value_t *pin_read(rrs_vm_t *vm,int argc,const rrs_value_t *const argv[],void *user) {
   rrs_script_block_t *b=user;
   if (argc!=1 || rrs_value_type(argv[0])!=RRS_STRING) {
      rrs_vm_raise(vm,"block.get(pin) expects a pin name");return NULL;
   }
   block_pin_t *pin=find_pin(b,rrs_value_string(argv[0]));
   if(!pin){rrs_vm_raise(vm,"Unknown block pin");return NULL;}
   return pin->value ? rrs_value_copy(pin->value) : rrs_null();
}
static rrs_value_t *pin_write(rrs_vm_t *vm,int argc,const rrs_value_t *const argv[],void *user) {
   rrs_script_block_t *b=user;
   if (argc!=2 || rrs_value_type(argv[0])!=RRS_STRING) {
      rrs_vm_raise(vm,"block.set(pin, value) expects two arguments");return NULL;
   }
   block_pin_t *pin=find_pin(b,rrs_value_string(argv[0]));
   if (!pin || pin->direction!=RRS_SCRIPT_PIN_OUTPUT || !type_matches(pin->type,argv[1])) {
      rrs_vm_raise(vm,"block.set requires a matching output pin and value type");return NULL;
   }
   if (++b->budget > 256) {
      rrs_vm_raise(vm,"Script block output budget exceeded");return NULL;
   }
   rrs_value_t *next=pin->type==RRS_FLOAT && rrs_value_type(argv[1])==RRS_INT
      ? rrs_floating((double)rrs_value_int(argv[1])) : rrs_value_copy(argv[1]);
   if (!next){rrs_vm_raise(vm,"Script block allocation failed");return NULL;}
   rrs_value_free(pin->value);pin->value=next;
   if (b->output) b->output(b->id,pin->name,pin->value,b->user);
   return rrs_boolean(true);
}
rrs_script_block_t *rrs_script_block_new(const char *instance,const char *source,
                                       rrs_script_block_output_fn output,void *user) {
   if(!valid_name(instance)||!source)return NULL;
   rrs_script_block_t *b=calloc(1,sizeof(*b));
   if(!b)return NULL;
   strcpy(b->id,instance);
   b->output=output;b->user=user;
   b->vm=rrs_vm_new();
   if(!b->vm || !rrs_vm_register_native(b->vm,"block.input",pin_input_declare,b) ||
      !rrs_vm_register_native(b->vm,"block.output",pin_output_declare,b) ||
      !rrs_vm_register_native(b->vm,"block.get",pin_read,b) ||
      !rrs_vm_register_native(b->vm,"block.set",pin_write,b) ||
      !rrs_vm_load(b->vm,source)) {
      rrs_script_block_free(b);return NULL;
   }
   b->initializing=true;
   bool ok=rrs_vm_invoke(b->vm,RRSCRIPT_EVENT,"script.init",NULL);
   b->initializing=false;
   if(!ok){rrs_script_block_free(b);return NULL;}
   return b;
}
void rrs_script_block_free(rrs_script_block_t *b) {
   if(!b)return;
   if(b->vm)rrs_vm_free(b->vm);
   for(size_t i=0;i<b->count;i++)rrs_value_free(b->pins[i].value);
   free(b);
}
const char *rrs_script_block_id(const rrs_script_block_t *b){return b?b->id:NULL;}
size_t rrs_script_block_pin_count(const rrs_script_block_t *b){return b?b->count:0;}
bool rrs_script_block_pin(const rrs_script_block_t *b,size_t index,rrs_script_pin_t *out){
   if(!b||!out||index>=b->count)return false;
   *out=(rrs_script_pin_t){b->pins[index].name,b->pins[index].direction,b->pins[index].type};
   return true;
}
const rrs_value_t *rrs_script_block_value(const rrs_script_block_t *b,const char *name){
   if(!b)return NULL;
   for(size_t i=0;i<b->count;i++)if(!strcmp(b->pins[i].name,name))return b->pins[i].value;
   return NULL;
}
const char *rrs_script_block_error(const rrs_script_block_t *b){
   return b?rrs_vm_error(b->vm):"Invalid script block";
}
bool rrs_script_block_input(rrs_script_block_t *b,const char *name,const rrs_value_t *value){
   block_pin_t *pin=find_pin(b,name);
   if(!pin || pin->direction!=RRS_SCRIPT_PIN_INPUT || !type_matches(pin->type,value) ||
      b->dispatching)return false;
   if(same_value(pin->type,pin->value,value))return true;
   rrs_value_t *snapshot=pin->type==RRS_FLOAT && rrs_value_type(value)==RRS_INT
      ? rrs_floating((double)rrs_value_int(value)) : rrs_value_copy(value);
   if(!snapshot)return false;
   rrs_value_t *event=rrs_dictionary();
   rrs_value_t *pinname=rrs_string(name);
   rrs_value_t *instance=rrs_string(b->id);
   rrs_value_t *previous=pin->value ? rrs_value_copy(pin->value):rrs_null();
   bool ok=event && pinname && instance && previous &&
      rrs_dict_put(event,"instance",instance) &&
      rrs_dict_put(event,"pin",pinname) &&
      rrs_dict_put(event,"value",snapshot) &&
      rrs_dict_put(event,"previous",previous);
   rrs_value_free(pinname);
   rrs_value_free(instance);
   rrs_value_free(previous);
   if(!ok){rrs_value_free(event);rrs_value_free(snapshot);return false;}
   /* The handler observes the new pin value through block.get() too. */
   rrs_value_t *old=pin->value;
   pin->value=snapshot;
   b->dispatching=true;b->budget=0;
   /* Event delivered into this block's private VM: no global subscription. */
   ok=rrs_vm_invoke(b->vm,RRSCRIPT_EVENT,"block.pin",event);
   b->dispatching=false;
   if(ok)rrs_value_free(old);
   else {rrs_value_free(pin->value);pin->value=old;}
   rrs_value_free(event);
   return ok;
}
