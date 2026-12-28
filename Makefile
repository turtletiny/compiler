CXX = g++
CXXFLAGS = -std=c++23 -O1 -Wall -Wextra -MMD -MP

objects = $(patsubst src/%.cpp,build/%.o,$(wildcard src/*.cpp))

build/pacac: $(objects)
	$(CXX) -o $@ $^

build/%.o: src/%.cpp
	@mkdir -p build
	$(CXX) $(CXXFLAGS) -c -o $@ $<

-include $(objects:.o=.d)

test: build/pacac
	./tests/run.sh

.PHONY: test
