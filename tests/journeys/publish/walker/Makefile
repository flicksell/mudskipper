CXXFLAGS = -std=c++20 $(shell pkg-config --cflags trail)
LDLIBS = $(shell pkg-config --libs trail)

walker: main.cpp
	$(CXX) $(CXXFLAGS) -o $@ $< $(LDLIBS)
