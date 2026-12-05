# Card-8's core on a PC (headless, 32-bit like the ESP32). make; ./p8host ../carts/drawtest.p8
CORE   := ../core
BUILD  := build
SRCS   := $(wildcard $(CORE)/*.c $(CORE)/lua/*.c $(CORE)/lodepng/*.c $(CORE)/lexaloffle/*.c $(CORE)/miniz/*.c $(CORE)/tlsf/*.c) host.c census.c
OBJS   := $(patsubst %.c,$(BUILD)/%.o,$(subst ../,,$(SRCS)))
CC     ?= gcc
ARCH   ?= -m32
OPT    ?= -O2
CFLAGS += -MMD -MP $(ARCH) $(OPT) -g -Wall -Wno-unused-function -DP8_PORT -DP8_FIXED_SEED -DSAMPLE_RATE=22050 -DLUA_USE_POSIX '-DP8_CODE_CACHE=p8host_code_path()' '-DP8_ROM_CACHE=p8host_rom_path()' \
          '-DP8_COUNT_INSN()=(g_insns++)' '-DP8_TRACE_MEMORY(w)=p8_trace(w)' -include ../host/trace.h -include stdint.h \
          -DLODEPNG_NO_COMPILE_ENCODER -DLODEPNG_NO_COMPILE_DISK \
          -DLODEPNG_NO_COMPILE_ANCILLARY_CHUNKS -DLODEPNG_NO_COLOR_CONVERT \
          -I$(CORE) -I$(CORE)/data -I$(CORE)/lua -I$(CORE)/lodepng -I$(CORE)/lexaloffle -I$(CORE)/miniz -I$(CORE)/tlsf
LDFLAGS += $(ARCH) $(PROF) -Wl,--wrap=malloc,--wrap=calloc,--wrap=realloc,--wrap=free,--wrap=time
LIBS   := -lm -lpthread

p8host: $(OBJS)
	$(CC) $(LDFLAGS) $^ -o $@ $(LIBS)

$(BUILD)/%.o: ../%.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD)/host/host.o: host.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD)/%.o: %.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

-include $(OBJS:.o=.d)

clean:
	rm -rf $(BUILD) p8host

.PHONY: clean
