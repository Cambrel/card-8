/* miniz_export.h — only miniz's inflater (tinfl) is used here, under names of
 * its own so it cannot clash with the copy in the ESP32's ROM. */
#ifndef MINIZ_EXPORT
#define MINIZ_EXPORT
#endif
#define MINIZ_NO_TIME
#define MINIZ_NO_MALLOC
#define tinfl_decompress p8_tinfl_decompress
#define tinfl_decompress_mem_to_heap p8_tinfl_decompress_mem_to_heap
#define tinfl_decompress_mem_to_mem p8_tinfl_decompress_mem_to_mem
#define tinfl_decompress_mem_to_callback p8_tinfl_decompress_mem_to_callback
#define tinfl_decompressor_alloc p8_tinfl_decompressor_alloc
#define tinfl_decompressor_free p8_tinfl_decompressor_free
#define miniz_def_alloc_func p8_miniz_def_alloc_func
#define miniz_def_free_func p8_miniz_def_free_func
#define miniz_def_realloc_func p8_miniz_def_realloc_func
