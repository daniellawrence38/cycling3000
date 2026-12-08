# CC700 build entry points. See docs/PROGRESS.md for what each target covers today.
#   make test      host C tests (plain and ASan+UBSan) and Python tool tests
#   make vectors   regenerate the test vectors from tools/reference and fail on any difference
#   make sim       build the LVGL simulator (WP4)
#   make shots     render every board scenario and the contact sheet (WP4)
#   make android   Gradle build and unit tests (WP5, WP6)
#   make fw-build  ESP-IDF build of fw/ (WP7). Never flashes anything.
#   make fw-check  recompile only our own sources for xtensa, syntax only: seconds, not minutes

PYTHON  ?= python3
JOBS    ?= $(shell nproc 2>/dev/null || echo 4)
BUILD   := build

.PHONY: all deps test test-c test-c-plain test-c-asan test-py vectors sim shots intro android fw-build fw-export fw-tonefind fw-lcdvendor fw-check clean

all: test

test: vectors test-c test-py

test-c: test-c-plain test-c-asan

deps:
	ui/deps.sh

test-c-plain: deps
	cmake -S . -B $(BUILD)/host -DCMAKE_BUILD_TYPE=Debug -DCC_SANITIZE=OFF >/dev/null
	cmake --build $(BUILD)/host -j $(JOBS)
	ctest --test-dir $(BUILD)/host --output-on-failure -j $(JOBS)

test-c-asan:
	cmake -S . -B $(BUILD)/asan -DCMAKE_BUILD_TYPE=Debug -DCC_SANITIZE=ON >/dev/null
	cmake --build $(BUILD)/asan -j $(JOBS)
	ctest --test-dir $(BUILD)/asan --output-on-failure -j $(JOBS)

test-py:
	$(PYTHON) -m pytest -q tools

vectors:
	cd tools/reference && $(PYTHON) vectors.py
	diff -u claude/cc700-test-vectors.md tools/reference/cc700-test-vectors.md
	@echo "vectors: identical to claude/cc700-test-vectors.md"

sim: deps
	cmake -S . -B $(BUILD)/host -DCMAKE_BUILD_TYPE=Debug -DCC_SANITIZE=OFF >/dev/null
	cmake --build $(BUILD)/host -j $(JOBS) --target ccsim
	@echo "run: $(BUILD)/host/ui/ccsim   (P power, A bottom left, L bottom right; see ui/README.md)"

# Every scenario of every board from the simulator, the mockups rendered for comparison (needs Node and
# Playwright), and ui/out/contact-sheet.png with each pair side by side. Each step overwrites its output.
shots: sim
	mkdir -p ui/out
	$(BUILD)/host/ui/ccsim --shots ui/out/lvgl
# Every $(CURDIR) below is quoted: the checkout can sit in a path with a space in it (it does on
# Daniel's PC, "Bike Project"), and an unquoted one makes the shell split the path and report a
# "not found" for its second word.
	cd tools/design && CC700_DESIGN_ROOT="$(CURDIR)/ui/out/design" $(PYTHON) gen.py >/dev/null
	-cd tools/design && NODE_PATH="`npm root -g`" node render_boards.js --fonts "$(CURDIR)/build/deps/node/node_modules/@fontsource" --gen "$(CURDIR)/ui/out/design/canvas/project" --out "$(CURDIR)/ui/out/mockup" >/dev/null
	$(PYTHON) tools/design/contact_sheet.py --lv ui/out/lvgl --ref ui/out/mockup --out ui/out/contact-sheet.png

# The power-on intro (QUESTIONS Q60), rendered frame by frame from the simulator, and a GIF of it for review.
intro: sim
	rm -rf ui/out/intro && mkdir -p ui/out
	$(BUILD)/host/ui/ccsim --intro ui/out/intro
	$(PYTHON) tools/design/intro_gif.py ui/out/intro ui/out/intro.gif

# Android :core and :testing (JVM). The shared protocol suite also runs against simunit, so build it
# first. cleanTest is not belt and braces: the simunit-backed tests run a C binary that Gradle does not
# know is an input, so a change to core/ leaves the test tasks UP-TO-DATE and this target reports green
# from results that predate the change. Re-running all of them costs about 35 s.
android: test-c-plain
	cd android && ./gradlew --no-daemon -q :core:cleanTest :testing:cleanTest :sync:cleanTest :core:test :testing:test :sync:test

# Every target-dependent warning in core/, ui/, hal/ and fw/ in one pass, reusing the flags the real
# build recorded (IDEAS.md I7). Needs build/fw configured once; never links and never touches hardware.
fw-check:
	$(PYTHON) tools/fw_check.py

fw-build:
	PYTHON="$(PYTHON)" sh tools/fw_build.sh

# The /CC700 read-out (FS_EMMC_MODE 4), for copying rides and logs to the PC. Never flashes anything.
fw-export:
	idf.py -C fw -B build/fw-export -DCC700_FS_EMMC_MODE=4 app 2>&1 | tee build/fw-export.log
	! grep -n "warning:" build/fw-export.log
	cp build/fw-export/cc700.bin build/fw-export/app.bin
	@echo "fw-export: build/fw-export/app.bin built (FS_EMMC_MODE 4). Nothing was flashed."

# The bell tone finder (BELL_TONE_FINDER 1, QUESTIONS Q56): each ring plays the next stock buzzer code and
# shows it on screen. Otherwise the normal firmware. Never flashes anything.
fw-tonefind:
	idf.py -C fw -B build/fw-tonefind -DCC700_BELL_TONE_FINDER=1 app 2>&1 | tee build/fw-tonefind.log
	! grep -n "warning:" build/fw-tonefind.log
	cp build/fw-tonefind/cc700.bin build/fw-tonefind/app.bin
	@echo "fw-tonefind: build/fw-tonefind/app.bin built (BELL_TONE_FINDER 1). Nothing was flashed."

# The ST7789 vendor register init (LCD_VENDOR_INIT 1, board_pins.h) for the panel A/B test. Never flashes.
fw-lcdvendor:
	idf.py -C fw -B build/fw-lcdvendor -DCC700_LCD_VENDOR_INIT=1 app 2>&1 | tee build/fw-lcdvendor.log
	! grep -n "warning:" build/fw-lcdvendor.log
	cp build/fw-lcdvendor/cc700.bin build/fw-lcdvendor/app.bin
	@echo "fw-lcdvendor: build/fw-lcdvendor/app.bin built (LCD_VENDOR_INIT 1). Nothing was flashed."

clean:
	rm -rf $(BUILD) tools/reference/cc700-test-vectors.md
