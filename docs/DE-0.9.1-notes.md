# DE 0.9.1: notes

Fixes only. A review compared DE's `src/DOS.C` with `TKDOS.C` of TK, the
DOSDev Toolkit, which began from it: about two thirds of the two is the
same code under other names, and TK had fixed things since that DE
lacked. 0.9.1 takes them back, with TK's code under DE's names, and adds
a check that keeps the two together.

## What was taken from TK

1. **DOS's critical errors.** No INT 24h handler: with a drive not ready
   (an empty floppy or CD drive), DOS asked "Abort, Retry, Fail?" over DE's
   screen, and Abort ended DE without the screen put back. Now TK's
   handler: sixteen bytes of real-mode code (`crit_code`) that answer Fail
   (AL 3), or Ignore (AL 0) where DOS doesn't allow Fail. `crit_install` in
   `plat_init` and after a program; `crit_remove` before a program that
   runs on DOS's screen and at the end. A build whose output goes to a log
   keeps DE's handler: DE's screen stays, and nobody would see DOS's
   question there.

   The callers: a failed `fopen` (`buf_load`) says "Can't read FILE"; a
   failed save says "Couldn't save FILE"; `opendir` failing gives an empty
   list in the Open dialog and in Find in files; `stat` failing
   (`plat_mtime`, the check for files changed on disk) is quiet. None of
   them retries, so nothing loops.
2. **The crash handler** sets the signal's default action first, and a
   `busy` guard stops a second try: a crash while putting the screen back
   ends DE instead of looping (`crashed`, as TK's in `TKMAIN.C`).
3. **The way out** (`back_to_dos`, from `plat_done`, `atexit` and a crash):
   the BIOS's keyboard buffer emptied and its Ctrl+Break bit (0040:0071 bit
   7) cleared (`keys_clear`), DJGPP's Ctrl+C setting put back as DE found
   it, and SIGINT and the crash signals as they were. `plat_done` twice
   does nothing the second time.
4. **Leaving a screen size.** `size_back`: if DOS's own VESA mode is
   refused, text mode 3 at 25 lines, never the mode byte a VESA mode left;
   `find_sizes` offers the VGA's sizes only in text mode 3; DOS's colours
   are learnt at the start, and `dac_reset` (`mode_was_set`) puts them back
   after any mode set, even when DE showed no colours of its own.
5. **Also from the comparison** (point 6 of the review):
   - DOS in a VESA text mode (108h-10Ch) keeps its text: it was cleared.
   - A program's last screen kept at another size (it left 50 lines, DOS
     has 25) is shown as far as it fits, down to its cursor's row: it was
     cleared.
   - A program that leaves another size in the same mode (50 lines) gets
     DOS's size again before DE's (`come_back`): DE took 50 lines for its
     own and kept them.
   - `give_screen` sets DOS's mode again whenever the screen is not in
     DOS's mode and size, whatever DE thinks it left.
   - The mouse driver's pointer is hidden only by its reset: DE hid it a
     second time before a program, so a program that shows it once saw
     nothing.
   - `plat_pending` looks past Ctrl+Break's 0000h in the BIOS's buffer to a
     real key behind it.
   - The wheel's count is cleared when the screen is taken again.

Not taken, on purpose: TK refuses a command longer than 126 characters
(`TK_CMD_MAX`); DE's builds pass longer ones to DJGPP programs, which
`system` hands over whole. TK gives the wheel one step at a time and
tells double presses apart; DE gives all the steps at once, as before.
TK's character shapes and `tk_plat_peek` have no use in DE.

As TK's, the handler answers Fail when DOS allows neither Fail nor
Ignore; DOS then takes it as Abort. DOS 3.1 and later allow Fail for
every INT 21h call, which is all DE makes.

## The check

`test/tkcheck.sh` (`make test TK=../dosdev-toolkit`) compares each
function `DOS.C` and `TKDOS.C` both have, with TK's names turned into
DE's and comments and indentation set aside. Now 33 are the same and 8
differ on purpose (`take_screen`, `plat_init`, `give_screen`,
`plat_done`, `mode_was_set`, `plat_set_size`, `plat_key`,
`plat_pending`); each of those is listed with the checksum of TK's
version, and the check fails when TK's changes. Without `TK=` it is
skipped with a note. README.md, "DE's DOS layer and TK's", says how.

## Tests

`test/DOSMOCK.C` runs `DOS.C` itself against a pretend DOS (after TK's
`tests/DOSMOCK.C`): 30 checks, of which 19 failed on 0.9's `DOS.C` and
pass now: the handler in at the start, out around a program on DOS's
screen and in again after, kept for a build into a log, out at the end,
once; its sixteen bytes; Ctrl+C as found; the keyboard buffer and the
Ctrl+Break bit; the driver's pointer; a program leaving 50 lines or a
graphics mode; DOS in a VESA text mode; a refused VESA mode; mode 7;
DOS's colours after a mode set; a waiting key behind 0000h; a crash, the
default action set first, and a second crash while putting back. The
host tests: 563 passed. Both makes, all targets, no warnings.

## In DOS (DOSBox-X)

A real critical error could not be produced in DOSBox-X: its DOS answers
file calls itself and never calls INT 24h. A floppy image cut short
gave stale data, not an error; a drive with no file system, an empty CD
drive and a CD drive on a missing folder were refused by MOUNT and
IMGMOUNT. So the handler was run directly instead, in DOS, by a probe
built from `DOS.C`:

    INT 24h before 0825:12A3, while DE has the screen 16F8:0000, after 0825:12A3
    handler's answer: Fail allowed (AH=38h) -> AL=3 (3 = Fail); only Ignore allowed (AH=20h) -> AL=0 (0 = Ignore)
    fopen A:\X.C with no A: -> NULL (an error DE reports)

and the order of its install and removal is in `DOSMOCK.C`. The same
probe, made to fault after `plat_init`, put DOS's screen back and DJGPP
printed its report ("Exiting due to signal SIGSEGV", the registers and
the traceback) under it. `DE /CHECK` wrote `DE 0.9.1 ok`. DE started,
took Ctrl+C and Ctrl+Break as keys, and Alt+X left a clean prompt.

## The package

`dist/de-0.9.1.ddev` replaces `de-0.9.ddev`; its checksum is in
`dist/SHA256SUMS` (the package holds these notes, so it cannot be
written here).
