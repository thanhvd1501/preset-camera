#include <stdio.h>
#include <stdlib.h>
#include <setjmp.h>
#include <jpeglib.h>
#include <jerror.h>
#include <limits.h>

// Keep libjpeg's error jumps inside C, never across C++ resource owners.
struct StripEncoder {
    struct jpeg_compress_struct jpeg;
    struct jpeg_error_mgr errors;
    struct jpeg_destination_mgr destination;
    jmp_buf recovery;
    size_t capacity;
    unsigned char* output;
    unsigned long length;
};
typedef struct StripEncoder StripEncoder;
static void on_error(j_common_ptr common) {
    StripEncoder* encoder=(StripEncoder*)common;
    longjmp(encoder->recovery,1);
}
// The owner always holds the current allocation, including an aborted strip encode.
static void start_output(j_compress_ptr jpeg) {
    StripEncoder* e=(StripEncoder*)jpeg;
    e->capacity=65536;
    e->output=malloc(e->capacity);
    if (!e->output) ERREXIT1(jpeg,JERR_OUT_OF_MEMORY,0);
    e->destination.next_output_byte=e->output;
    e->destination.free_in_buffer=e->capacity;
}
static boolean grow_output(j_compress_ptr jpeg) {
    StripEncoder* e=(StripEncoder*)jpeg;
    size_t used=e->capacity;
    if (used>INT_MAX/2) ERREXIT1(jpeg,JERR_OUT_OF_MEMORY,0);
    unsigned char* next=realloc(e->output,used*2);
    if (!next) ERREXIT1(jpeg,JERR_OUT_OF_MEMORY,0);
    e->output=next;
    e->capacity=used*2;
    e->destination.next_output_byte=next+used;
    e->destination.free_in_buffer=used;
    return TRUE;
}
static void end_output(j_compress_ptr jpeg) {
    StripEncoder* e=(StripEncoder*)jpeg;
    e->length=(unsigned long)(e->capacity-e->destination.free_in_buffer);
}
void releaseStrips(StripEncoder* e) {
    if (!e) return;
    jpeg_destroy_compress(&e->jpeg);
    free(e->output);
    free(e);
}
StripEncoder* beginStrips(int width,int height,int quality,int full) {
    StripEncoder* e=calloc(1,sizeof(*e));
    if (!e) return NULL;
    e->jpeg.err=jpeg_std_error(&e->errors);
    e->errors.error_exit=on_error;
    if (setjmp(e->recovery)) { releaseStrips(e); return NULL; }
    jpeg_create_compress(&e->jpeg);
    e->destination.init_destination=start_output;
    e->destination.empty_output_buffer=grow_output;
    e->destination.term_destination=end_output;
    e->jpeg.dest=&e->destination;
    e->jpeg.image_width=width;
    e->jpeg.image_height=height;
    e->jpeg.input_components=4;
    e->jpeg.in_color_space=JCS_EXT_RGBX;
    jpeg_set_defaults(&e->jpeg);
    e->jpeg.comp_info[0].h_samp_factor=full ? 1 : 2;
    e->jpeg.comp_info[0].v_samp_factor=full ? 1 : 2;
    jpeg_set_quality(&e->jpeg,quality,TRUE);
    e->jpeg.dct_method=JDCT_FASTEST;
    jpeg_start_compress(&e->jpeg,TRUE);
    return e;
}
int writeStrip(StripEncoder* e,unsigned char* pixels,int pitch,int rows) {
    if (setjmp(e->recovery)) return 0;
    for (int y=0;y<rows;++y) {
        JSAMPROW row=pixels+(size_t)y*pitch;
        if (jpeg_write_scanlines(&e->jpeg,&row,1)!=1) return 0;
    }
    return 1;
}
int finishStrips(StripEncoder* e,unsigned char** jpeg,unsigned long* length) {
    if (setjmp(e->recovery)) return 0;
    jpeg_finish_compress(&e->jpeg);
    *jpeg=e->output;
    *length=e->length;
    e->output=NULL;
    return 1;
}
