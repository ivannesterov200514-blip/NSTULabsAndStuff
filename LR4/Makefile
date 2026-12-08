CXX = g++
CXXFLAGS = -std=c++20 -O2 -Wall -Wextra -pthread

all: task1/race task2/products task3/readers_writers

task1/race: task1/main.cpp task1/race.cpp task1/primitives.cpp task1/race.h task1/primitives.h
	$(CXX) $(CXXFLAGS) task1/main.cpp task1/race.cpp task1/primitives.cpp -o $@

task2/products: task2/main.cpp task2/product.cpp task2/product.h
	$(CXX) $(CXXFLAGS) task2/main.cpp task2/product.cpp -o $@

task3/readers_writers: task3/main.cpp task3/readers_writers.cpp task3/readers_writers.h
	$(CXX) $(CXXFLAGS) task3/main.cpp task3/readers_writers.cpp -o $@

benchmark: task1/race_benchmark

task1/race_benchmark: task1/benchmark.cpp task1/race.cpp task1/primitives.cpp task1/race.h task1/primitives.h
	$(CXX) $(CXXFLAGS) task1/benchmark.cpp task1/race.cpp task1/primitives.cpp -o $@ -lbenchmark

clean:
	rm -f task1/race task1/race_benchmark task2/products task3/readers_writers result.txt

.PHONY: all benchmark clean
