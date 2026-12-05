TLSF by Matthew Conte, http://tlsf.baisoku.org, BSD licence (see tlsf.c / tlsf.h headers and
https://github.com/mattconte/tlsf). Changed here: FL_INDEX_MAX = 20 for 32-bit builds, and the
public names get a p8_ prefix (tlsf.h) so they cannot clash with ESP-IDF's heap.
