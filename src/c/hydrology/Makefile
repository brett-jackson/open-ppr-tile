CC := gcc
CFLAGS := -Wall -Wextra -std=c11 -O2

# Automatically find all CLI .c files
SRCS := $(wildcard *.c)
OBJS := $(SRCS:.c=.o)
BINDINGS_DIR := ../../bindings
RLIB := $(BINDINGS_DIR)/water_balance_r.so
RLIB_SRCS := $(BINDINGS_DIR)/water_balance_r.c water_balance.c crop_et.c
R_CPPFLAGS := $(shell R CMD config --cppflags)
R_LDFLAGS  := $(shell R CMD config --ldflags)
DEBUG_CFLAGS := -Wall -Wextra -std=c11 -g -O0

# Detect OS and configure platform-specific variables
ifeq ($(OS),Windows_NT)
    TARGET := hydrology_task.exe
    RM := del /Q /F
    # Fix path slashes for Windows del command
    CLEAN_OBJS := $(subst /,\,$(OBJS))
    LDFLAGS := 
else
    UNAME_S := $(shell uname -s)
    TARGET := hydrology_task.bin
    RM := rm -f
    CLEAN_OBJS := $(OBJS)
    
    ifeq ($(UNAME_S),Linux)
        LDFLAGS := -lm -leccodes
        RLIB_DEBUG_FLAGS := -shared -lm
    endif
    ifeq ($(UNAME_S),Darwin)
        # macOS specific flags (e.g., frameworks)
        CFLAGS += -I/opt/homebrew/include
        DEBUG_CFLAGS += -I/opt/homebrew/include
        LDFLAGS := -L/opt/homebrew/lib -leccodes
        RLIB_DEBUG_FLAGS := -dynamiclib -undefined dynamic_lookup -Wl,-headerpad_max_install_names
    endif
endif

.PHONY: all rlib debug debug-rlib clean

all: $(TARGET) $(RLIB)

rlib: $(RLIB)

$(RLIB): $(RLIB_SRCS) water_balance.h crop_et.h constants.h
	PKG_CPPFLAGS="-I." PKG_CFLAGS="$(CFLAGS)" R CMD SHLIB -o $@ $(RLIB_SRCS)

debug:
	$(foreach f,$(SRCS),$(CC) $(DEBUG_CFLAGS) -c $(f) -o $(f:.c=.debug.o) &&) true
	$(CC) $(DEBUG_CFLAGS) -o $(TARGET) $(SRCS:.c=.debug.o) $(LDFLAGS)
ifeq ($(UNAME_S),Darwin)
	dsymutil $(TARGET)
endif
	$(RM) $(SRCS:.c=.debug.o)

debug-rlib:
	$(foreach f,$(RLIB_SRCS),$(CC) $(DEBUG_CFLAGS) -I. -fPIC $(R_CPPFLAGS) -c $(f) -o $(f:.c=.rdebug.o) &&) true
	$(CC) $(DEBUG_CFLAGS) -fPIC $(RLIB_DEBUG_FLAGS) -o $(RLIB) $(RLIB_SRCS:.c=.rdebug.o) $(R_LDFLAGS)
ifeq ($(UNAME_S),Darwin)
	dsymutil $(RLIB)
endif
	$(RM) $(RLIB_SRCS:.c=.rdebug.o)

$(TARGET): $(OBJS)
	$(CC) $(CFLAGS) -o $@ $^ $(LDFLAGS)

%.o: %.c
	$(CC) $(CFLAGS) -c $< -o $@

clean:
	$(RM) $(CLEAN_OBJS) $(TARGET) $(RLIB) $(BINDINGS_DIR)/water_balance_r.o *.debug.o *.rdebug.o $(BINDINGS_DIR)/*.rdebug.o
	rm -rf $(TARGET).dSYM $(RLIB).dSYM