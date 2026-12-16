ID := recently-added
MODULES := main
main_SOURCES := main.c

include $(SDK)/rv.mk

.PHONY: check
check:
	mkdir -p build
	cc -std=c11 -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined \
		-DRECENTLY_ADDED_HOST_TEST -I. tests/test_recent.c -o build/test
	./build/test
