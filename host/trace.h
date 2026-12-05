/* trace.h — the PC build's memory trace points (P8_TRACE_MEMORY in the core) */
void p8_trace(const char *where);
/* the cache files of this run (one pair per process, so runs can go side by side) */
const char *p8host_code_path(void);
const char *p8host_rom_path(void);
