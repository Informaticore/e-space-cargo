CXX ?= g++
CXXFLAGS = -std=c++17 -O2 -Wall -pthread -Icore $(shell pkg-config --cflags libmosquitto 2>/dev/null)
LIBS = -lmosquitto $(shell pkg-config --libs libmosquitto 2>/dev/null)

universe: native/main.cpp core/ship.cpp core/*.h native/httplib.h
	$(CXX) $(CXXFLAGS) native/main.cpp core/ship.cpp -o universe $(LIBS)

clean:
	rm -f universe
