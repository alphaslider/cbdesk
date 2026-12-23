CXX      ?= g++
CXXFLAGS ?= -O2
CXXFLAGS += -std=c++17 -Wall $(shell pkg-config --cflags x11 xft imlib2)
LDLIBS    = $(shell pkg-config --libs x11 xft imlib2)
BINS      = cbwm cbdock cbclock cbconky cbfm

all: $(BINS)

%: src/%.cpp src/common.h src/menu.h src/cube.h
	$(CXX) $(CXXFLAGS) $< -o $@ $(LDLIBS)

clean:
	rm -f $(BINS)
