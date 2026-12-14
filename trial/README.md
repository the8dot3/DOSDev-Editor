# Trial: a debugger for DE

Not part of DE yet. This is the trial that showed debugging inside DE can
be done, kept here so the work is not lost.

- `DWARF.C`, `DWARF.H`: a reader of the debugging notes GCC writes with
  `-g` (lines, functions, variables, types). Plain C, tested on Linux.
- `DBG3.C`: a small debugger for DOS on DJGPP's libdbg and that reader:
  `DBG3 PROGRAM FILE LINE` stops at the line, steps, and prints the
  variables. Build: `i586-pc-msdosdjgpp-gcc -x c DBG3.C DWARF.C -ldbg`.
- `T.C`: the program it was tried on. `HT.C`: the reader's test on Linux.

Seen in DOSBox-X: stopping at a line, stepping over a call, continuing to
the breakpoint again, locals, a global, and the exit code, all correct on
a program built with `-g -O0`. With `-O1` the lines work and some locals
are "not kept here" at some lines, as the compiler says.
