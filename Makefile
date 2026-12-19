CXX = c++
CPPFLAGS += -Isrc
CXXFLAGS += -std=c++17 -Wall -Wextra -Wpedantic
LDLIBS += -lsqlite3
# параметры GoogleTest нужны только при сборке тестов
PKG_CONFIG ?= pkg-config
GTEST_CFLAGS = $(shell $(PKG_CONFIG) --cflags gtest_main 2>/dev/null)
GTEST_LIBS = $(shell $(PKG_CONFIG) --libs gtest_main 2>/dev/null)

CORE := src/finance.cpp src/sqlite_repository.cpp
HEADERS := src/finance.hpp src/sqlite_repository.hpp

.PHONY: all test clean

all: build/expenses

build:
	mkdir -p build

build/expenses: src/main.cpp $(CORE) $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(LDFLAGS) src/main.cpp $(CORE) $(LDLIBS) -o $@

build/tests: tests/finance_tests.cpp $(CORE) $(HEADERS) | build
	@$(PKG_CONFIG) --exists gtest_main 2>/dev/null || { printf '%s\n' 'Для make test нужны GoogleTest и pkg-config. См. README.md.' >&2; exit 1; }
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(GTEST_CFLAGS) $(LDFLAGS) tests/finance_tests.cpp $(CORE) $(LDLIBS) $(GTEST_LIBS) -o $@

test: build/tests build/expenses
	./build/tests
	sh tests/console_test.sh ./build/expenses

clean:
	rm -f build/expenses build/tests
