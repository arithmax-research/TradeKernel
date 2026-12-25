CXX = g++
CXXFLAGS = -O3 -march=native -std=c++20 -pthread -Wall -Wextra
DESKTOP_LIBS = $(shell pkg-config --cflags --libs cairo cairo-xlib x11 openssl)

all: engine/tradeos-engine desktop/tradeos-desktop

engine/tradeos-engine: engine/main.cpp engine/spsc_ring.hpp engine/order_book.hpp
	$(CXX) $(CXXFLAGS) engine/main.cpp -o engine/tradeos-engine

desktop/tradeos-desktop: desktop/tradeos_desktop.cpp engine/live_feed.hpp engine/spsc_ring.hpp engine/order_book.hpp
	$(CXX) $(CXXFLAGS) desktop/tradeos_desktop.cpp $(DESKTOP_LIBS) -o desktop/tradeos-desktop

clean:
	rm -f engine/tradeos-engine desktop/tradeos-desktop

.PHONY: all clean
