CXX = g++
CXXFLAGS = -O3 -march=native -std=c++20 -pthread -Wall -Wextra

all: tradeos-engine

tradeos-engine: main.cpp spsc_ring.hpp order_book.hpp
	$(CXX) $(CXXFLAGS) main.cpp -o tradeos-engine

bench: tradeos-engine
	./tradeos-engine --ticks 2000000

clean:
	rm -f tradeos-engine

.PHONY: all bench clean
