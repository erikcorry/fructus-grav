# Needs the fructus-toolchain package, 0.3.1 or newer:
# https://github.com/erikcorry/fructus/releases

CC     = fructus-elf-gcc
CFLAGS = -O2 -Wall -Wextra

grav.bin: grav.c
	$(CC) $(CFLAGS) $< -o grav

# On the simulator, in a window, at the board's speed, until it is closed.
run: grav.bin
	fructus-run $< --keyboard

# The first five seconds as frames/frame-0001.png and on.
frames: grav.bin
	rm -rf frames
	fructus-run $< --frames frames --max-frames 300

# For the flash of a board, with what grav.json says of it for the chooser.
grav.pkg: grav.json icon.ppm grav.bin
	fructus-package $< -o $@

# Onto a Fructus Model A, over USB: section 9, or make flash SECTION=10.
SECTION = 9
flash: grav.pkg
	fructus-flash-section --data $(SECTION) $<

clean:
	rm -rf grav grav.bin grav.pkg frames

.PHONY: run frames flash clean
