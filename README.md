Subject: C++ One Definition Rule (ODR): guide and shared library issues

Hi Team,

Please find the link below to a guide on the C++ One Definition Rule (ODR) and the problems it causes with shared libraries in our set-top box software.

Guide: https://claude.ai/artifact/2uYW5gXN8Fu8WyhS8qQ8Kt

Why this matters
ODR violations usually build without any compiler or linker error, but cause wrong values, memory corruption or crashes at run time. With shared libraries (.so) on Linux, the dynamic linker binds every exported name to the first definition in its search order, so a library can silently run another library's copy of a function.

In a small demo (two libraries with the same function name), changing only the link order changed which library's code ran, and an inline static counter was shared by both libraries. Exporting only the public API fixed both problems.

What the guide covers
- The rule: which entities may be defined once and which must be identical in every file
- How the compiler and linker handle definitions (strong, weak, COMDAT, unique symbols)
- Examples of ODR violations in one program
- ODR across shared libraries, with a diagram and the demo results
- Real-world issues: header/library version mismatch, build flag differences, duplicated static libraries, singletons, typeinfo and exceptions, C++ ABI mismatch
- Detection tools: -Wodr with LTO, AddressSanitizer, nm, LD_DEBUG, abidiff
- A prevention checklist for our code and builds
- How ODR relates to LGPL / GPL licensing (header code from copyleft libraries ending up in our binaries)

Key actions for our libraries
1. Keep all our code in our own namespace; no global names next to WebKit / WTF.
2. Build libraries with -fvisibility=hidden and export only the public API (export macro or version script).
3. Ship each third-party library once, as a shared library.
4. Use the same toolchain, headers and ABI flags for all C++ code in the image.
5. Run debug builds with AddressSanitizer ODR detection enabled.

Please review the guide and add comments directly in the document if anything is unclear or missing.

Best regards,
<Your name>
<Team / Company>


Subject: WebKitGTK 2.35.1 – File-wise licence classification of source code

Hi <Name>,

As part of the licence compliance activity for our browser, I have reviewed the WebKitGTK 2.35.1 source code file by file and classified each source file by its licence. The result is in the attached Excel sheet.

How the classification was done
- Every source file in the WebKitGTK 2.35.1 source tree (.c, .cpp, .h and related files) was taken individually.
- The licence of each file was identified from the licence header and copyright notice at the top of that file.
- Each file was then placed in one of three licence categories, described below.
- Files without a clear licence header are listed separately in the sheet for follow-up.

Licence categories

1. Permissive licences
   Licence types: BSD (2-clause and 3-clause), MIT, Apache 2.0, zlib, Boost and similar.
   Obligation: the copyright notice and licence text must be included with the product (for example on the open-source credits page). Source code release is not required, and these files may be used together with proprietary code.

2. Weak copyleft licences
   Licence types: LGPL 2.0, LGPL 2.1 and later, MPL.
   Obligation: the source code of these files, including any changes we make to them, must be made available. LGPL code must remain in a separate shared library that the user can replace, and our proprietary code must not be compiled into that library. MPL applies per file: only modified MPL files must be released.

3. Strong copyleft licences
   Licence types: GPL 2.0, GPL 3.0 and later.
   Obligation: if a GPL file is compiled or linked into our product, the combined program must be released under the GPL, including our own code. Files in this category must therefore not be part of the shipped browser binaries; they need to be confirmed as tools or tests only, or removed or replaced.

Contents of the attached sheet
- File path within the WebKitGTK 2.35.1 source tree
- Licence type found in the file header
- Licence category (Permissive / Weak copyleft / Strong copyleft)
- Remarks (for example: used only in tests or tools, modified by our team, licence header unclear)

Request
Please review the attached sheet and confirm:
- The licence category assigned to the files
- The handling of files in the strong copyleft category and files with an unclear licence
- The approach for source code release (weak copyleft) and attribution (permissive)

I am happy to walk through the sheet in a short call if that helps.

Best regards,
<Your name>
<Team / Company>


Subject: Knowledge sharing: WebKitGTK 2.35.1 source code licences (file-wise)

Hi Team,

For everyone's information, I have gone through the WebKitGTK 2.35.1 source code file by file and listed the licence of each source file. The attached Excel sheet has the complete list. This is shared for knowledge only; no action is needed.

How the list was prepared
- Every source file in the WebKitGTK 2.35.1 source tree (.c, .cpp, .h and related files) was checked individually.
- The licence of each file was taken from the licence header and copyright notice at the top of the file.
- Each file was then grouped into one of three licence categories, described below.

Licence categories

1. Permissive licences
   Licence types: BSD (2-clause and 3-clause), MIT, Apache 2.0, zlib, Boost and similar.
   What it means: the code can be used with proprietary code. Only the copyright notice and licence text need to be included with the product, for example on the open-source credits page.

2. Weak copyleft licences
   Licence types: LGPL 2.0, LGPL 2.1 and later, MPL.
   What it means: the source code of these files, including any changes made to them, has to be made available. LGPL code stays in its own shared library that can be replaced, and proprietary code must not be compiled into that library. For MPL, the rule applies per file: only modified MPL files have to be released.

3. Strong copyleft licences
   Licence types: GPL 2.0, GPL 3.0 and later.
   What it means: if a GPL file is compiled or linked into a product, the whole combined program, including proprietary code, has to be released under the GPL. Such files should not be part of shipped binaries.

What the sheet contains
- File path within the WebKitGTK 2.35.1 source tree
- Licence type found in the file header
- Licence category (Permissive / Weak copyleft / Strong copyleft)

I hope this helps when working with WebKit code or adding new files. Feel free to reach out if you have any questions.

Best regards,
<Your name>
<Team / Company>


Document ready: [Linker Map Files and Version Scripts for Shared Objects — Complete Guide](https://claude.ai/artifact/1WqppNsAFND2rRffESFf48). Inline edit pannalaam, comment podalaam. Document-la sonna 5 tools `linker_map_tools.zip`-la irukku.

**Symbol address (PC point) pathi neenga sonnathu, ithu mukkiyam:** linker map file-la ella functions-oda address-um varaathu. Test panni confirm panniten:
- **Global functions:** address-oda varum.
- **Static functions:** `-ffunction-sections`-oda build pannina `.text.<name>` section-aa mattum varum. Atha illaama build pannina map-la varave varaathu.
- **Inlined functions:** symbol-e kidaiyaathu. Debug info-la (`addr2line -i`) mattum than theriyum.

Athanaala ovvoru release build-kkum strip pannurathukku munnaadi moonu vishayam save pannanum:
1. Linker map file.
2. Symbol address map (`.sym`): static functions uttpada ella function-um, address + size-oda (kernel `System.map` maathiri).
3. Unstripped `.so` illa `.debug` file, Build ID-oda.

**Crash PC-a function-aa maathurathu:** ELF address = PC − library load base. Load base `/proc/<pid>/maps`-la file offset 0 irukkura first mapping-oda start address.

Test crash-la ithu correct-aa resolve aachu:
```
pc=0x7fcd28bcc129 → elf_address=0x1129 → static_helper at c.c:3, static_helper+0x10
```

Unga device crash log-la moonu vishayam print aaganum: PC (ARM-na LR-um), backtrace, library-oda maps line (illa load base). Build ID-um print aanaa sariyaana map file-oda match panna easy.

**Document-la irukkurathu:**
- Linker map generate panra vazhi ovvoru build system-kkum: CMake, GNU Make, Autotools/libtool, Meson, Ninja, GN, Yocto, Buildroot, Bazel, Android NDK, shell script.
- Edit panna mudiyaatha vendor build-kku compiler wrapper (`cc-with-linker-map`).
- Linker options table (bfd/gold/lld), map file padikkurathu, size per object.
- Symbol address map, PC resolution, ARM Thumb bit, return address −1 notes.
- Tools table: `ld -Map`, `nm`, `readelf`, `objdump`, `addr2line`, `llvm-symbolizer`, `gdb`, Breakpad `dump_syms`, `bloaty`.
- Version scripts (syntax, generate, use, verify), pitfalls checklist, quick reference.

**Zip-la irukkura 5 tools-um** host-la run panni check panniten (GNU ld, gold, lld, CMake, make):
- `cc-with-linker-map`: entha build system-laym ovvoru `.so`-kkum linker map.
- `make_symbol_map.sh`: already build aana `.so`-kkum symbol address map.
- `pc_to_symbol.sh`: crash PC-a function+offset, file:line-aa maathum. mawk/busybox awk-la odum.
- `map_size_by_object.py`: map file-la irunthu object-wise size.
- `generate_version_script.sh`: version script generate pannum.

Ithellam x86-64 host-la mattum test aachu, unga ARM cross toolchain-la innum run pannala. Thumb bit pathi irukkura note-um verify pannala.
