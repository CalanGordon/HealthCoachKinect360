#!/bin/sh
# lacks.sh <objdump> <program>: fails if a program has one of the vector instructions that other PowerPCs have and the console's
# processor lacks: those that multiply whole numbers, that add up a vector's own, and that pack pixels. src/four.h asks for none of
# them, but the compiler makes one of two shifts and a sum by itself: every test on GitHub's machine passes then, and only the
# console stops.
set -eu
"$1" -d "$2" | awk '
	/^[0-9a-f]+ <.*>:$/ { name = $2; next }
	/^ *[0-9a-f]+:\t/ { instructions++ }
	/\t(vmsum|vmul|vmladduhm|vmhaddshs|vmhraddshs|vsum|vpkpx|vupk[hl]px)/ {
		print "The console lacks this, in " name " " $0
		lacking++
	}
	END {
		if (!instructions)
			print "no instructions to look through"
		exit !instructions || lacking > 0
	}'
