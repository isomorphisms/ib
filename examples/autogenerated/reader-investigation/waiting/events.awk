# Keep the app's click and status handlers intact. Replace only the foreign
# interface, resource handles and entry point for this host test.
NR==FNR { if ($1!="" && $1!="--") binding[$1]=$0; next }
/^module NativeReader$/ { print "module Main\nimport System\nimport System.File"; next }
/^data .*Reference : Type where \[external\]$/ {
  if (!inserted++) {
    print "fixture_number : IO Int32"
    print "fixture_number = do"
    print "  fflush stdout"
    print "  value ← getLine"
    print "  if value ≟ \"\" then exitFailure else pure (cast value)"
  }
  print $2 " : Type"; print $2 " = Int32"; next
}
/^%foreign "dex:/ {
  if (getline <= 0 || $2!=":") exit 1
  print
  if ($1 in binding) { print binding[$1]; delete binding[$1] }
  else {
    count=gsub(/→/,"→")
    printf "%s", $1
    for(i=0;i<count;i++) printf " _"
    if (/PrimIO/) print " = toPrim (do { putStrLn \"unexpected platform call: " $1 "\"; exitFailure })"
    else print " = assert_total (idris_crash \"unexpected metric: " $1 "\")"
  }
  next
}
/^%cg dex / || /^%export "dex:/ || /^main : IO / || /^main = pure/ {next}
{print}
END { if(!inserted || length(binding)) exit 1 }
