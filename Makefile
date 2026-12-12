CC ?= gcc
CFLAGS ?= -std=c99 -O2 -Wall -Wextra -Werror -Isrc
LDLIBS = -lm

all: test sim

build:
	mkdir -p build

build/test_ph_taik: tests/test_ph_taik.c src/ph_taik.c src/ph_taik.h | build
	$(CC) $(CFLAGS) tests/test_ph_taik.c src/ph_taik.c -o $@ $(LDLIBS)

build/virtual_patient: sim/virtual_patient.c src/ph_taik.c src/ph_taik.h | build
	$(CC) $(CFLAGS) sim/virtual_patient.c src/ph_taik.c -o $@ $(LDLIBS)

test: build/test_ph_taik
	./build/test_ph_taik

sim: build/virtual_patient
	./build/virtual_patient > build/day.csv
	./build/virtual_patient 0.6 > build/day_damaged_insulin.csv

clean:
	rm -rf build

.PHONY: all test sim clean
