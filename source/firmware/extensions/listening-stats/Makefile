ID := listening-stats
MODULES := main
main_SOURCES := main.c scrobble.c

include $(SDK)/rv.mk

.PHONY: check
check:
	mkdir -p build
	cc -std=c11 -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined \
		-DLISTENING_STATS_HOST_TEST -I. tests/test_stats.c scrobble.c -o build/test
	./build/test
