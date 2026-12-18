CXX = c++
CPPFLAGS += -Isrc
CXXFLAGS += -std=c++17 -Wall -Wextra -Wpedantic
LDLIBS += -lsqlite3

CORE := src/finance.cpp src/sqlite_repository.cpp
HEADERS := src/finance.hpp src/sqlite_repository.hpp

.PHONY: all test clean

all: build/expenses

build:
	mkdir -p build

build/expenses: src/main.cpp $(CORE) $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(LDFLAGS) src/main.cpp $(CORE) $(LDLIBS) -o $@

build/tests: tests/finance_tests.cpp $(CORE) $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(LDFLAGS) tests/finance_tests.cpp $(CORE) $(LDLIBS) -o $@

test: build/tests build/expenses
	./build/tests
	sh tests/console_test.sh ./build/expenses

clean:
	rm -f build/expenses build/tests
