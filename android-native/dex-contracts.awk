# Contract columns are profile, record kind, owner, detail and value.
# A star accepts one complete field. Compare flags as hex strings.
FNR == NR {
    if ($1 != requested) next
    if (NF != 5) { print "FAIL malformed " requested " expectation" > "/dev/stderr"; exit 2 }
    ++n
    negative[n] = sub(/^!/, "", $2)
    kind[n] = $2
    owner[n] = $3
    detail[n] = $4
    value[n] = $5
    next
}
{
    last = $1
    if ($1 == "complete") { ++complete; next }
    if ($1 == "invoke-super/range") $1 = "invoke-super"
    for (i = 1; i <= n; i++) {
        if (kind[i] != $1 || owner[i] != $2) continue
        if (detail[i] != "*" && detail[i] != $3) continue
        if (value[i] != "*" && ("x" value[i]) != ("x" $4)) continue
        found[i] = 1
    }
}
END {
    if (last != "complete" || complete != 1) { print "FAIL incomplete DEX records" > "/dev/stderr"; exit 1 }
    if (!n && requested != "structure") { print "FAIL unknown DEX contract " requested > "/dev/stderr"; exit 2 }
    for (i = 1; i <= n; i++) {
        if (found[i] + 0 == negative[i]) {
            print "FAIL", requested, (negative[i] ? "unexpected" : "missing"), kind[i], owner[i], detail[i], value[i] > "/dev/stderr"
            failed = 1
        }
    }
    if (failed) exit 1
}
