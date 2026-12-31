#!/bin/sh
# run-tests.sh [BUILD [SUITE...]]: pecc's tests, from the top of the tree,
# after make (make test runs it). BUILD is make's build directory (build);
# the suites, all by default:
#
#   bootstrap  pecc built by itself is itself, byte for byte (-O2)
#   pp         the preprocessor: tests/pp/*.c and *.S, -E -P against .expect
#   tests2     C programs (tests/tests2): built, run, output against .expect
#   c23        C23 features (tests/c23), -std=c23, output against .expect
#   slimcc     slimcc's C23 and GNU tests (tests/slimcc): each prints OK
#   opt        the optimizer (tests/opt/[0-9]*.c) at -O0, -O1, -O2, every
#              optimization on and every one off, with -fopt-check: output
#              against .expect (OPT_SETS=quick: -O0, -O1, -O2 and all on)
#   pc         Personal C (tests/pc): run/ through pecc -c, pecc --to-c and
#              gcc -E + pecc --to-c + gcc (clang too when there is one),
#              output and exit status against .expect; refuse/ messages;
#              restrict/ (the parameters marked restrict);
#              header/ (C calling Personal C); rt/ (the run time)
#
# Output is compared with white space runs made one space, as diff -b,
# but for pc's, compared exactly. Needs gcc (pecc links with the system's
# C library and its crt files; some tests compare with gcc) and binutils.
# Linux, x86_64 or arm64. Exits 1 when a check fails.

OPT_ONE=""
if [ "${1:-}" = --opt-one ]; then   # suite_opt's workers: run-tests.sh --opt-one BUILD NAME
    B=$2 OPT_ONE=$3
    set --
else
    B=${1:-build}
    [ $# -gt 0 ] && shift
fi
SUITES=${*:-"bootstrap pp tests2 c23 slimcc opt pc"}
TOP=$(pwd)
PECC=$TOP/$B/bin/pecc
OUTERR=$TOP/$B/tests/outerr   # a program run with its errors in its output, a signal 128 + N, no core
T=$TOP/tests
W=$TOP/$B/test
JOBS=${JOBS:-$(nproc 2>/dev/null || echo 4)}
[ -x "$PECC" ] || { echo "run-tests: no $PECC (make first)" >&2; exit 2; }
ulimit -c 0
case $(uname -m) in x86_64) ARCH=x86_64 ;; aarch64|arm64) ARCH=arm64 ;; *) ARCH=other ;; esac
export LC_ALL=C

# What fails on arm64 and is known to: x86-64's extensions and intrinsics,
# __int128, musttail, preserve_none and clang's __builtin_rotateleft (pecc
# has none of them there), the sign of a NaN and the bytes of a long
# double, which the machines have differently, and what pecc does not do
# right there yet. They run and are listed, but are not counted as failed.
KNOWN=""
[ $ARCH = arm64 ] && KNOWN="tests2/152_math_builtins c23/20_overflow_builtins slimcc/float2
    opt/10_index opt/18_fpregs opt/29_int128 opt/44_ir_vec opt/50_ir_ident opt/76_ir_rot_mul
    opt/80_ir_vex_scalar opt/82_ir_vex_lift opt/87_ir_xmm15 opt/88_ir_leaf opt/90_has_attribute
    opt/111_atomic16 opt/112_isa_macros opt/113_ir_fsign opt/114_ir_fma opt/115_ir_carry
    opt/132_ir_vec_float opt/133_ir_vla opt/134_ir_vec_fminmax opt/135_ir_fcmp_scratch
    opt/150_ir_x32 opt/151_ir_zmm opt/152_ir_mask_fold opt/153_ir_cold_call opt/154_ir_mask_chain
    opt/166_folds opt/167_rare_forms opt/168_asm opt/172_few_lanes opt/173_asm_address
    opt/201_avx_builtins opt/202_vec_move_unaligned opt/246_ymm_pressure opt/249_not_blsi_moves
    opt/254_whole_xmm opt/256_pieces opt/257_ymm_calls opt/263_joined_parts opt/266_thread_local
    opt/270_asm_operands pc/run/counters
    c23/22_constexpr_wide opt/173_check_undefined opt/227_deep_values opt/228_int128_rounds_once
    opt/229_static_from_literal opt/244_wide_and_full opt/251_frame_operands opt/269_flags_kept
    opt/224_preserve_none_spill opt/225_musttail_no_size opt/242_preserve_none_spill
    opt/245_loop_shapes opt/250_lane_shapes"

FAILS=$W/fails
KNOWNS=$W/known
if [ -z "$OPT_ONE" ]; then
    rm -rf "$W"
    mkdir -p "$W"
    : > "$FAILS"
    : > "$KNOWNS"
fi

# fail NAME [FILE]: a failed check, with the first lines of FILE
fail() {
    fa_to=$FAILS fa_word=FAIL
    for fa_k in $KNOWN; do [ "$fa_k" = "${1%% *}" ] && fa_to=$KNOWNS fa_word=KNOWN; done
    { echo "$fa_word $1"; [ -n "${2:-}" ] && [ -f "$2" ] && head -24 "$2" | sed 's/^/    /'; } >> "$fa_to"
    echo "$fa_word $1"
}
# loose FILE: white space runs one space, none at either end of a line, no
# empty lines at the end
loose() {
    awk '{ gsub(/\t/, " "); gsub(/\r/, ""); $1 = $1; a[NR] = $0 }
         END { n = NR; while (n > 0 && a[n] == "") n--; for (i = 1; i <= n; i++) print a[i] }' "$1"
}
# strip PREFIX FILE: FILE without PREFIX wherever it is, in place
strip() {
    awk -v p="$1" '{ s = ""; while ((i = index($0, p)) > 0) { s = s substr($0, 1, i - 1); $0 = substr($0, i + length(p)) } print s $0 }' "$2" > "$2.s" && mv "$2.s" "$2"
}
# compare NAME WANT GOT: GOT is WANT but for white space (a missing WANT
# is empty)
compare() {
    cm_w=$2; [ -f "$cm_w" ] || cm_w=/dev/null
    loose "$cm_w" > "$3.want"
    loose "$3" > "$3.got"
    if cmp -s "$3.want" "$3.got"; then return 0; fi
    diff -u "$3.want" "$3.got" > "$3.diff" 2>&1
    fail "$1" "$3.diff"
    return 1
}
# exact NAME WANT GOT: the same bytes
exact() {
    cm_w=$2; [ -f "$cm_w" ] || cm_w=/dev/null
    if cmp -s "$cm_w" "$3"; then return 0; fi
    diff -u "$cm_w" "$3" > "$3.diff" 2>&1
    fail "$1" "$3.diff"
    return 1
}
# run_into OUT PROGRAM ARGS...: the program's output and errors appended
# to OUT
# (sh has no local variables: each helper's own start with its initials)
run_into() { ri_o=$1; shift; "$@" >> "$ri_o" 2>&1; }
# pecc_run OUT FLAGS... -- FILE ARGS...: FILE built by pecc into NAME.exe
# here and run; OUT the build's messages and the program's output
pecc_run() {
    pr_o=$1; shift
    pr_flags=""
    while [ "$1" != "--" ]; do pr_flags="$pr_flags $1"; shift; done
    shift
    pr_f=$1; shift
    pr_n=$(basename "$pr_f" .c)
    : > "$pr_o"
    # shellcheck disable=SC2086
    if run_into "$pr_o" "$PECC" $pr_flags "$pr_f" -o "$pr_n.exe"; then run_into "$pr_o" "$OUTERR" "./$pr_n.exe" "$@"; fi
}
# pecc_dt OUT FILE FLAGS...: each "#if defined test_..." snippet of FILE
# built with it defined and run: its messages and output after a
# "[test_...]" line, "[returns N]" after a program that does not return 0
pecc_dt() {
    pd_o=$1; pd_f=$2; shift 2
    : > "$pd_o"
    pd_first=1
    for pd_n in $("$PECC" "$@" -dt -E -P "$pd_f" 2>/dev/null | sed -n 's/^\[\(test_[^]]*\)\]$/\1/p'); do
        if [ $pd_first = 1 ]; then printf '[%s]\n' "$pd_n" >> "$pd_o"; else printf '\n[%s]\n' "$pd_n" >> "$pd_o"; fi
        pd_first=0
        "$PECC" "$@" "-D$pd_n" "$pd_f" -o dt.exe > dt.msg 2>&1
        pd_st=$?
        grep -v "reference to 'main'" dt.msg >> "$pd_o"
        if [ $pd_st = 0 ]; then
            "$OUTERR" ./dt.exe >> "$pd_o"
            pd_r=$?
            [ $pd_r != 0 ] && printf '[returns %s]\n' "$pd_r" >> "$pd_o"
        fi
    done
}

suite_bootstrap() {
    d=$W/bootstrap; mkdir -p "$d"
    self="-B$B/lib/pecc -O2 -g -Wall -Wno-unused-result -Ihost -I$B/gen"
    front="peccpc.c pc/check.c pc/diag.c pc/emit.c pc/flow.c pc/lex.c pc/parse.c pc/types.c"
    # shellcheck disable=SC2086
    if "$PECC" $self -std=c23 -r -o "$B/test/bootstrap/front.o" $front > "$d/log" 2>&1 &&
       "$PECC" $self -std=c23 -o "$B/test/bootstrap/pecc" pecc.c "$B/test/bootstrap/front.o" -lm >> "$d/log" 2>&1; then
        cmp -s "$B/obj/front.o" "$d/front.o" || fail "bootstrap: the front built by pecc is not the one stage 0 built"
        cmp -s "$PECC" "$d/pecc" || fail "bootstrap: pecc built by pecc is not pecc"
    else
        fail "bootstrap: pecc does not build itself" "$d/log"
    fi
}

suite_pp() {
    d=$W/pp; mkdir -p "$d"; cd "$d" || return
    for f in "$T"/pp/*.c "$T"/pp/*.S; do
        n=$(basename "$f"); n=${n%.*}
        "$PECC" -E -P "$f" > "$n.out" 2>&1
        strip "$T/pp/" "$n.out"
        case $n in
        02) tr -d ' \t\n' < "$T/pp/02.expect" > 02.w; tr -d ' \t\n' < 02.out > 02.g
            cmp -s 02.w 02.g || fail "pp/02" ;;
        16) grep -v '^[[:space:]]*$' "$T/pp/16.expect" > 16.w; grep -v '^[[:space:]]*$' 16.out > 16.g
            compare "pp/16" 16.w 16.g ;;
        *) compare "pp/$n" "$T/pp/$n.expect" "$n.out" ;;
        esac
    done
    cd "$TOP" || exit 2
}

suite_tests2() {
    d=$W/tests2; mkdir -p "$d"; cd "$d" || return
    cp -R "$T/tests2" tests2
    for f in tests2/*.c; do
        n=$(basename "$f" .c)
        case $n in *+*) continue ;; 34_array_assignment) continue ;; esac
        if [ $ARCH != x86_64 ]; then case $n in 85_asm-outside-function|127_asm_goto) continue ;; esac; fi
        if [ $ARCH != arm64 ]; then case $n in 138_arm64_encoding|139_arm64_errors|140_arm64_extasm) continue ;; esac; fi
        flags=""
        case $n in
        76_dollars_in_identifiers) flags=-fdollars-in-identifiers ;;
        22_floating_point|24_math_library|151_math_instructions|152_math_builtins) flags=-lm ;;
        153_fp_contract) flags="-lm -ffp-contract=fast" ;;
        104_inline) flags=tests2/104+_inline.c ;;
        120_alias) flags=tests2/120+_alias.c ;;
        106_versym|124_atomic_counter|144_tls) flags=-pthread ;;
        esac
        o=$n.got
        case $n in
        60_errors_and_warnings|96_nodata_wanted|125_atomic_misc|128_atexit|139_arm64_errors)
            # shellcheck disable=SC2086
            pecc_dt "$o" "$f" $flags ;;
        31_args) pecc_run "$o" -- "$f" arg1 arg2 arg3 arg4 arg5 ;;
        46_grep) pecc_run "$o" -- "$f" '[^* ]*[:a:d: ]+\:\*-/: $' tests2/46_grep.c ;;
        146_tls_extern)
            : > "$o"
            if "$PECC" -c "$f" -o "$n-main.o" && "$PECC" -c "$f" -DDEFS -o "$n-defs.o" &&
               gcc -no-pie -Wl,-z,noexecstack "$n-main.o" "$n-defs.o" -o "$n.exe"; then
                "$OUTERR" "./$n.exe" > "$o"
            fi ;;
        148_linker_symbols)
            : > "$o"
            for t in 1 2 3 4 5 6; do
                g=$n-$t
                printf '\n--- TEST %s ---\n' "$t" >> "$o"
                run_into "$o" "$PECC" "$f" "-DTEST=$t+100" -c -fcommon -o "$g.o" &&
                run_into "$o" "$PECC" "$f" "-DTEST=$t+200" -shared -o "$g.so" -fPIC &&
                run_into "$o" "$PECC" "$f" "-DTEST=$t" -Wl,-rpath=. -o "$g.exe" "$g.o" "$g.so" -no-pie &&
                run_into "$o" "$OUTERR" "./$g.exe"
            done ;;
        *)
            # shellcheck disable=SC2086
            pecc_run "$o" $flags -- "$f" ;;
        esac
        strip "tests2/" "$o"
        compare "tests2/$n" "tests2/$n.expect" "$o"
    done
    cd "$TOP" || exit 2
}

suite_c23() {
    d=$W/c23; mkdir -p "$d"; cd "$d" || return
    for f in "$T"/c23/*.c; do
        n=$(basename "$f" .c)
        if [ "$n" = 18_errors ]; then pecc_dt "$n.got" "$f" -std=c23; else pecc_run "$n.got" -std=c23 -- "$f"; fi
        strip "$T/c23/" "$n.got"
        compare "c23/$n" "$T/c23/$n.expect" "$n.got"
    done
    cd "$TOP" || exit 2
}

suite_slimcc() {
    d=$W/slimcc; mkdir -p "$d"; cd "$d" || return
    flags="-std=c23 -w -fsigned-char"
    # shellcheck disable=SC2086
    if ! "$PECC" $flags -c "$T/slimcc/common.c" -o common.o > common.log 2>&1; then
        fail "slimcc: common.c" common.log; cd "$TOP" || exit 2; return
    fi
    for f in "$T"/slimcc/*.c; do
        n=$(basename "$f" .c)
        [ "$n" = common ] && continue
        # shellcheck disable=SC2086
        if "$PECC" $flags "-I$T/slimcc" "$f" common.o -o "$n.exe" -lm -lpthread > "$n.out" 2>&1; then
            "$OUTERR" "./$n.exe" > "$n.out"
        fi
        [ "$(tail -n 1 "$n.out")" = OK ] || fail "slimcc/$n" "$n.out"
    done
    cd "$TOP" || exit 2
}

OPTS="regs addr loops regvars inline stackshare index leafregs inplace rotate noreturn cold shortjmp checks inlinecalls inlinevoid merge fpregs inlinelocals vector ir irinline irvector irspec irprofile irshort irlayout irregs irsel irvex irloops irslp irleaf irmemv irjtab irstr irsplit irhint irguess irret irorder irwrap irsink irdispatch irrange irjoin irborrow ircallers irinduct irreturns"
# the flag sets, one a line ("-" is none)
opt_sets() {
    all=""; for o in $OPTS; do all="$all -fopt-$o"; done
    printf '%s\n' - -O0 -O1 -O2
    if [ "${OPT_SETS:-all}" = quick ]; then printf '%s\n' "-O2$all"; return; fi
    for o in $OPTS; do printf '%s\n' "-fopt-$o"; done
    printf '%s\n' "-O2$all"
    for o in $OPTS; do printf '%s\n' "-O2 -fno-opt-$o"; done
    printf '%s\n' "-O2$all -fopt-limit=0" "-O2 -fopt-range-trap" \
        "-O2 -fno-opt-ircallers -fno-opt-irinduct -fno-opt-irreturns -fopt-range-trap"
}
# one test of tests/opt at every set (run by suite_opt, several at once)
opt_one() {
    n=$1
    mkdir -p "$W/opt/$n"; cd "$W/opt/$n" || exit 2
    own=""
    case $n in
    247_*|258_*|259_*|267_*)     # AVX-512's
        grep -q avx512vl /proc/cpuinfo || { echo "opt/$n skipped (no AVX-512 here)"; return; }
        own=-march=x86-64-v4 ;;
    249_*|256_*|263_*) own=-w ;; # functions that return nothing on some path, on purpose
    esac
    opt_sets | while IFS= read -r s; do
        [ "$s" = - ] && s=""
        # shellcheck disable=SC2086
        pecc_run got $s $own -fopt-check -- "$T/opt/$n.c"
        strip "$T/opt/" got
        compare "opt/$n with: ${s:-(no flags)}" "$T/opt/$n.expect" got || break
    done
}
suite_opt() {
    mkdir -p "$W/opt"
    for f in "$T"/opt/[0-9]*.c; do basename "$f" .c; done |
        xargs -P "$JOBS" -n 1 sh "$TOP/run-tests.sh" --opt-one "$B"
}

# Personal C: messages of a refusal as compared (a system header's place
# without its line, a .pc's place without its column)
pc_messages() {
    awk '{
        line = $0; rest = line; sub(/^[ \t]+/, "", rest)
        if (substr(rest, 1, 4) != "--> ") { print line; next }
        indent = substr(line, 1, length(line) - length(rest)); where = substr(rest, 5)
        n = split(where, f, ":")
        if (substr(where, 1, 1) == "/" && n == 3) { m = split(f[1], p, "/"); print indent "--> <" p[m] ">" }
        else if (n == 3 && f[1] ~ /\.pc$/ && index(where, "<") == 0) print indent "--> " f[1] ":" f[2]
        else print line
    }' "$1"
}
# pc_built OUT EXE: the program's output, then "exit N"
pc_built() { "$OUTERR" "$2" > "$1"; echo "exit $?" >> "$1"; }

suite_pc() {
    d=$W/pc; mkdir -p "$d"
    S=$T/pc
    RT=$TOP/rt
    std=-std=gnu11
    cflags="$std -O1 -Wall -Wextra -Werror -Wno-unused-function -Wno-unused-parameter -Wno-sign-compare -fwrapv"
    peccflags="$std -O1 -Wall -Werror"
    ccs=gcc
    if command -v clang > /dev/null 2>&1; then ccs="gcc clang"; else echo "pc: clang's builds skipped (no clang)"; fi
    # the run time, with its allocation count, as the tests build it
    for cc in pecc $ccs; do
        c=$cc; [ $cc = pecc ] && c=$PECC
        fl=$cflags; [ $cc = pecc ] && fl="$std -O1"
        # shellcheck disable=SC2086
        { $c $fl -DPC_RT_COUNT -c "$RT/pcrt.c" -o "$d/pcrt-$cc.o" &&
          $c $fl -DPC_RT_COUNT -c "$RT/pcrt_threads.c" -o "$d/pcrt_threads-$cc.o" &&
          ar rcs "$d/pcrt-$cc.a" "$d/pcrt-$cc.o" "$d/pcrt_threads-$cc.o"; } > "$d/rt-$cc.log" 2>&1 ||
            fail "pc: the run time does not build with $cc" "$d/rt-$cc.log"
    done
    cd "$S" || return
    for f in run/*.pc; do
        n=$(basename "$f" .pc)
        o=$d/run-$n
        s=$std; case $n in c23*) s=-std=gnu23 ;; esac   # c23NAME.pc is built as C23
        # what these are about is what compilers warn of
        case $n in
        attributes|counters|forms|lengths) s="$s -w" ;;
        floats) s="-std=gnu23 -w" ;;   # (and gcc and clang have its auto in C23 only)
        esac
        # pecc -c
        # shellcheck disable=SC2086
        if "$PECC" $peccflags $s -c "$f" -o "$o.o" > "$o.msg" 2>&1 &&
           "$PECC" -o "$o" "$o.o" "$d/pcrt-pecc.a" -lpthread -lm >> "$o.msg" 2>&1; then
            pc_built "$o.got" "$o"
        else cp "$o.msg" "$o.got"; fi
        exact "pc/run/$n (pecc -c)" "run/$n.expect" "$o.got"
        # pecc --to-c, then pecc -c
        # shellcheck disable=SC2086
        if "$PECC" --to-c $s "$f" -o "$o-to.c" > "$o.msg" 2>&1 &&
           "$PECC" $peccflags $s -c "$o-to.c" -o "$o-to.o" >> "$o.msg" 2>&1 &&
           "$PECC" -o "$o-to" "$o-to.o" "$d/pcrt-pecc.a" -lpthread -lm >> "$o.msg" 2>&1; then
            pc_built "$o-to.got" "$o-to"
        else cp "$o.msg" "$o-to.got"; fi
        exact "pc/run/$n (pecc --to-c, pecc -c)" "run/$n.expect" "$o-to.got"
        # CC -E, pecc --to-c, CC
        for cc in $ccs; do
            # (clang's __PRETTY_FUNCTION__ is "int names(void)", gcc's and pecc's "names")
            [ "$n $cc" = "values clang" ] && continue
            # shellcheck disable=SC2086
            if $cc $s -E -idirafter "$TOP/ph" -x c "$f" -o "$o-$cc.i" > "$o.msg" 2>&1 &&
               "$PECC" --to-c "$o-$cc.i" -o "$o-$cc.c" >> "$o.msg" 2>&1 &&
               $cc $cflags $s -o "$o-$cc" "$o-$cc.c" "$d/pcrt-$cc.a" -pthread -lm >> "$o.msg" 2>&1; then
                pc_built "$o-$cc.got" "$o-$cc"
            else cp "$o.msg" "$o-$cc.got"; fi
            # (of w[n][m] gcc works m out first: the length too many is then n)
            if [ "$n $cc" = "lengths gcc" ]; then
                sed 's/^\(run\/lengths\.pc:25\):17:/\1:20:/' "$o-$cc.got" > "$o-$cc.s" && mv "$o-$cc.s" "$o-$cc.got"
            fi
            exact "pc/run/$n ($cc -E, pecc --to-c, $cc)" "run/$n.expect" "$o-$cc.got"
        done
    done
    for f in refuse/*.pc; do
        n=$(basename "$f" .pc)
        o=$d/refuse-$n
        # shellcheck disable=SC2086
        "$PECC" $peccflags -c "$f" -o "$o.o" > "$o.raw" 2>&1; echo "exit $?" >> "$o.raw"
        pc_messages "$o.raw" > "$o.got"
        exact "pc/refuse/$n (pecc -c)" "refuse/$n.expect" "$o.got"
        "$PECC" --to-c "$f" -o "$o.c" > "$o.raw" 2>&1; echo "exit $?" >> "$o.raw"
        pc_messages "$o.raw" > "$o-to.got"
        exact "pc/refuse/$n (pecc --to-c)" "refuse/$n.expect" "$o-to.got"
        { gcc $std -E -idirafter "$TOP/ph" -x c "$f" -o "$o.i" && "$PECC" --to-c "$o.i" -o "$o-gcc.c"; } > "$o.raw" 2>&1
        echo "exit $?" >> "$o.raw"
        pc_messages "$o.raw" > "$o-gcc.got"
        exact "pc/refuse/$n (gcc -E, pecc --to-c)" "refuse/$n.expect" "$o-gcc.got"
    done
    # restrict/: which parameters pecc --to-c marks restrict; the
    # definitions' lines of the C ("int r_..."), up to their body
    if "$PECC" --to-c restrict/params.pc -o "$d/restrict-params.c" > "$d/restrict.msg" 2>&1; then
        grep '^int r_' "$d/restrict-params.c" | sed 's/ {.*//; s/ *$//' > "$d/restrict-params.got"
    else cp "$d/restrict.msg" "$d/restrict-params.got"; fi
    exact "pc/restrict/params (pecc --to-c)" "restrict/params.expect" "$d/restrict-params.got"
    # header/: C calling Personal C through the .h written from a .ph
    h=$d/header; mkdir -p "$h"
    if "$PECC" --to-c header/api.ph -o "$h/api.h" > "$h/msg" 2>&1 && cmp -s "$h/api.h" header/api.h.expect; then :; else
        fail "pc/header/api.h: not as expected" "$h/msg"; fi
    "$PECC" --to-c header/uses.ph -o "$h/uses.h" > "$h/msg" 2>&1
    grep -q '#include "api.h"' "$h/uses.h" 2>/dev/null || fail "pc/header/uses.h: #include \"api.ph\" is not #include \"api.h\""
    # shellcheck disable=SC2086
    if "$PECC" $peccflags "-I$h" -o "$h/main-pecc" header/main.c header/impl.pc "$d/pcrt-pecc.a" > "$h/msg" 2>&1; then
        pc_built "$h/got" "$h/main-pecc"
    else cp "$h/msg" "$h/got"; fi
    if [ -f header/expect ]; then exact "pc/header (pecc)" header/expect "$h/got"; fi
    for cc in $ccs; do
        # shellcheck disable=SC2086
        if $cc $std -E -idirafter "$TOP/ph" -x c header/impl.pc -o "$h/impl-$cc.i" > "$h/msg" 2>&1 &&
           "$PECC" --to-c "$h/impl-$cc.i" -o "$h/impl-$cc.c" >> "$h/msg" 2>&1 &&
           $cc $cflags "-I$h" -o "$h/main-$cc" header/main.c "$h/impl-$cc.c" "$d/pcrt-$cc.a" >> "$h/msg" 2>&1; then
            pc_built "$h/got-$cc" "$h/main-$cc"
        else cp "$h/msg" "$h/got-$cc"; fi
        exact "pc/header ($cc -E, pecc --to-c, $cc)" header/expect "$h/got-$cc"
    done
    # rt/: the run time's own tests
    for f in rt/*.c; do
        n=$(basename "$f" .c)
        o=$d/rt-$n
        # shellcheck disable=SC2086
        if gcc $cflags -DPC_RT_COUNT "-I$RT" -o "$o" "$f" "$d/pcrt-gcc.a" -pthread > "$o.msg" 2>&1; then
            pc_built "$o.got" "$o"; else cp "$o.msg" "$o.got"; fi
        exact "pc/rt/$n (gcc)" "rt/$n.expect" "$o.got"
        # shellcheck disable=SC2086
        if "$PECC" $peccflags -DPC_RT_COUNT "-I$RT" -o "$o-pecc" "$f" "$d/pcrt-pecc.a" -lpthread > "$o.msg" 2>&1; then
            pc_built "$o-pecc.got" "$o-pecc"; else cp "$o.msg" "$o-pecc.got"; fi
        exact "pc/rt/$n (pecc)" "rt/$n.expect" "$o-pecc.got"
    done
    cd "$TOP" || exit 2
}

if [ -n "$OPT_ONE" ]; then
    opt_one "$OPT_ONE"
    exit 0
fi

for s in $SUITES; do
    case $s in
    bootstrap|pp|tests2|c23|slimcc|opt|pc) ;;
    *) echo "run-tests: no suite $s" >&2; exit 2 ;;
    esac
    printf 'run-tests: %s\n' "$s"
    before=$(grep -c '^FAIL' "$FAILS")
    "suite_$s"
    after=$(grep -c '^FAIL' "$FAILS")
    [ "$after" = "$before" ] && printf 'run-tests: %s passed\n' "$s"
done
for k in $KNOWN; do
    case " $SUITES " in *" ${k%%/*} "*) grep -q "^KNOWN $k" "$KNOWNS" || echo "run-tests: $k passes now: take it off KNOWN" ;; esac
done
k=$(grep -c '^KNOWN' "$KNOWNS")
[ "$k" = 0 ] || echo "run-tests: $k checks failed that are known to on $ARCH ($KNOWNS)"
n=$(grep -c '^FAIL' "$FAILS")
if [ "$n" != 0 ]; then
    echo "run-tests: $n checks failed (the first lines of each: $FAILS)"
    exit 1
fi
if [ "$k" = 0 ]; then echo "run-tests: all passed"; else echo "run-tests: all others passed"; fi
