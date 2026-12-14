# DE 0.13.0, built

These are the built files of DE 0.13.0, made by `make dist` from this
repository: the source as of commit 9cd7400.

- `de-0.13.0.ddev`: the package for DOSDev. In DOSDev: Modules > Add a
  package, pick this file. It takes the place of DOSDev's own DE.
- `DE.ZIP`: DE by itself, for any DOS (FreeDOS, MS-DOS) on a 386 or newer,
  without DOSDev: unzip it, and run BIN\DE.EXE. CWSDPMI.EXE, the DPMI server
  DE needs, is beside it in BIN: keep the two in one folder, or both in a
  folder on the PATH. The manual is DOC\DE\DE.TXT. (CWSDPMI r7 is CW
  Sandmann's, unchanged, with its notes in DOC\DE\CWSDPMI.DOC; its source
  is csdpmi7s.zip at www.delorie.com/pub/djgpp/current/v2misc/)
- `SHA256SUMS`: their checksums, to check a download: `sha256sum -c SHA256SUMS`.

To build it yourself, see the README at the top of the repository.
