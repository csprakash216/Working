#!/bin/bash
# build_icu.sh - Size-optimised cross build of ICU4C 66.1 (works for other
#                ICU >= 64 versions) with only the languages/countries and
#                data features you need. Produces shared (.so) and/or static
#                (.a) libraries in a staging directory.
#
# How it works
#   1. Unpacks the ICU source and replaces its prebuilt data with the raw data
#      (icu4c-<ver>-data.zip) so the ICU Data Build Tool can filter it.
#   2. Writes an ICU data filter (JSON) from the settings below.
#   3. Builds ICU for the build host (tools needed to build the target data).
#   4. Cross-builds ICU for the target with the filter and size flags.
#   5. Installs into a staging dir, strips, prints a size report and the data
#      contents, and copies the licence file.
#
# Usage (every setting is an environment variable; defaults in brackets):
#   CROSS_PREFIX=aarch64-linux-gnu- SYSROOT=/opt/sysroot \
#   LOCALES="en_GB ta_IN" LIB_TYPE=shared ./build_icu.sh
#
#   ICU_SRC_TGZ        ICU source tarball            [./icu4c-66_1-src.tgz]
#   ICU_DATA_ZIP       ICU raw data zip              [./icu4c-66_1-data.zip]
#   ICU_URL_BASE       download base if the files are missing
#                      [https://github.com/unicode-org/icu/releases/download/release-66-1]
#   CROSS_PREFIX       target toolchain prefix       [aarch64-linux-gnu-]
#                      (arm-linux-gnueabihf- for 32-bit ARM; empty = native build)
#   TARGET_HOST        configure --host triplet      [derived from CROSS_PREFIX]
#   SYSROOT            target sysroot (optional)     []
#   LIB_TYPE           shared | static | both        [shared]
#   LOCALES            locales to keep; parents (en, root) are added by ICU
#                      [en_GB ta_IN]
#   LOCALE_FILTER      locale | language             [locale]
#                      locale   = exactly these locales + their parents (smallest)
#                      language = every locale of these languages (en = 100+ locales)
#   CONVERTERS         legacy charset tables to keep: a preset or ICU table names
#                      western (default) = windows-1252, ISO-8859-15, ISO-8859-2, windows-1250
#                      all               = keep every table (largest)
#                      none              = no tables (UTF-8/16/32, ISO-8859-1, US-ASCII
#                                          still work: they need no table)
#                      or names, e.g. "ibm-5348_P100-1997 ibm-923_P100-1998"
#   KEEP_DICTIONARIES  1 = keep CJK/Thai/Khmer/Lao/Burmese word dictionaries [0]
#   KEEP_TRANSLIT      1 = keep transliteration data      [0]
#   KEEP_UNAMES        1 = keep Unicode character names   [0]
#   KEEP_SPELLOUT      1 = keep number spell-out (rbnf)   [0]
#   KEEP_UNITS         1 = keep measurement unit names    [0]
#   DATA_PACKAGING     library (libicudata.so) | archive (icudt66l.dat file
#                      loaded at run time) | static (inside libicudata.a)
#                      [library for shared, static for static]
#   OPT_FLAGS          compiler optimisation         [-Os]
#   JOBS               parallel make jobs            [number of CPUs]
#   WORK_DIR           build directory               [./icu_work]
#   STAGING_DIR        install output                [./icu_staging]
#   PREFIX             install prefix on the target  [/usr]
#
# Output
#   $STAGING_DIR$PREFIX/lib      libicuuc, libicui18n, libicudata (.so and/or .a)
#   $STAGING_DIR$PREFIX/include  headers (for building WebKit)
#   $STAGING_DIR/icu_filter.json the filter that was used
#   $STAGING_DIR/LICENSE-ICU     licence text to ship (credits page)
#   $STAGING_DIR/size_report.txt sizes and the list of data items
#
# Requirements on the build host: bash, a native gcc/g++, the cross gcc/g++,
# make, python3 (ICU Data Build Tool), tar, unzip.

set -euo pipefail

# ------------------------------------------------------------- settings --
ICU_SRC_TGZ=${ICU_SRC_TGZ:-./icu4c-66_1-src.tgz}
ICU_DATA_ZIP=${ICU_DATA_ZIP:-./icu4c-66_1-data.zip}
ICU_URL_BASE=${ICU_URL_BASE:-https://github.com/unicode-org/icu/releases/download/release-66-1}
CROSS_PREFIX=${CROSS_PREFIX-aarch64-linux-gnu-}
SYSROOT=${SYSROOT:-}
LIB_TYPE=${LIB_TYPE:-shared}
LOCALES=${LOCALES:-en_GB ta_IN}
LOCALE_FILTER=${LOCALE_FILTER:-locale}
CONVERTERS=${CONVERTERS:-western}
KEEP_DICTIONARIES=${KEEP_DICTIONARIES:-0}
KEEP_TRANSLIT=${KEEP_TRANSLIT:-0}
KEEP_UNAMES=${KEEP_UNAMES:-0}
KEEP_SPELLOUT=${KEEP_SPELLOUT:-0}
KEEP_UNITS=${KEEP_UNITS:-0}
OPT_FLAGS=${OPT_FLAGS:--Os}
JOBS=${JOBS:-$(nproc 2>/dev/null || echo 4)}
WORK_DIR=$(realpath -m "${WORK_DIR:-./icu_work}")
STAGING_DIR=$(realpath -m "${STAGING_DIR:-./icu_staging}")
PREFIX=${PREFIX:-/usr}

case "$LIB_TYPE" in
   shared) DEFAULT_PACKAGING=library ;;
   static) DEFAULT_PACKAGING=static ;;
   both)   DEFAULT_PACKAGING=library ;;
   *) echo "error: LIB_TYPE must be shared, static or both"; exit 1 ;;
esac
DATA_PACKAGING=${DATA_PACKAGING:-$DEFAULT_PACKAGING}

if [ -n "$CROSS_PREFIX" ]; then
   TARGET_HOST=${TARGET_HOST:-${CROSS_PREFIX%-}}
else
   TARGET_HOST=${TARGET_HOST:-$(gcc -dumpmachine)}
fi

log() { printf '\n[build_icu] %s\n' "$*"; }
die() { printf '\n[build_icu] ERROR: %s\n' "$*" >&2; exit 1; }

# --------------------------------------------------------- tool checks --
for tool in make python3 tar unzip gcc g++; do
   command -v "$tool" >/dev/null 2>&1 || die "'$tool' not found on the build host"
done
if [ -n "$CROSS_PREFIX" ]; then
   command -v "${CROSS_PREFIX}gcc" >/dev/null 2>&1 || die "'${CROSS_PREFIX}gcc' not found (add the toolchain bin/ to PATH)"
   command -v "${CROSS_PREFIX}g++" >/dev/null 2>&1 || die "'${CROSS_PREFIX}g++' not found"
fi
python3 -c 'import sys; sys.exit(0 if sys.version_info >= (3, 5) else 1)' || die "python3 >= 3.5 is needed by the ICU Data Build Tool"

# ----------------------------------------------------------- sources --
fetch() {
   [ -f "$1" ] && return 0
   log "downloading $(basename "$1")"
   curl -fL --retry 3 -o "$1" "$ICU_URL_BASE/$(basename "$1")" || die "cannot download $(basename "$1"); place it next to the script"
}
fetch "$ICU_SRC_TGZ"
fetch "$ICU_DATA_ZIP"
ICU_SRC_TGZ=$(realpath "$ICU_SRC_TGZ")
ICU_DATA_ZIP=$(realpath "$ICU_DATA_ZIP")

log "unpacking sources into $WORK_DIR"
rm -rf "$WORK_DIR"
mkdir -p "$WORK_DIR"
tar -xzf "$ICU_SRC_TGZ" -C "$WORK_DIR"
SOURCE_DIR="$WORK_DIR/icu/source"
[ -x "$SOURCE_DIR/configure" ] || die "unexpected tarball layout (no icu/source/configure)"
# Raw data is required for filtering: replace the prebuilt data directory.
rm -rf "$SOURCE_DIR/data"
unzip -q "$ICU_DATA_ZIP" -d "$WORK_DIR/data_unpack"
mv "$WORK_DIR/data_unpack/data" "$SOURCE_DIR/data"
rm -rf "$WORK_DIR/data_unpack"

# ------------------------------------------------------- data filter --
FILTER_FILE="$WORK_DIR/icu_filter.json"
# ICU 64-67 call the list "whitelist"; ICU 68 and newer call it "includelist".
if grep -q '"includelist"' "$SOURCE_DIR/python/icutools/databuilder/filtration.py" 2>/dev/null; then
   LIST_KEY=includelist
else
   LIST_KEY=whitelist
fi
log "writing data filter $FILTER_FILE"

json_list() {   # "a b c" -> "a", "b", "c"
   local first=1 item
   for item in $1; do
      if [ $first -eq 1 ]; then printf '"%s"' "$item"; first=0; else printf ', "%s"' "$item"; fi
   done
}

case "$CONVERTERS" in
   western) CONVERTER_LIST="ibm-5348_P100-1997 ibm-923_P100-1998 ibm-912_P100-1995 ibm-5346_P100-1998" ;;
   all|none) CONVERTER_LIST="" ;;
   *) CONVERTER_LIST="$CONVERTERS" ;;
esac

{
   echo '{'
   echo '  "strategy": "subtractive",'
   echo '  "localeFilter": {'
   echo "    \"filterType\": \"$LOCALE_FILTER\","
   # locale filter: keep exactly the listed locales + their parents. Children
   # are not needed, and walking them trips an assertion in ICU 66's tool.
   [ "$LOCALE_FILTER" = locale ] && echo '    "includeChildren": false,' 
   echo "    \"$LIST_KEY\": [ $(json_list "$LOCALES") ]"
   echo '  },'
   echo '  "featureFilters": {'
   [ "$KEEP_DICTIONARIES" = 1 ] || echo '    "brkitr_dictionaries": "exclude",'
   [ "$KEEP_TRANSLIT" = 1 ]     || echo '    "translit": "exclude",'
   [ "$KEEP_UNAMES" = 1 ]       || echo '    "unames": "exclude",'
   [ "$KEEP_SPELLOUT" = 1 ]     || echo '    "rbnf_tree": "exclude",'
   [ "$KEEP_UNITS" = 1 ]        || echo '    "unit_tree": "exclude",'
   case "$CONVERTERS" in
      all)  ;;
      none) echo '    "conversion_mappings": "exclude",' ;;
      *)    echo "    \"conversion_mappings\": { \"$LIST_KEY\": [ $(json_list "$CONVERTER_LIST") ] }," ;;
   esac
   echo '    "confusables": "exclude"'
   echo '  }'
   echo '}'
} > "$FILTER_FILE"
python3 -c "import json,sys; json.load(open(sys.argv[1]))" "$FILTER_FILE" || die "generated filter is not valid JSON"
cat "$FILTER_FILE"
export ICU_DATA_FILTER_FILE="$FILTER_FILE"

# ------------------------------------------------------ common flags --
SIZE_CFLAGS="$OPT_FLAGS -ffunction-sections -fdata-sections"
SIZE_LDFLAGS="-Wl,--gc-sections -Wl,-O1 -Wl,--as-needed"
COMMON_CONFIGURE="--disable-tests --disable-samples --disable-extras --disable-layoutex --disable-icuio --disable-debug --enable-release"

case "$LIB_TYPE" in
   shared) LIB_CONFIGURE="--enable-shared --disable-static" ;;
   static) LIB_CONFIGURE="--disable-shared --enable-static" ;;
   both)   LIB_CONFIGURE="--enable-shared --enable-static" ;;
esac

# --------------------------------------------------------- host build --
HOST_BUILD="$WORK_DIR/build-host"
log "building ICU for the build host (tools for the data build) in $HOST_BUILD"
mkdir -p "$HOST_BUILD"
(
   cd "$HOST_BUILD"
   CC=gcc CXX=g++ CFLAGS="-O2" CXXFLAGS="-O2" \
      "$SOURCE_DIR/configure" $COMMON_CONFIGURE --enable-shared --disable-static \
      > configure.log 2>&1 || { tail -40 configure.log; exit 1; }
   make -j"$JOBS" > make.log 2>&1 || { tail -60 make.log; exit 1; }
) || die "host build failed (see $HOST_BUILD/*.log)"

# ------------------------------------------------------- target build --
TARGET_BUILD="$WORK_DIR/build-target"
log "cross-building ICU for $TARGET_HOST ($LIB_TYPE, data packaging $DATA_PACKAGING) in $TARGET_BUILD"
mkdir -p "$TARGET_BUILD"
SYSROOT_FLAG=""
[ -n "$SYSROOT" ] && SYSROOT_FLAG="--sysroot=$SYSROOT"
(
   cd "$TARGET_BUILD"
   CC="${CROSS_PREFIX}gcc $SYSROOT_FLAG" \
   CXX="${CROSS_PREFIX}g++ $SYSROOT_FLAG" \
   AR="${CROSS_PREFIX}ar" \
   RANLIB="${CROSS_PREFIX}ranlib" \
   CFLAGS="$SIZE_CFLAGS" \
   CXXFLAGS="$SIZE_CFLAGS" \
   LDFLAGS="$SIZE_LDFLAGS" \
      "$SOURCE_DIR/configure" \
         --host="$TARGET_HOST" \
         --with-cross-build="$HOST_BUILD" \
         --prefix="$PREFIX" \
         --with-data-packaging="$DATA_PACKAGING" \
         $LIB_CONFIGURE $COMMON_CONFIGURE \
      > configure.log 2>&1 || { tail -40 configure.log; exit 1; }
   make -j"$JOBS" > make.log 2>&1 || { tail -60 make.log; exit 1; }
   rm -rf "$STAGING_DIR"
   make install DESTDIR="$STAGING_DIR" > install.log 2>&1 || { tail -40 install.log; exit 1; }
) || die "target build failed (see $TARGET_BUILD/*.log)"

# --------------------------------------------------- strip and report --
LIB_DIR="$STAGING_DIR$PREFIX/lib"
STRIP="${CROSS_PREFIX}strip"
log "stripping"
find "$LIB_DIR" -maxdepth 1 -type f -name 'libicu*.so*' -exec "$STRIP" --strip-unneeded {} \;
find "$LIB_DIR" -maxdepth 1 -type f -name 'libicu*.a' -exec "$STRIP" --strip-debug {} \;
# Only libraries and headers belong on the target; the host tools are not needed.
rm -rf "$STAGING_DIR$PREFIX/bin" "$STAGING_DIR$PREFIX/sbin" "$STAGING_DIR$PREFIX/share/man"
# libicutu (tool utilities) and libicutest are only for ICU's own tools/tests.
rm -f "$LIB_DIR"/libicutu.* "$LIB_DIR"/libicutest.*
sed -i 's/ -licutu//; s/ -licutest//' "$LIB_DIR"/pkgconfig/*.pc 2>/dev/null || true

cp "$SOURCE_DIR/../LICENSE" "$STAGING_DIR/LICENSE-ICU"
cp "$FILTER_FILE" "$STAGING_DIR/icu_filter.json"

REPORT="$STAGING_DIR/size_report.txt"
set +e +o pipefail          # the report never fails the build
{
   echo "ICU build report"
   echo "target=$TARGET_HOST lib_type=$LIB_TYPE data_packaging=$DATA_PACKAGING locales=\"$LOCALES\" ($LOCALE_FILTER) converters=$CONVERTERS"
   echo
   echo "== files =="
   (cd "$LIB_DIR" && find . -maxdepth 1 -type f \( -name 'libicu*' -o -name '*.dat' \) -exec ls -l {} \; | awk '{printf "%10d  %s\n", $5, $9}' | sort -k2)
   find "$STAGING_DIR$PREFIX" -name 'icudt*.dat' -exec ls -l {} \; 2>/dev/null | awk '{printf "%10d  %s\n", $5, $9}' || true
   echo
   echo "== total library bytes =="
   { find "$LIB_DIR" -maxdepth 1 -type f -name 'libicu*' -printf '%s\n'; find "$STAGING_DIR$PREFIX" -name 'icudt*.dat' -printf '%s\n'; } | awk '{s+=$1} END {printf "%d bytes (%.2f MB)\n", s, s/1048576}'
   echo
   echo "== data items (from the filtered data) =="
   DATA_FILE=$(find "$TARGET_BUILD/data/out" -name 'icudt*.dat' 2>/dev/null | head -1)
   if [ -n "$DATA_FILE" ]; then
      ITEM_LIST=$(LD_LIBRARY_PATH="$HOST_BUILD/lib" "$HOST_BUILD/bin/icupkg" -l "$DATA_FILE" 2>/dev/null | sed 's#^icudt[0-9]*[lb]/##')
      echo "items per data tree:"
      printf '%s\n' "$ITEM_LIST" | awk -F/ '{print (NF == 1 ? "(main)" : $1)}' | sort | uniq -c
      echo "locales kept (main tree):"
      printf '%s\n' "$ITEM_LIST" | grep -E '^(root|[a-z]{2,3}(_[A-Za-z0-9]+)*)\.res$' | grep -v '^res_index' | sed 's/\.res$//' | sort -u | tr '\n' ' '
      echo
      echo "charset tables kept:"
      printf '%s\n' "$ITEM_LIST" | grep '\.cnv$' | tr '\n' ' '
      echo
   else
      echo "(no .dat produced for this packaging; use icupkg -l on libicudata to inspect)"
   fi
} > "$REPORT"
set -e -o pipefail
cat "$REPORT"

log "done: install tree $STAGING_DIR$PREFIX"
cat <<EOF
Next steps
  - Copy $STAGING_DIR$PREFIX/lib/libicu* to the target rootfs (and the
    headers to the sysroot for building WebKit).
  - Ship $STAGING_DIR/LICENSE-ICU on the product's open-source credits page.
  - Static users link:  -licui18n -licuuc -licudata -lstdc++ -lm -ldl -lpthread
  - Test on the box: Tamil text and line breaking, legacy-encoded pages,
    JavaScript Intl (dates/numbers) and IDN host names.
EOF
