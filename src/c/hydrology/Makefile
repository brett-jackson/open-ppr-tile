CC := gcc
CFLAGS := -Wall -Wextra -std=c11
DEFINES ?= -DDATA_PATH=\"../../../data/radar_precip/stage4_24h/2022/ST4.2022060112.24h.grib\"
# Automatically find all .c files in the current directory
SRCS := $(wildcard *.c)
OBJS := $(SRCS:.c=.o)

# Detect OS and configure platform-specific variables
ifeq ($(OS),Windows_NT)
    TARGET := hydrology.exe
    RM := del /Q /F
    # Fix path slashes for Windows del command
    CLEAN_OBJS := $(subst /,\,$(OBJS))
    LDFLAGS := 
else
    UNAME_S := $(shell uname -s)
    TARGET := hydrology.bin
    RM := rm -f
    CLEAN_OBJS := $(OBJS)
    
    ifeq ($(UNAME_S),Linux)
        LDFLAGS := -lm -leccodes
    endif
    ifeq ($(UNAME_S),Darwin)
        # macOS specific flags (e.g., frameworks)
		CFLAGS += -I/opt/homebrew/include 
        LDFLAGS := -L/opt/homebrew/lib -leccodes
    endif
endif

.PHONY: all clean

all: $(TARGET)

$(TARGET): $(OBJS)
	$(CC) $(CFLAGS) -o $@ $^ $(LDFLAGS)

%.o: %.c
	$(CC) $(CFLAGS) -c $< -o $@ $(DEFINES)

clean:
	$(RM) $(CLEAN_OBJS) $(TARGET)