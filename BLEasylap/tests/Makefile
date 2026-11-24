CXX ?= g++
CXXFLAGS ?= -std=c++17 -O0 -g -Wall -Wno-unused-function -Wno-unused-variable \
	-I stubs -I ..

.PHONY: test clean

test: ir_decoder_bounds_test
	./ir_decoder_bounds_test

ir_decoder_bounds_test: ir_decoder_bounds_test.cpp platform_stubs.cpp $(wildcard stubs/*/*.h) $(wildcard stubs/*.h)
	$(CXX) $(CXXFLAGS) -o $@ ir_decoder_bounds_test.cpp platform_stubs.cpp

clean:
	rm -f ir_decoder_bounds_test
