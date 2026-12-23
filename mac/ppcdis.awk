# mac/ppcdis.awk: a PowerPC disassembler for reading the console's own code on the Mac, in awk as nothing may be
# installed here. It covers what a compiler emits for the Xbox 360's CPU; most of VMX and anything else it doesn't know
# print as .long. Run it on the files mac/pull.sh fetched into local/, never on anything in the repository.
#
#   xxd -p -c 4 code.bin | awk -f mac/ppcdis.awk -v base=80040000 [-v from=8007A790 -v to=8007A900] [-v symbols=file]
#
# Input: one big-endian word a line, as 8 hex digits. base is the address of the first word; from and to (hex, to
# exclusive) pick a range; symbols is a file of "<hex address> <name>" lines, which name branch targets and the
# addresses that lis/addi, lis/ori and lis/lwz pairs build.
#
# One true awk has no bit operations, so fields come out by division.

function hex(text,    i, value, digit) {
	value = 0
	text = tolower(text)
	sub(/^0x/, "", text)
	for (i = 1; i <= length(text); i++) {
		digit = index("0123456789abcdef", substr(text, i, 1)) - 1
		if (digit < 0)
			return -1
		value = value * 16 + digit
	}
	return value
}

function h8(value) { return sprintf("%08X", value) }

function signed16(value) { return value >= 32768 ? value - 65536 : value }

function reg(n) { return "r" n }

# A displacement and a base register, as 0x10(r3) or -0x8(r1).
function mem(displacement, base_register) {
	if (displacement < 0)
		return sprintf("-0x%X(r%d)", -displacement, base_register)
	return sprintf("0x%X(r%d)", displacement, base_register)
}

function imm_text(value) {
	if (value < 0)
		return sprintf("-0x%X", -value)
	return sprintf("0x%X", value)
}

function named(address) {
	if (address in symbol)
		return h8(address) " <" symbol[address] ">"
	return h8(address)
}

# Forgets what a register was known to hold.
function clobber(n) { delete known[n] }

function cond_name(bo, bi,    bit, sense) {
	bit = bi % 4
	sense = int(bo / 4) % 4
	if (int(bo / 4) == 3)
		return substr("lt gt eq so", bit * 3 + 1, 2)
	if (int(bo / 4) == 1)
		return substr("ge le ne ns", bit * 3 + 1, 2)
	return ""
}

function cr_prefix(bi) { return int(bi / 4) ? "cr" int(bi / 4) "," : "" }

# A conditional branch's name and operands; suffix is "", "lr" or "ctr", target the text of where it goes.
function branch_text(bo, bi, suffix, link, target,    name, cond) {
	cond = cond_name(bo, bi)
	if (int(bo / 4) == 5 || (bo >= 20 && int(bo / 4) % 2 == 1 && int(bo / 16) == 1)) {
		name = "b" suffix link
		return target == "" ? name : name " " target
	}
	if (cond != "") {
		name = "b" cond suffix link
		if (target == "")
			return cr_prefix(bi) == "" ? name : name " " substr(cr_prefix(bi), 1, length(cr_prefix(bi)) - 1)
		return name " " cr_prefix(bi) target
	}
	if (bo == 16 || bo == 17 || bo == 24 || bo == 25)
		return "bdnz" suffix link (target == "" ? "" : " " target)
	if (bo == 18 || bo == 19 || bo == 26 || bo == 27)
		return "bdz" suffix link (target == "" ? "" : " " target)
	return "bc" suffix link " " bo "," bi (target == "" ? "" : "," target)
}

function spr_name(n) {
	if (n == 1) return "xer"
	if (n == 8) return "lr"
	if (n == 9) return "ctr"
	return ""
}

BEGIN {
	for (i = 0; i < 256; i++)
		byte[sprintf("%02x", i)] = i
	base_address = hex(base == "" ? "0" : base)
	from_address = from == "" ? -1 : hex(from)
	to_address = to == "" ? -1 : hex(to)
	if (symbols != "") {
		while ((getline line < symbols) > 0) {
			split(line, part, " ")
			if (hex(part[1]) >= 0 && part[2] != "")
				symbol[hex(part[1])] = part[2]
		}
		close(symbols)
	}

	# Opcode 31's extended opcodes that take rT, rA, rB (or rA, rS, rB for the logical ones, marked L).
	split("266 add 10 addc 138 adde 40 subf 8 subfc 136 subfe 235 mullw 233 mulld 75 mulhw 11 mulhwu 73 mulhd " \
		"9 mulhdu 491 divw 459 divwu 489 divd 457 divdu", list, " ")
	for (i = 1; i in list; i += 2)
		arith[list[i]] = list[i + 1]
	split("28 and 60 andc 444 or 412 orc 316 xor 124 nor 476 nand 284 eqv 24 slw 536 srw 792 sraw 27 sld 539 srd " \
		"794 srad", list2, " ")
	for (i = 1; i in list2; i += 2)
		logic[list2[i]] = list2[i + 1]
	split("23 lwzx 55 lwzux 87 lbzx 119 lbzux 279 lhzx 311 lhzux 343 lhax 375 lhaux 21 ldx 53 ldux 341 lwax " \
		"534 lwbrx 790 lhbrx 20 lwarx 84 ldarx", list3, " ")
	for (i = 1; i in list3; i += 2)
		loadx[list3[i]] = list3[i + 1]
	split("151 stwx 183 stwux 215 stbx 247 stbux 407 sthx 439 sthux 149 stdx 181 stdux 662 stwbrx 918 sthbrx " \
		"150 stwcx. 214 stdcx.", list4, " ")
	for (i = 1; i in list4; i += 2)
		storex[list4[i]] = list4[i + 1]
	split("535 lfsx 567 lfsux 599 lfdx 631 lfdux 663 stfsx 695 stfsux 727 stfdx 759 stfdux 983 stfiwx", list5, " ")
	for (i = 1; i in list5; i += 2)
		floatx[list5[i]] = list5[i + 1]
	split("103 lvx 359 lvxl 231 stvx 487 stvxl 6 lvsl 38 lvsr 7 lvebx 39 lvehx 71 lvewx 135 stvebx 167 stvehx " \
		"199 stvewx", list6, " ")
	for (i = 1; i in list6; i += 2)
		vecx[list6[i]] = list6[i + 1]
	split("86 dcbf 54 dcbst 278 dcbt 246 dcbtst 1014 dcbz 982 icbi", list7, " ")
	for (i = 1; i in list7; i += 2)
		cachex[list7[i]] = list7[i + 1]

	# The loads and stores with a 16-bit displacement, by primary opcode.
	split("32 lwz 33 lwzu 34 lbz 35 lbzu 36 stw 37 stwu 38 stb 39 stbu 40 lhz 41 lhzu 42 lha 43 lhau 44 sth " \
		"45 sthu 46 lmw 47 stmw", list8, " ")
	for (i = 1; i in list8; i += 2)
		dform[list8[i]] = list8[i + 1]
	split("48 lfs 49 lfsu 50 lfd 51 lfdu 52 stfs 53 stfsu 54 stfd 55 stfdu", list9, " ")
	for (i = 1; i in list9; i += 2)
		fdform[list9[i]] = list9[i + 1]

	# Floating point: opcode 63's by 10-bit and by 5-bit extended opcode; opcode 59 takes the same with an s.
	split("72 fmr 40 fneg 264 fabs 136 fnabs 0 fcmpu 32 fcmpo 12 frsp 14 fctiw 15 fctiwz 814 fctid 815 fctidz " \
		"846 fcfid 583 mffs 711 mtfsf", list10, " ")
	for (i = 1; i in list10; i += 2)
		float10[list10[i]] = list10[i + 1]
	split("18 fdiv 20 fsub 21 fadd 22 fsqrt 23 fsel 24 fres 25 fmul 26 frsqrte 28 fmsub 29 fmadd 30 fnmsub " \
		"31 fnmadd", list11, " ")
	for (i = 1; i in list11; i += 2)
		float5[list11[i]] = list11[i + 1]
}

{
	text = tolower($1)
	if (length(text) != 8)
		next
	address = base_address + 4 * count
	count++
	if (from_address >= 0 && address < from_address)
		next
	if (to_address >= 0 && address >= to_address)
		exit
	w = byte[substr(text, 1, 2)] * 16777216 + byte[substr(text, 3, 2)] * 65536 + byte[substr(text, 5, 2)] * 256 + \
		byte[substr(text, 7, 2)]
	op = int(w / 67108864)
	rt = int(w / 2097152) % 32
	ra = int(w / 65536) % 32
	rb = int(w / 2048) % 32
	imm = w % 65536
	simm = signed16(imm)
	xo = int(w / 2) % 1024
	rc = w % 2 ? "." : ""
	out = ""
	note = ""

	if (address in symbol)
		printf "\n%s <%s>:\n", h8(address), symbol[address]

	if (op == 14) {
		if (ra == 0) {
			out = "li " reg(rt) "," imm_text(simm)
			clobber(rt)
		} else {
			out = "addi " reg(rt) "," reg(ra) "," imm_text(simm)
			if (ra in known) {
				value = known[ra] + simm
				if (value < 0) value += 4294967296
				if (value >= 4294967296) value -= 4294967296
				note = "= " named(value)
				if (rt == ra) known[rt] = value; else { clobber(rt); known[rt] = value }
			} else
				clobber(rt)
		}
	} else if (op == 15) {
		if (ra == 0) {
			out = "lis " reg(rt) "," imm_text(imm)
			known[rt] = imm * 65536
		} else {
			out = "addis " reg(rt) "," reg(ra) "," imm_text(simm)
			clobber(rt)
		}
	} else if (op == 24) {
		if (w == 1610612736)
			out = "nop"
		else {
			out = "ori " reg(ra) "," reg(rt) "," imm_text(imm)
			if (rt in known) {
				value = known[rt] + imm
				note = "= " named(value)
				clobber(ra)
				known[ra] = value
			} else
				clobber(ra)
		}
	} else if (op == 25) { out = "oris " reg(ra) "," reg(rt) "," imm_text(imm); clobber(ra) }
	else if (op == 26) { out = "xori " reg(ra) "," reg(rt) "," imm_text(imm); clobber(ra) }
	else if (op == 27) { out = "xoris " reg(ra) "," reg(rt) "," imm_text(imm); clobber(ra) }
	else if (op == 28) { out = "andi. " reg(ra) "," reg(rt) "," imm_text(imm); clobber(ra) }
	else if (op == 29) { out = "andis. " reg(ra) "," reg(rt) "," imm_text(imm); clobber(ra) }
	else if (op == 7) { out = "mulli " reg(rt) "," reg(ra) "," imm_text(simm); clobber(rt) }
	else if (op == 8) { out = "subfic " reg(rt) "," reg(ra) "," imm_text(simm); clobber(rt) }
	else if (op == 12) { out = "addic " reg(rt) "," reg(ra) "," imm_text(simm); clobber(rt) }
	else if (op == 13) { out = "addic. " reg(rt) "," reg(ra) "," imm_text(simm); clobber(rt) }
	else if (op == 10) out = (rt % 2 ? "cmpldi " : "cmplwi ") cr_prefix(int(rt / 4) * 4) reg(ra) "," imm_text(imm)
	else if (op == 11) out = (rt % 2 ? "cmpdi " : "cmpwi ") cr_prefix(int(rt / 4) * 4) reg(ra) "," imm_text(simm)
	else if (op == 3) out = "twi " rt "," reg(ra) "," imm_text(simm)
	else if (op == 2) out = "tdi " rt "," reg(ra) "," imm_text(simm)
	else if (op == 17) out = "sc"
	else if (op == 18) {
		li = int((w % 67108864) / 4) * 4
		if (li >= 33554432) li -= 67108864
		target = int(w / 2) % 2 ? li : address + li
		if (target < 0) target += 4294967296
		out = (w % 2 ? "bl " : "b ") named(target)
		if (w % 2) { for (n = 0; n <= 12; n++) clobber(n) }
	} else if (op == 16) {
		bd = int(imm / 4) * 4
		if (bd >= 32768) bd -= 65536
		target = int(w / 2) % 2 ? bd : address + bd
		out = branch_text(rt, ra, "", w % 2 ? "l" : "", named(target))
	} else if (op == 19) {
		if (xo == 16) out = branch_text(rt, ra, "lr", w % 2 ? "l" : "", "")
		else if (xo == 528) {
			out = branch_text(rt, ra, "ctr", w % 2 ? "l" : "", "")
			if (w % 2) { for (n = 0; n <= 12; n++) clobber(n) }
		}
		else if (xo == 150) out = "isync"
		else if (xo == 18) out = "rfid"
		else if (xo == 0) out = "mcrf cr" int(rt / 4) ",cr" int(ra / 4)
		else if (xo == 33) out = "crnor " rt "," ra "," rb
		else if (xo == 129) out = "crandc " rt "," ra "," rb
		else if (xo == 193) out = "crxor " rt "," ra "," rb
		else if (xo == 225) out = "crnand " rt "," ra "," rb
		else if (xo == 257) out = "crand " rt "," ra "," rb
		else if (xo == 289) out = "creqv " rt "," ra "," rb
		else if (xo == 417) out = "crorc " rt "," ra "," rb
		else if (xo == 449) out = "cror " rt "," ra "," rb
	} else if (op == 20 || op == 21 || op == 23) {
		mb = int(w / 64) % 32
		me = int(w / 2) % 32
		name = op == 20 ? "rlwimi" : op == 21 ? "rlwinm" : "rlwnm"
		out = name rc " " reg(ra) "," reg(rt) "," (op == 23 ? reg(rb) : rb) "," mb "," me
		if (op == 21 && mb == 0 && me == 31 - rb) note = "slwi " rb
		else if (op == 21 && me == 31 && rb == (32 - mb) % 32 && mb > 0) note = "srwi " mb
		else if (op == 21 && rb == 0 && me == 31) note = "clrlwi " mb
		else if (op == 21 && rb == 0 && mb == 0) note = "clrrwi " (31 - me)
		clobber(ra)
	} else if (op == 30) {
		low = w % 2048
		field = int(low / 32)
		mb = int(field / 2) + (field % 2) * 32
		sh = rb + 32 * (int(low / 2) % 2)
		x3 = int(low / 4) % 8
		if (x3 == 0) out = "rldicl" rc " " reg(ra) "," reg(rt) "," sh "," mb
		else if (x3 == 1) out = "rldicr" rc " " reg(ra) "," reg(rt) "," sh "," mb
		else if (x3 == 2) out = "rldic" rc " " reg(ra) "," reg(rt) "," sh "," mb
		else if (x3 == 3) out = "rldimi" rc " " reg(ra) "," reg(rt) "," sh "," mb
		else if (x3 == 4) out = (int(low / 2) % 2 ? "rldcr" : "rldcl") rc " " reg(ra) "," reg(rt) "," reg(rb) "," mb
		if (x3 == 0 && sh == 0) note = "clrldi " mb
		clobber(ra)
	} else if (op == 31) {
		xo9 = xo % 512
		if (xo == 0) out = (rt % 2 ? "cmpd " : "cmpw ") cr_prefix(int(rt / 4) * 4) reg(ra) "," reg(rb)
		else if (xo == 32) out = (rt % 2 ? "cmpld " : "cmplw ") cr_prefix(int(rt / 4) * 4) reg(ra) "," reg(rb)
		else if (xo == 4) out = "tw " rt "," reg(ra) "," reg(rb)
		else if (xo == 68) out = "td " rt "," reg(ra) "," reg(rb)
		else if (xo9 in arith) {
			out = arith[xo9] (xo >= 512 ? "o" : "") rc " " reg(rt) "," reg(ra) "," reg(rb)
			clobber(rt)
		}
		else if (xo9 == 104) { out = "neg" rc " " reg(rt) "," reg(ra); clobber(rt) }
		else if (xo9 == 200) { out = "subfze" rc " " reg(rt) "," reg(ra); clobber(rt) }
		else if (xo9 == 232) { out = "subfme" rc " " reg(rt) "," reg(ra); clobber(rt) }
		else if (xo9 == 202) { out = "addze" rc " " reg(rt) "," reg(ra); clobber(rt) }
		else if (xo9 == 234) { out = "addme" rc " " reg(rt) "," reg(ra); clobber(rt) }
		else if (xo == 444 && rt == rb) {
			out = "mr" rc " " reg(ra) "," reg(rt)
			if (rt in known) { value = known[rt]; clobber(ra); known[ra] = value } else clobber(ra)
		}
		else if (xo == 124 && rt == rb) { out = "not" rc " " reg(ra) "," reg(rt); clobber(ra) }
		else if (xo in logic) { out = logic[xo] rc " " reg(ra) "," reg(rt) "," reg(rb); clobber(ra) }
		else if (xo == 824) { out = "srawi" rc " " reg(ra) "," reg(rt) "," rb; clobber(ra) }
		else if (xo == 826 || xo == 827) {
			out = "sradi" rc " " reg(ra) "," reg(rt) "," (rb + 32 * (xo % 2))
			clobber(ra)
		}
		else if (xo == 26) { out = "cntlzw" rc " " reg(ra) "," reg(rt); clobber(ra) }
		else if (xo == 58) { out = "cntlzd" rc " " reg(ra) "," reg(rt); clobber(ra) }
		else if (xo == 954) { out = "extsb" rc " " reg(ra) "," reg(rt); clobber(ra) }
		else if (xo == 922) { out = "extsh" rc " " reg(ra) "," reg(rt); clobber(ra) }
		else if (xo == 986) { out = "extsw" rc " " reg(ra) "," reg(rt); clobber(ra) }
		else if (xo in loadx) { out = loadx[xo] " " reg(rt) "," reg(ra) "," reg(rb); clobber(rt) }
		else if (xo in storex) out = storex[xo] " " reg(rt) "," reg(ra) "," reg(rb)
		else if (xo in floatx) out = floatx[xo] " f" rt "," reg(ra) "," reg(rb)
		else if (xo in vecx) out = vecx[xo] " v" rt "," reg(ra) "," reg(rb)
		else if (xo in cachex) out = cachex[xo] (xo == 1014 && rt % 2 ? "128" : "") " " reg(ra) "," reg(rb)
		else if (xo == 339) {
			spr = ra + 32 * rb
			out = spr_name(spr) != "" ? "mf" spr_name(spr) " " reg(rt) : "mfspr " reg(rt) "," spr
			clobber(rt)
		}
		else if (xo == 467) {
			spr = ra + 32 * rb
			out = spr_name(spr) != "" ? "mt" spr_name(spr) " " reg(rt) : "mtspr " spr "," reg(rt)
			if (spr == 9 && (rt in known)) note = "ctr = " named(known[rt])
		}
		else if (xo == 371) { out = "mftb " reg(rt) "," (ra + 32 * rb); clobber(rt) }
		else if (xo == 19) { out = "mfcr " reg(rt); clobber(rt) }
		else if (xo == 144) out = "mtcrf " (int(w / 4096) % 256) "," reg(rt)
		else if (xo == 83) { out = "mfmsr " reg(rt); clobber(rt) }
		else if (xo == 146) out = "mtmsr " reg(rt)
		else if (xo == 178) out = "mtmsrd " reg(rt)
		else if (xo == 598) out = "sync"
		else if (xo == 854) out = "eieio"
	} else if (op in dform) {
		out = dform[op] " " reg(rt) "," mem(simm, ra)
		if (ra in known) {
			value = known[ra] + simm
			if (value < 0) value += 4294967296
			note = "[" named(value) "]"
		}
		if (op < 36 || (op >= 40 && op <= 43)) clobber(rt)
		if (op % 2 == 1 && op != 47) clobber(ra)
	} else if (op in fdform) {
		out = fdform[op] " f" rt "," mem(simm, ra)
		if (ra in known) {
			value = known[ra] + simm
			if (value < 0) value += 4294967296
			note = "[" named(value) "]"
		}
		if (op % 2 == 1) clobber(ra)
	} else if (op == 58) {
		ds = int(imm / 4) * 4
		if (ds >= 32768) ds -= 65536
		out = (imm % 4 == 0 ? "ld " : imm % 4 == 1 ? "ldu " : "lwa ") reg(rt) "," mem(ds, ra)
		clobber(rt)
		if (imm % 4 == 1) clobber(ra)
	} else if (op == 62) {
		ds = int(imm / 4) * 4
		if (ds >= 32768) ds -= 65536
		out = (imm % 4 == 1 ? "stdu " : "std ") reg(rt) "," mem(ds, ra)
		if (imm % 4 == 1) clobber(ra)
	} else if (op == 59 || op == 63) {
		x5 = int(w / 2) % 32
		rcf = int(w / 64) % 32
		suffix = op == 59 ? "s" : ""
		if (op == 63 && (xo in float10)) {
			name = float10[xo]
			if (xo == 0 || xo == 32) out = name " cr" int(rt / 4) ",f" ra ",f" rb
			else if (xo == 583) out = name rc " f" rt
			else if (xo == 711) out = name rc " " (int(w / 131072) % 256) ",f" rb
			else out = name rc " f" rt ",f" rb
		} else if (x5 in float5) {
			name = float5[x5] suffix rc
			if (x5 == 25) out = name " f" rt ",f" ra ",f" rcf
			else if (x5 >= 28 || x5 == 23) out = name " f" rt ",f" ra ",f" rcf ",f" rb
			else if (x5 == 22 || x5 == 24 || x5 == 26) out = name " f" rt ",f" rb
			else out = name " f" rt ",f" ra ",f" rb
		}
	}

	if (out == "")
		out = sprintf(".long 0x%s", toupper(text))
	if (note != "")
		printf "%s:  %s  %-38s ; %s\n", h8(address), toupper(text), out, note
	else
		printf "%s:  %s  %s\n", h8(address), toupper(text), out
	# What a function left in its registers says nothing about the next one.
	if (w == 1317011488) {
		for (n in known)
			delete known[n]
	}
}
