# Needs the fructus-toolchain package, 0.3.0 or newer:
# https://github.com/erikcorry/fructus/releases

CC     = fructus-elf-gcc
RUN    = fructus-run
CFLAGS = -O2 -Wall -Wextra

grav.bin: grav.c
	$(CC) $(CFLAGS) $< -o grav

# In a window, at the board's speed, until it is closed.
run: grav.bin
	$(RUN) $< --keyboard

# The first three seconds or so, as frames/frame-0001.png and on.  The program
# never ends, so the simulator stops it, which is exit status 125.
frames: grav.bin
	rm -rf frames
	$(RUN) $< --frames frames || [ $$? = 125 ]

clean:
	rm -rf grav grav.bin frames

.PHONY: run frames clean
