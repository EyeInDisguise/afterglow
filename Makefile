PREFIX ?= $(HOME)/.local
CXXFLAGS ?= -O2
APP := build/AfterglowHelper.app
CHECKED := -std=c++20 -Wall -Wextra -Werror -fsanitize=address,undefined
FRAMEWORKS := -framework CoreText -framework CoreGraphics -framework CoreFoundation

all: build/afterglow $(APP)/Contents/MacOS/afterglow-helper

build/afterglow: $(wildcard src/*)
	@mkdir -p build
	$(CXX) -std=c++20 -Wall -Wextra -Wpedantic $(CXXFLAGS) src/main.cpp $(FRAMEWORKS) -o $@

$(APP)/Contents/MacOS/afterglow-helper: $(wildcard helper/*)
	@mkdir -p $(@D)
	cp helper/Info.plist $(APP)/Contents/Info.plist
	swiftc -O -swift-version 5 helper/*.swift -o $@
	codesign --force --sign - $(APP)

build/film: tools/film.swift
	@mkdir -p build
	swiftc -O -swift-version 5 $< -o $@

test: all
	@$(CXX) $(CHECKED) tests/lyrics.cpp -o build/lyrics & \
	$(CXX) $(CHECKED) -O1 src/main.cpp $(FRAMEWORKS) -o build/afterglow-checked & wait
	@build/lyrics
	@python3 tests/player.py

# The pictures in the README
pictures: all build/film
	python3 tools/pictures.py

install: all
	mkdir -p $(PREFIX)/bin $(PREFIX)/libexec/afterglow
	cp build/afterglow $(PREFIX)/bin/
	cp -R $(APP) $(PREFIX)/libexec/afterglow/

uninstall:
	rm -f $(PREFIX)/bin/afterglow
	rm -r $(PREFIX)/libexec/afterglow

.PHONY: all test pictures install uninstall
