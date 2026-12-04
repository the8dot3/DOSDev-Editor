# CWSDPMI, for DE.ZIP

DE is a 32-bit DOS program (built with DJGPP), and DOS needs a DPMI server
to run one. `CWSDPMI.EXE` is that server: when it is in DE.EXE's folder, or
in a folder on the PATH, it loads by itself as DE starts and goes when DE
ends. DOSDev has its own copy; `make package` puts this one into `DE.ZIP`,
beside `DE.EXE`, so DE by itself runs on any DOS.

- `CWSDPMI.EXE`: CWSDPMI r7, by CW Sandmann, unchanged (as its terms ask).
  It is the file DOSDev ships, from csdpmi7b.zip.
- `CWSDPMI.DOC`: its own notes and terms, which go with it.

CWSDPMI is not part of DE and has its own terms (CWSDPMI.DOC): it may be
passed on unchanged, with a note of where its source is. You have the
right to that source: csdpmi7s.zip, at
https://www.delorie.com/pub/djgpp/current/v2misc/
