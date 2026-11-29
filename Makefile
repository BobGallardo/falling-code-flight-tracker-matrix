# Build the falling code flight tracker.
# Needs the rpi-rgb-led-matrix library built in RGB_LIB_DISTRIBUTION.
RGB_LIB_DISTRIBUTION ?= $(HOME)/rpi-rgb-led-matrix
RGB_LIBDIR = $(RGB_LIB_DISTRIBUTION)/lib

CXX ?= g++
CXXFLAGS ?= -O3 -Wall -Wextra
CXXFLAGS += -std=c++17 -Iinclude -Isrc -isystem $(RGB_LIB_DISTRIBUTION)/include
LDLIBS = -L$(RGB_LIBDIR) -lrgbmatrix -lrt -lm -lpthread

PREFIX ?= /usr/local
FONT_DIR = $(PREFIX)/share/falling-code-tracker/fonts

all: falling-code-tracker adsb-check

falling-code-tracker: src/main.cpp src/adsb.cpp src/web.cpp src/adsb.h src/json.h src/selector.h src/preview.h src/web.h
	$(CXX) $(CXXFLAGS) src/main.cpp src/adsb.cpp src/web.cpp -o $@ $(LDLIBS)

# Hardware-free tool that prints what the tracker sees in the feed.
adsb-check: tools/adsb-check.cpp src/adsb.cpp src/adsb.h src/json.h
	$(CXX) $(CXXFLAGS) tools/adsb-check.cpp src/adsb.cpp -o $@ -lpthread

# Simulated test of the plane-switching logic.
selector-test: tools/selector-test.cpp src/selector.h src/adsb.cpp src/adsb.h src/json.h
	$(CXX) $(CXXFLAGS) tools/selector-test.cpp src/adsb.cpp -o $@

test: selector-test
	./selector-test

install: falling-code-tracker
	install -m 755 falling-code-tracker $(PREFIX)/bin/falling-code-tracker
	install -m 755 scripts/falling-code-tracker-colors $(PREFIX)/bin/falling-code-tracker-colors
	install -d $(FONT_DIR)
	install -m 644 fonts/*.bdf $(FONT_DIR)

clean:
	rm -f falling-code-tracker adsb-check selector-test

.PHONY: all test install clean
