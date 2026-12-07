CC := gcc
CFLAGS := -std=c11 -Wall -Wextra -Wpedantic -Werror -O2 -D_XOPEN_SOURCE=700 -D_DEFAULT_SOURCE -Iinclude
LDLIBS := -lncursesw -lpng
BUILD := build
SOURCES := src/ui/main.c src/ui/state.c src/ui/mock_data.c src/ui/components.c src/ui/graphics.c src/ui/renderer.c src/ui/input.c src/ui/sixel.c src/ui/hires.c

.PHONY: ui-demo clean
ui-demo: $(BUILD)/ui_demo

$(BUILD)/ui_demo: $(SOURCES) include/conquest/ui.h include/conquest/graphics.h include/conquest/sixel.h include/conquest/hires.h
	@mkdir -p $(BUILD)
	$(CC) $(CFLAGS) $(SOURCES) -o $@ $(LDLIBS)

clean:
	rm -rf $(BUILD)
