CC ?= gcc
CFLAGS := -std=gnu11 -Wall -Wextra -Werror -g
LDFLAGS :=

ifdef SAN
CFLAGS += -fsanitize=address,undefined
LDFLAGS += -fsanitize=address,undefined
endif

BINS := server cliente cliente2

all: $(BINS)

%: %.c common.h
	$(CC) $(CFLAGS) $< -o $@ $(LDFLAGS)

clean:
	rm -f $(BINS)

.PHONY: all clean
