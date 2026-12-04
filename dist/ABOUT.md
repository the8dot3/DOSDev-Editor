# DE 0.10.3, built

These are the built files of DE 0.10.3, made by `make dist` from this
repository. The package for DOSDev is as it was made from commit e5fb35b
(DE 0.10.3's source); DE.ZIP was added after, from commit 89458e9, which
changed only how these files are made: the program is the same.

- `de-0.10.3.ddev`: the package for DOSDev. In DOSDev: Modules > Add a
  package, pick this file. It takes the place of DOSDev's own DE.
- `DE.ZIP`: DE by itself, for any DOS (FreeDOS, MS-DOS) on a 386 or newer,
  without DOSDev: unzip it, and run BIN\DE.EXE. It needs CWSDPMI.EXE in the
  same folder or on the PATH (FreeDOS has it). The manual is DOC\DE\DE.TXT.
- `SHA256SUMS`: their checksums, to check a download: `sha256sum -c SHA256SUMS`.

To build it yourself, see the README at the top of the repository.
