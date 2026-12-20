/* Host and GEM services called by the C17 application. Keep the
   argument widths identical on both sides of the language boundary. */
#ifndef CREATOR_EDITOR_SERVICES_H
#define CREATOR_EDITOR_SERVICES_H

#ifdef __cplusplus
template <typename T> struct be;
typedef be<short> creator_button;
extern "C" {
#else
typedef void creator_button;
#endif

void Fsetdta(void *transfer_area);
short Fsfirst(const char *fspec, short attribs);
short Dgetdrv(void);
long Dsetdrv(short drive);
short Dsetpath(char *path);
short Fdelete(char *fname);
long Fwrite(short handle, long count, void *buffer);
short Frename(short zero, char *oldname, char *newname);
short Dgetpath(char *path, short drive);
long Fcreate(char *fname, short attr);
long Fseek(long offset, short handle, short seekmode);
short fsel_input(char *path, char *file, creator_button *button);

short dongle_low_byte(short count, short challenge, short unused);
long clab_trap8(short service, ...);
void v_gtext(short handle, short left, short baseline, char *text);
void v_hide_c(short handle);
void v_show_c(short handle, short reset);
short Bconstat(short device);
short wind_set(short handle, short field, short first, short second, short third, short fourth);
/* GEM writes big-endian words through these pointers. The C++ host
   uses its packed wrapper, C passes the corresponding byte storage. */
#ifdef __cplusplus
typedef be<short> editor_gem_word;
#else
typedef void editor_gem_word;
#endif
struct OBJECT;
struct MFDB;
void vro_cpyfm(short handle, short mode, editor_gem_word *points, struct MFDB *source, struct MFDB *destination);
short form_do(struct OBJECT *tree, short start);
short form_dial(short flag, short start_x, short start_y, short start_width, short start_height,
                short end_x, short end_y, short end_width, short end_height);
short form_center(struct OBJECT *tree, editor_gem_word *left, editor_gem_word *top,
                  editor_gem_word *width, editor_gem_word *height);
void *Logbase(void);
void Setscreen(void *logical, void *physical, short resolution);
short evnt_multi(short flags, short clicks, short mask, short state,
                 short first, short left1, short top1, short width1, short height1,
                 short second, short left2, short top2, short width2, short height2,
                 editor_gem_word *message, short timer_low, short timer_high,
                 editor_gem_word *mouse_x, editor_gem_word *mouse_y, editor_gem_word *buttons,
                 editor_gem_word *modifiers, editor_gem_word *key, editor_gem_word *count);
long Bconin(short device);
short vsf_style(short handle, short style);
void vsl_udsty(short handle, short pattern);
short objc_draw(struct OBJECT *tree, short item, short depth, short left, short top, short width, short height);
short objc_find(struct OBJECT *tree, short item, short depth, short mouse_x, short mouse_y);
short objc_offset(struct OBJECT *tree, short item, editor_gem_word *left, editor_gem_word *top);
short graf_rubberbox(short left, short top, short min_width, short min_height,
                     editor_gem_word *width, editor_gem_word *height);
short graf_dragbox(short width, short height, short left, short top, short bound_x, short bound_y,
                   short bound_width, short bound_height, editor_gem_word *end_x, editor_gem_word *end_y);
short vswr_mode(short handle, short mode);
void vr_recfl(short handle, editor_gem_word *points);
void v_pline(short handle, short count, editor_gem_word *points);
short vsf_color(short handle, short color);
short vsf_interior(short handle, short style);
short vsl_type(short handle, short style);
short wind_update(short mode);
long xbios(short function_number, ...);
long Rsconf(short baud, short control, short ucr, short rsr, short tsr, short scr);
short menu_tnormal(struct OBJECT *tree, short title, short normal);
short Kbrate(short initial, short repeat);
long Random(void);
short form_alert(short button, const char *text);
short graf_mouse(short number, void *form);
short wind_calc(short type, short kind, short left, short top, short width, short height,
                editor_gem_word *out_x, editor_gem_word *out_y, editor_gem_word *out_width, editor_gem_word *out_height);
short wind_get(short handle, short field, editor_gem_word *first, editor_gem_word *second,
               editor_gem_word *third, editor_gem_word *fourth);
short rsrc_gaddr(short type, short index, void *address);

void linea_get_vars(void);
void megaste_cache_off(void);
void megaste_cache_restore(void);
short clab_check_trap8_handler(void);
long Fread(short handle, long count, void *buffer);
short Fclose(short handle);
void *Malloc(long size);
long Super(void *stack);
long Fopen(const char *fname, short mode);
short Getrez(void);
short vst_color(short handle, short color);
void v_clsvwk(short handle);
short appl_init(void);
short appl_exit(void);
short rsrc_load(char *fname);
short menu_bar(struct OBJECT *tree, short show);
short graf_handle(editor_gem_word *wchar, editor_gem_word *hchar,
                  editor_gem_word *wbox, editor_gem_word *hbox);
short graf_growbox(short start_x, short start_y, short start_width, short start_height,
                   short final_x, short final_y, short final_width, short final_height);
short wind_create(short kind, short x_position, short y_position, short width, short height);
short wind_open(short handle, short x_position, short y_position, short width, short height);
short wind_delete(short handle);
short wind_close(short handle);
short Dfree(void *buffer, short drive);
long Pexec(short mode, char *name, void *command, void *environment);
short Flopwr(void *buffer, long filler, short drive, short sector, short track, short side, short count);
short Flopfmt(void *buffer, long filler, short drive, short sectors, short track, short side,
              short interleave, long magic, short pattern);
void Midiws(short count, void *buffer);
void Protobt(void *buffer, long serial, short type, short executable);
void vq_key_s(short handle, editor_gem_word *status);
void vq_mouse(short handle, editor_gem_word *status, editor_gem_word *left, editor_gem_word *top);
short vst_point(short handle, short point, editor_gem_word *width, editor_gem_word *height,
                editor_gem_word *cell_width, editor_gem_word *cell_height);
void vs_clip(short handle, short flag, editor_gem_word *points);
void vs_color(short handle, short index, editor_gem_word *values);
void v_circle(short handle, short left, short top, short radius);
void v_opnvwk(editor_gem_word *input, editor_gem_word *handle, editor_gem_word *output);
short appl_write(short application, short length, void *buffer);
short appl_find(char *name);

#ifdef __cplusplus
}
#endif
#endif
