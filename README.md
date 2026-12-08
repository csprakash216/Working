Subject: HbbTV EXIT key behaviour on BBC red button application – expected behaviour

Hi <Name>,

Thank you for reporting the behaviour seen on the BBC service when the user presses EXIT while the red button prompt is shown. We have checked our implementation against the HbbTV specification (ETSI TS 102 796 / HbbTV 2.0.x). The attached diagram shows each step of our flow next to the specification text that requires it.

Scenario
The user is watching a BBC broadcast service. The autostart (red button) application is running and shows the red button prompt. Without pressing the red button, the user presses EXIT. The application is terminated and then started again, so the red button prompt appears again on the same service.

Our implementation and the specification

1. Terminal terminates the application on EXIT
Clause 5.4: "Pressing the EXIT (or comparable) button terminates the application."
Table 2 (EXIT button): "Terminates a running broadcast-related application and returns to last selected broadcast service."
The EXIT key is handled by the terminal and is not passed to the application.

2. AIT is re-parsed because no channel change happened
Clause 6.2.2.3: if the only running broadcast-related application exits "without the terminal changing channel, the AIT shall be re-parsed".

3. The autostart application is restarted
Clause 6.2.2.3: "... and any autostart application shall be re-started." "It may be that the restarted application is the same one as the one that just exited."
The BBC application is still signalled as AUTOSTART in the AIT, so it is started again.

4. Red button prompt is shown again
Clause 5.3.3.2 (Red Button applications): a red button autostart application starts by showing its red button icon. The restarted BBC application therefore shows the prompt again, the same as when the user first tunes to the service.

Conclusion
Terminating the application on EXIT and restarting the autostart application on the same service is the behaviour the HbbTV specification requires. We consider this expected behaviour and not a defect.

If there is a market-specific requirement for different behaviour after EXIT (for example in the UK platform specification), please share the requirement reference and we will review it.

Best regards,
<Your name>
<Team / Company>



{
  "localeFilter": {
    "filterType": "language",
    "includelist": ["en", "ta"]
  },
  "featureFilters": {
    "translit": "exclude",
    "unames": "exclude",
    "confusables": "exclude",
    "brkitr_dictionaries": "exclude",
    "rbnf_tree": "exclude",
    "unit_tree": "exclude"
  }
}


# icu4c-66_1-src.tgz, icu4c-66_1-data.zip script pakkathula vaiyunga (illaina GitHub-la irunthu download pannum)
CROSS_PREFIX=aarch64-linux-gnu- SYSROOT=/opt/sysroot \
LOCALES="en_GB ta_IN" LIB_TYPE=shared ./build_icu.sh

# static .a
LIB_TYPE=static ./build_icu.sh
# 32-bit ARM
CROSS_PREFIX=arm-linux-gnueabihf- ./build_icu.sh


`build_icu.sh` ready. ICU 66.1-a `.so` / `.a` aa, unga mozhi/country mattum vachu, size optimize panni build pannum. Inga real ICU 66.1 source vachu run panni test panniten: **data 28.0 MB → 2.88 MB**.

**Run pannura vidham:**
```sh
# icu4c-66_1-src.tgz, icu4c-66_1-data.zip script pakkathula vaiyunga (illaina GitHub-la irunthu download pannum)
CROSS_PREFIX=aarch64-linux-gnu- SYSROOT=/opt/sysroot \
LOCALES="en_GB ta_IN" LIB_TYPE=shared ./build_icu.sh

# static .a
LIB_TYPE=static ./build_icu.sh
# 32-bit ARM
CROSS_PREFIX=arm-linux-gnueabihf- ./build_icu.sh
```

**Main settings (environment variables):**

| Setting | Default | Meaning |
|---|---|---|
| `LOCALES` | `en_GB ta_IN` | Venumaana country/language locales. Parents (`en`, `en_001`, `root`) automatic-aa serum |
| `LOCALE_FILTER` | `locale` | `language` kudutha `en`-oda 100+ locales-um serum (size athigam) |
| `LIB_TYPE` | `shared` | `shared` / `static` / `both` |
| `CONVERTERS` | `western` | windows-1252, ISO-8859-15, ISO-8859-2, windows-1250. `all` / `none` / table names kudukkalaam |
| `KEEP_DICTIONARIES` | `0` | CJK/Thai word dictionaries (pala MB). Chinese/Japanese/Thai content irunthaa `1` |
| `KEEP_TRANSLIT`, `KEEP_UNAMES`, `KEEP_SPELLOUT`, `KEEP_UNITS` | `0` | Thevai irunthaa `1` |
| `DATA_PACKAGING` | `library` | `archive` kudutha data thani `.dat` file-aa varum, relink illama maathalaam |
| `OPT_FLAGS` | `-Os` | Plus `-ffunction-sections -fdata-sections`, `--gc-sections`, strip |

**Script enna pannum:**
1. Source unpack panni, prebuilt data-va raw data-vaal replace pannum (filter panna ithu venum).
2. Unga settings-la irunthu filter JSON create pannum. ICU 66-ku `whitelist`, ICU 68+-ku `includelist` nu automatic-aa choose pannum.
3. Host build, data tools-kaaga.
4. Target cross build: `-Os`, gc-sections, tests/samples/extras/icuio/layoutex off.
5. Install, strip, ICU tool libraries (`libicutu`, `libicutest`) remove pannum. `size_report.txt`-la size, locales, charsets list varum. `LICENSE-ICU` copy pannum.

**Test results (x86 native build, inga):**

| | Size |
|---|---|
| Full ICU 66.1 data (default) | 28,035,376 bytes |
| Filtered `libicudata.so` (en_GB, ta_IN, western) | 2,880,152 bytes |
| `libicuuc` + `libicui18n` (stripped, x86) | 4.4 MB (ARM-la konjam kammi-aa irukkalaam) |

Functional test (shared-um static-um) pass aachu:
- Tamil line breaking and grapheme clusters
- en_GB collation
- windows-1252 € (0x80 → U+20AC), ISO-8859-15, UTF-8
- ta_IN date format
- IDN (`bücher.example` → `xn--bcher-kva.example`)

Shift_JIS excluded, so expected-aave fail aachu.

**Gavanikka vendiyathu:**
- **Cross build inga test aagala.** Aarch64/ARM toolchain inga illa, native build mattum run panninen. Unga Linaro 7.2.1 vachu build panni sollunga.
- Ithu ICU 66-oda bugs-ku workaround panniyirukku:
  - `includeChildren: false` set pannirukken. Illaina locale filter-la tool crash aaguthu.
  - `--disable-tools` remove panniten. Kuduthaa data build aagaama 9 KB empty stub library varuthu.
- UK HbbTV-la matha charsets-la (Greek, Cyrillic) pages vantha `CONVERTERS`-la avanga table names add pannunga, illaina `all` kudunga.
- Static-ku link order: `-licui18n -licuuc -licudata -lstdc++ -lm -ldl -lpthread`.
- WebKit build pannum pothu intha staging `include/`, `lib/`-a sysroot-la vaiyunga. Box-la Tamil text, HbbTV apps, JS `Intl` test pannunga.
