CXX ?= g++
CXXFLAGS ?= -std=c++17 -O2 -Wall -Wextra -Wpedantic -Iinclude

PLAYER_SRC = src/rules.cpp src/belief.cpp src/observation.cpp src/layout.cpp src/protocol.cpp src/strategy.cpp src/main.cpp
REFEREE_SRC = src/rules.cpp src/referee.cpp tools/referee_main.cpp
TEST_SRC = src/rules.cpp src/referee.cpp src/belief.cpp src/observation.cpp src/layout.cpp src/protocol.cpp src/strategy.cpp tests/framework_tests.cpp

all: build/junqi_player build/junqi_referee build/junqi_tests

build:
	mkdir -p build

build/junqi_player: $(PLAYER_SRC) | build
	$(CXX) $(CXXFLAGS) $(PLAYER_SRC) -o $@

build/junqi_referee: $(REFEREE_SRC) | build
	$(CXX) $(CXXFLAGS) $(REFEREE_SRC) -o $@

build/junqi_tests: $(TEST_SRC) | build
	$(CXX) $(CXXFLAGS) $(TEST_SRC) -o $@

test: all
	./build/junqi_tests
	python3 tests/arena_tests.py
	python3 tools/differential_test.py --referee build/junqi_referee

clean:
	rm -rf build

.PHONY: all test clean
