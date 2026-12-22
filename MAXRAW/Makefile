CXX ?= g++
FLAGS ?= -std=c++17 -O3 -g -Wall -Wextra -Wpedantic -flto
BASE = config.cpp packet.cpp runtime.cpp
RAW = -DCS_RAW network_raw.cpp
.PHONY: all clean test
all: raw_timed raw_cycles raw_probe
raw_timed: timed.cpp $(BASE) network_raw.cpp common.hpp raw_frame.hpp raw_ring.hpp
	$(CXX) $(FLAGS) $(RAW) timed.cpp $(BASE) -o $@
raw_cycles: main.cpp controller.cpp statistics.cpp $(BASE) network_raw.cpp common.hpp raw_frame.hpp raw_ring.hpp
	$(CXX) $(FLAGS) $(RAW) main.cpp controller.cpp statistics.cpp $(BASE) -o $@
raw_probe: probe.cpp $(BASE) network_raw.cpp common.hpp raw_frame.hpp raw_ring.hpp
	$(CXX) $(FLAGS) $(RAW) probe.cpp $(BASE) -o $@
test: tests/test_raw.cpp tests/test_packet.cpp raw_frame.hpp packet.cpp common.hpp
	$(CXX) $(FLAGS) -I. tests/test_raw.cpp -o test_raw
	./test_raw
	$(CXX) $(FLAGS) -I. tests/test_packet.cpp packet.cpp -o test_packet
	./test_packet
	$(CXX) $(FLAGS) -I. tests/test_ring.cpp -o test_ring
	./test_ring
clean:
	rm -f raw_timed raw_cycles raw_probe sim_timed test_raw test_packet test_ring

# UNIX datagram simulation: not an Ethernet timing benchmark.
sim_timed: timed.cpp $(BASE) network_sim.cpp common.hpp
	$(CXX) $(FLAGS) -DCS_RAW timed.cpp $(BASE) network_sim.cpp -o $@
