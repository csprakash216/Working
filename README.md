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
