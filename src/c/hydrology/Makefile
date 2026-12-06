CC := gcc
CFLAGS := -Wall -Wextra -std=c11 -O2

# Automatically find all .c files in the current directory
SRCS := $(wildcard *.c)
OBJS := $(SRCS:.c=.o)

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
	$(CC) $(CFLAGS) -c $< -o $@

clean:
	$(RM) $(CLEAN_OBJS) $(TARGET)