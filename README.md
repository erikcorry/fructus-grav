# grav for Fructus

Planets spinning around a pulsar: xscreensaver's `grav`, by Greg Bowering, for
the [Fructus](https://github.com/erikcorry/fructus) computer. The planets are
sprites and their trails are 320x240 pixels in 8 colours.

![Planets and their trails around the pulsar](screenshot.png)

Install `fructus-toolchain` 0.3.1 or newer from the
[releases](https://github.com/erikcorry/fructus/releases), then:

```
make            # grav.bin
make run        # in a window, on the simulator
make frames     # the first five seconds as PNG files
make grav.pkg   # for the flash of a board
make flash      # onto a Model A, with fpga-icestorm's iceprog
```

The program is 4.3 KB of code and constants, of the 32 KB there is room for.
(`grav.bin` is 37 KB because it is an image of memory from address 0, and the
program starts at 32 KB.) The trails take another 25 KB of RAM.

The licence is the original's, at the top of `grav.c`.
