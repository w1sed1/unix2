CXX      = g++
CXXFLAGS = -std=c++17 -O2 -Wall -Wextra -pthread

all: philosophers stress_test

philosophers: dining_philosophers.cpp
	$(CXX) $(CXXFLAGS) dining_philosophers.cpp -o philosophers

stress_test: stress_test.cpp
	$(CXX) $(CXXFLAGS) stress_test.cpp -o stress_test

run: philosophers
	./philosophers

test: stress_test
	./stress_test

clean:
	rm -f philosophers stress_test

.PHONY: all run test clean
