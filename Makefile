# Izvještaj (LV2): C++17, g++ -O2. Na macOS-u je "g++" zapravo Apple clang;
# drugi kompajler: make CXX=clang++ ili make CXX=g++-15
CXX = g++
CXXFLAGS = -std=c++17 -O2 -Wall -Wextra -pedantic
# Sanitizeri + provjera granica u standardnoj biblioteci (libstdc++ i libc++)
SANFLAGS = -std=c++17 -O1 -g -fno-omit-frame-pointer -fsanitize=address,undefined -Wall -Wextra -pedantic \
           -D_GLIBCXX_ASSERTIONS -D_LIBCPP_HARDENING_MODE=_LIBCPP_HARDENING_MODE_DEBUG

BUILD = build
HEADERS = $(wildcard include/*.hpp)
# Na Windowsu (MSYS2/MinGW): make plots PYTHON=.venv/Scripts/python
PYTHON = .venv/bin/python

.PHONY: all test test-sanitize bench bench-quick plots venv clean

all: $(BUILD)/bench $(BUILD)/test

$(BUILD):
	mkdir -p $(BUILD)

$(BUILD)/bench: src/bench.cpp $(HEADERS) | $(BUILD)
	$(CXX) $(CXXFLAGS) -DNDEBUG -DBUILD_FLAGS='"$(CXXFLAGS) -DNDEBUG"' -Iinclude $< -o $@

$(BUILD)/test: src/test.cpp $(HEADERS) | $(BUILD)
	$(CXX) $(CXXFLAGS) -Iinclude $< -o $@

$(BUILD)/test-sanitize: src/test.cpp $(HEADERS) | $(BUILD)
	$(CXX) $(SANFLAGS) -Iinclude $< -o $@

test: $(BUILD)/test
	./$(BUILD)/test

test-sanitize: $(BUILD)/test-sanitize
	./$(BUILD)/test-sanitize

# Prva mjerenja (LV3): n od 10^3 do 10^6, obje raspodjele, 5 seed-ova
bench: $(BUILD)/bench
	./$(BUILD)/bench --out results/lv3.csv

bench-quick: $(BUILD)/bench
	./$(BUILD)/bench --quick --out results/quick.csv

venv:
	python3 -m venv .venv
	$(PYTHON) -m pip install -r scripts/requirements.txt

plots:
	$(PYTHON) scripts/plot.py results/lv3.csv results/plots

clean:
	rm -rf $(BUILD)
