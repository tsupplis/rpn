#!/bin/sh
# emu_cmp.sh - compares shared scenarios between native and an Aztec build
# under emu2.  usage: sh tests/emu_cmp.sh cpm86/rpn.cmd  (or dos/rpn.exe)
# Compare lines in order, ignoring CR, blank lines and diagnostic prefix case.
E=${EMU2:-emu2}
BIN=$1
DIR=tests/cases
norm() { tr -d '\r' | grep -v '^$' | sed 's/^RPN:/rpn:/'; }

# The scalar fixture deliberately triggers errors before printing results.
# CP/M-86 combines both streams and returns 0. DOS keeps them separate.
case "$BIN" in
    *.cmd) want_rc=0 ;;
    *.exe) want_rc=1 ;;
    *) echo "usage: sh tests/emu_cmp.sh rpn.cmd|rpn.exe" >&2; exit 2 ;;
esac
cp tests/aztec/scalar.rpn emu_in.rpn || exit 1
timeout --foreground 60 "$E" "$BIN" -x emu_in.rpn >emu_out.txt 2>emu_err.txt
rc=$?
cat emu_err.txt emu_out.txt | tr -d '\r' | sed '/^$/d' >emu_az.txt
rm -f emu_err.txt emu_out.txt
if [ "$rc" != "$want_rc" ] || ! cmp -s tests/aztec/scalar.rsp emu_az.txt; then
    echo "FAIL scalar (exit $rc, expected $want_rc)"
    diff -u tests/aztec/scalar.rsp emu_az.txt
    rm -f emu_in.rpn emu_az.txt
    exit 1
fi
echo "$BIN: scalar passed"

same=0; diff_=0
for in in $DIR/*.rpn examples/*.rpn; do
    name=`basename $in .rpn`; d=`dirname $in`
    # differ by design: stdin EOF under emu2, 16-bit overflow, the upper-casing
    # of the command line on CP/M-86, and the 64 KB data segment (join_ok)
    case $name in cont_eof|overflow|bad_opt|join_ok) continue;; esac
    # Native array coverage stays in run_test.sh.
    case $name in vectors|vecedge|vecfmt|matrices|materr|map|arrline|vecmath|linsolve) continue;; esac
    args=""
    [ -f $d/$name.args ] && args=`sed "s#@#$DIR/#g" $d/$name.args`
    case "$args" in *-[xlLX]*|*@*) continue;; esac
    cp "$in" emu_in.rpn || exit 1
    want_rc=0
    [ -f "$d/$name.rc" ] && want_rc=$(cat "$d/$name.rc")
    az_rc=$want_rc
    case "$BIN" in
        *.cmd)
            # CP/M combines the streams and emu2 always returns zero.
            az_rc=0
            ./native/rpn $args -x emu_in.rpn >emu_native.out 2>&1
            native_status=$?
            timeout --foreground 60 "$E" "$BIN" $args -x emu_in.rpn >emu_aztec.out 2>&1
            az_status=$?
            : >emu_native.err
            : >emu_aztec.err ;;
        *.exe)
            ./native/rpn $args -x emu_in.rpn >emu_native.out 2>emu_native.err
            native_status=$?
            timeout --foreground 60 "$E" "$BIN" $args -x emu_in.rpn >emu_aztec.out 2>emu_aztec.err
            az_status=$? ;;
    esac
    match=yes
    for stream in out err; do
        norm <emu_native.$stream >emu_nat.txt
        norm <emu_aztec.$stream >emu_az.txt
        if ! cmp -s emu_nat.txt emu_az.txt; then
            echo "DIFF $name ($stream)"
            diff emu_nat.txt emu_az.txt | head -6
            match=no
        fi
    done
    if [ "$native_status" != "$want_rc" ] || [ "$az_status" != "$az_rc" ]; then
        echo "DIFF $name (native $native_status expected $want_rc, Aztec $az_status expected $az_rc)"
        match=no
    fi
    if [ "$match" = yes ]; then same=$((same + 1))
    else diff_=$((diff_ + 1)); fi
done
rm -f emu_in.rpn emu_nat.txt emu_az.txt emu_native.out emu_native.err emu_aztec.out emu_aztec.err
echo "$BIN: $same same, $diff_ different"
[ "$diff_" = 0 ]
