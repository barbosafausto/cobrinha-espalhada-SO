CXX      = g++
CXXFLAGS = -std=c++20 -Wall -Wextra -pthread
LDLIBS   = -lncurses

SRCS = $(wildcard *.cpp)
OBJS = $(SRCS:.cpp=.o)

cobrinha: $(OBJS)
	$(CXX) $(CXXFLAGS) $(OBJS) -o $@ $(LDLIBS)

%.o: %.cpp game.h
	$(CXX) $(CXXFLAGS) -c $< -o $@

run: cobrinha
	./cobrinha

clean:
	rm -f $(OBJS) cobrinha

.PHONY: run clean