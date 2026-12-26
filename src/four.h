// Four numbers at a time, or eight small whole ones: by the vector instructions of the console's processor (VMX), and
// elsewhere by the compiler's own vectors, so that the tests on GitHub's machine go through the same steps.
//
// That processor does one thing after the other. It waits some ten clocks for every sum that the next one needs and some
// fifty for whatever it has only just stored, but it can begin a new sum every clock. So what is worked on here is laid out
// as rows of x, of y and of z, and a sum over many of them is kept in one of these and not in memory.
//
// - What is loaded or stored lies on 16 bytes (_Alignas(16)): the console's processor passes over the lowest four bits of an
//   address without a word.
// - It lacks the instructions of other PowerPCs that multiply whole numbers and that add up a vector's own (libxenon's
//   toolchain/gcc-9.2.0.diff switches them off: vmsum*, vmul*, vmladduhm, vmh*addshs, vsum*). None of them may come in here.
// - A number that isn't in memory already goes through it on its way into four_all: once before a loop, not in it. One that is in memory
//   comes by four_load_one, and four_each makes four of it.

#ifndef APP_FOUR_H
#define APP_FOUR_H

#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

// One of them four times; which one must be a plain number. The console's own word for that is vec_splat, but its compiler makes two
// ways through memory of it.
#define four_each(four, which) __builtin_shuffle(four, (FourBits){ which, which, which, which })

// A number that the compiler takes for one it can't know, so that it keeps it in a register instead of making a sum of it each time.
static inline uint32_t four_unknown(uint32_t value)
{
	__asm__("" : "+r"(value));
	return value;
}

#ifdef __ALTIVEC__

#include <altivec.h>

// src/vec.h has functions of these names, of which that makes something else.
#undef vec_add
#undef vec_sub

typedef __vector float Four;
// Four whole numbers; or four answers, each with all its bits set for yes and none for no.
typedef __vector unsigned int FourBits;
typedef __vector unsigned short Eight;
typedef __vector unsigned char Sixteen;

// Whoever defines FOUR_CHECKED has the program stop at an address that isn't on 16 bytes, which this processor else rounds down in silence.
#ifdef FOUR_CHECKED
#define four_checked(at) ({ __typeof__(at) at_ = (at); if ((uintptr_t)at_ % 16 != 0) __builtin_trap(); at_; })
#else
#define four_checked(at) (at)
#endif

static inline Four four_load(const float *from)
{
	return vec_ld(0, four_checked(from));
}

static inline void four_store(Four four, float *to)
{
	vec_st(four, 0, four_checked(to));
}

// So many bytes on from there.
static inline Four four_load_on(const float *from, uint32_t bytes)
{
	(void)four_checked(from + bytes / sizeof *from);
	return vec_ld((int)bytes, from);
}

// Has the compiler work something out here, after all that is written before this and before all that comes behind it. The console's
// processor takes one thing after the other and waits where its numbers aren't there yet: in the few loops where that counts, the order
// in which they are written is the one to go by, and not the compiler's, who takes that processor for another.
#define four_here(four) __asm__ volatile("" : : "v"(four))
// The same for a whole number, or for where something lies.
#define four_here_too(whole) __asm__ volatile("" : : "r"(whole))

static inline FourBits four_load_bits(const uint32_t *from)
{
	return vec_ld(0, (const unsigned int *)four_checked(from));
}

static inline void four_store_bits(FourBits bits, uint32_t *to)
{
	vec_st(bits, 0, (unsigned int *)four_checked(to));
}

static inline Four four_all(float one)
{
	return vec_splats(one);
}

// One number of memory, wherever it lies, as the first of four; the others are nothing to go by. four_each makes four of it, without a
// way through memory, so that both may be in a loop.
static inline Four four_load_one(const float *from)
{
#ifdef FOUR_NO_LVLX
	// The machine that GitHub's pretends to be lacks the console's own way (tests/run.sh, power_test).
	const __vector float all = vec_lde(0, from);
	return vec_perm(all, all, vec_lvsl(0, from));
#else
	return vec_lvlx(0, from);
#endif
}

static inline Four four_least(Four a, Four b)
{
	return vec_min(a, b);
}

static inline Four four_most(Four a, Four b)
{
	return vec_max(a, b);
}

// Without their signs.
static inline Four four_size(Four a)
{
	return vec_abs(a);
}

static inline FourBits four_more(Four a, Four b)
{
	return (FourBits)vec_cmpgt(a, b);
}

static inline Four four_pick(FourBits which, Four yes, Four no)
{
	return vec_sel(no, yes, which);
}

static inline FourBits four_pick_bits(FourBits which, FourBits yes, FourBits no)
{
	return vec_sel(no, yes, which);
}

// Those of them that are asked for, and 0 for the others; and the other way round.
static inline Four four_only(Four a, FourBits which)
{
	return (Four)vec_and((FourBits)a, which);
}

static inline Four four_but(Four a, FourBits which)
{
	return (Four)vec_andc((FourBits)a, which);
}

// One over each: a guess to twelve bits, made as good as the numbers can hold.
static inline Four four_over(Four a)
{
	const Four guess = vec_re(a);
	return vec_madd(vec_nmsub(a, guess, vec_splats(1.0f)), guess, guess);
}

// One over the square root of each, which must be more than 0.
static inline Four four_over_root(Four a)
{
	const Four guess = vec_rsqrte(a);
	const Four off = vec_nmsub(a, guess * guess, vec_splats(1.0f));
	return vec_madd(guess * vec_splats(0.5f), off, guess);
}

// Without what comes after the point; none may be less than 0.
static inline FourBits four_whole(Four a)
{
	return vec_ctu(a, 0);
}

static inline Four four_from_whole(FourBits a)
{
	return vec_ctf(a, 0);
}

// The first two of each in turn, a's first; and the last two.
static inline Four four_first(Four a, Four b)
{
	return vec_mergeh(a, b);
}

static inline Four four_last(Four a, Four b)
{
	return vec_mergel(a, b);
}

static inline Eight eight_load(const uint16_t *from)
{
	return vec_ld(0, four_checked(from));
}

static inline void eight_store(Eight eight, uint16_t *to)
{
	vec_st(eight, 0, four_checked(to));
}

static inline Eight eight_least(Eight a, Eight b)
{
	return vec_min(a, b);
}

static inline Eight eight_most(Eight a, Eight b)
{
	return vec_max(a, b);
}

static inline Eight eight_all(uint16_t one)
{
	return vec_splats(one);
}

static inline Eight eight_more(Eight a, Eight b)
{
	return (Eight)vec_cmpgt(a, b);
}

static inline Eight eight_pick(Eight which, Eight yes, Eight no)
{
	return vec_sel(no, yes, which);
}

// The first four of them, and the last.
static inline FourBits eight_first(Eight a)
{
	return (FourBits)vec_mergeh(vec_splats((unsigned short)0), a);
}

static inline FourBits eight_last(Eight a)
{
	return (FourBits)vec_mergel(vec_splats((unsigned short)0), a);
}

// Sixteen whole numbers of 8 bits with their signs, as four fours.
static inline void four_from_small(const int8_t *from, Four to[4])
{
	const __vector signed char all = vec_ld(0, (const signed char *)four_checked(from));
	const __vector signed short first = vec_unpackh(all);
	const __vector signed short last = vec_unpackl(all);
	to[0] = vec_ctf(vec_unpackh(first), 0);
	to[1] = vec_ctf(vec_unpackl(first), 0);
	to[2] = vec_ctf(vec_unpackh(last), 0);
	to[3] = vec_ctf(vec_unpackl(last), 0);
}

// All of them yes, or all no.
static inline FourBits four_whether(bool yes)
{
	const unsigned int all = yes ? 0xFFFFFFFFu : 0;
	return vec_splats(all);
}

static inline FourBits four_same(FourBits a, FourBits b)
{
	return (FourBits)vec_cmpeq(a, b);
}

// Whether any of them is anything but 0.
static inline bool four_any(FourBits a)
{
	return vec_any_ne(a, vec_splats(0u));
}

// The four that begin with the one numbered `by` of the first, and go on in the second; `by` must be a plain number.
#define four_slid(first, second, by) vec_sld(first, second, 4 * (by))

// The first four answers of eight, and the last.
static inline FourBits eight_first_which(Eight which)
{
	return (FourBits)vec_mergeh(which, which);
}

static inline FourBits eight_last_which(Eight which)
{
	return (FourBits)vec_mergel(which, which);
}

// Twice four in one, of which only the lower halves are kept.
static inline Eight eight_of(FourBits first, FourBits last)
{
	return vec_pack(first, last);
}

static inline Eight eight_same(Eight a, Eight b)
{
	return (Eight)vec_cmpeq(a, b);
}

static inline bool eight_any(Eight a)
{
	return vec_any_ne(a, vec_splats((unsigned short)0));
}

// From an address that needn't lie on 16 bytes.
static inline Eight eight_load_loose(const uint16_t *from)
{
	return vec_perm(vec_ld(0, from), vec_ld(15, from), vec_lvsl(0, from));
}

// The eight that begin with the one numbered `by` of the first, and go on in the second; `by` must be a plain number.
#define eight_slid(first, second, by) vec_sld(first, second, 2 * (by))

static inline Sixteen sixteen_load(const uint8_t *from)
{
	return vec_ld(0, four_checked(from));
}

static inline void sixteen_store(Sixteen sixteen, uint8_t *to)
{
	vec_st(sixteen, 0, four_checked(to));
}

static inline Sixteen sixteen_all(uint8_t one)
{
	return vec_splats(one);
}

static inline bool sixteen_any(Sixteen a)
{
	return vec_any_ne(a, vec_splats((unsigned char)0));
}

static inline Eight sixteen_first(Sixteen a)
{
	return (Eight)vec_mergeh(vec_splats((unsigned char)0), a);
}

static inline Eight sixteen_last(Sixteen a)
{
	return (Eight)vec_mergel(vec_splats((unsigned char)0), a);
}

static inline Sixteen sixteen_of(Eight first, Eight last)
{
	return vec_pack(first, last);
}

static inline Sixteen sixteen_most(Sixteen a, Sixteen b)
{
	return vec_max(a, b);
}

static inline Sixteen sixteen_more(Sixteen a, Sixteen b)
{
	return (Sixteen)vec_cmpgt(a, b);
}

static inline Sixteen sixteen_same(Sixteen a, Sixteen b)
{
	return (Sixteen)vec_cmpeq(a, b);
}

static inline Sixteen sixteen_pick(Sixteen which, Sixteen yes, Sixteen no)
{
	return vec_sel(no, yes, which);
}

static inline Eight sixteen_first_which(Sixteen which)
{
	return (Eight)vec_mergeh(which, which);
}

static inline Eight sixteen_last_which(Sixteen which)
{
	return (Eight)vec_mergel(which, which);
}

// Of a table of sixteen the numbers that `at` asks for, 0 to 15 each.
static inline Sixteen sixteen_look_up(Sixteen table, Sixteen at)
{
	return vec_perm(table, table, at);
}

#define sixteen_slid(first, second, by) vec_sld(first, second, by)

#else

typedef float Four __attribute__((vector_size(16)));
typedef uint32_t FourBits __attribute__((vector_size(16)));
typedef uint16_t Eight __attribute__((vector_size(16)));
typedef uint8_t Sixteen __attribute__((vector_size(16)));

static inline Four four_load(const float *from)
{
	return *(const Four *)from;
}

static inline void four_store(Four four, float *to)
{
	*(Four *)to = four;
}

static inline Four four_load_on(const float *from, uint32_t bytes)
{
	return four_load(from + bytes / sizeof *from);
}

#define four_here(four) ((void)0)
#define four_here_too(whole) ((void)0)

static inline FourBits four_load_bits(const uint32_t *from)
{
	return *(const FourBits *)from;
}

static inline void four_store_bits(FourBits bits, uint32_t *to)
{
	*(FourBits *)to = bits;
}

static inline Four four_all(float one)
{
	return (Four){ one, one, one, one };
}

static inline Four four_load_one(const float *from)
{
	return (Four){ *from };
}

static inline FourBits four_more(Four a, Four b)
{
	return (FourBits)(a > b);
}

static inline FourBits four_pick_bits(FourBits which, FourBits yes, FourBits no)
{
	return (yes & which) | (no & ~which);
}

static inline Four four_pick(FourBits which, Four yes, Four no)
{
	return (Four)four_pick_bits(which, (FourBits)yes, (FourBits)no);
}

static inline Four four_only(Four a, FourBits which)
{
	return (Four)((FourBits)a & which);
}

static inline Four four_but(Four a, FourBits which)
{
	return (Four)((FourBits)a & ~which);
}

static inline Four four_least(Four a, Four b)
{
	return four_pick(four_more(b, a), a, b);
}

static inline Four four_most(Four a, Four b)
{
	return four_pick(four_more(a, b), a, b);
}

static inline Four four_size(Four a)
{
	return (Four)((FourBits)a & 0x7FFFFFFFu);
}

static inline Four four_over(Four a)
{
	return 1.0f / a;
}

static inline Four four_over_root(Four a)
{
	for (int i = 0; i < 4; i++)
		a[i] = 1.0f / sqrtf(a[i]);
	return a;
}

static inline FourBits four_whole(Four a)
{
	typedef int32_t Signed __attribute__((vector_size(16)));
	return (FourBits)__builtin_convertvector(a, Signed);
}

static inline Four four_from_whole(FourBits a)
{
	typedef int32_t Signed __attribute__((vector_size(16)));
	return __builtin_convertvector((Signed)a, Four);
}

static inline Four four_first(Four a, Four b)
{
	return __builtin_shuffle(a, b, (FourBits){ 0, 4, 1, 5 });
}

static inline Four four_last(Four a, Four b)
{
	return __builtin_shuffle(a, b, (FourBits){ 2, 6, 3, 7 });
}

static inline Eight eight_load(const uint16_t *from)
{
	return *(const Eight *)from;
}

static inline void eight_store(Eight eight, uint16_t *to)
{
	*(Eight *)to = eight;
}

static inline Eight eight_least(Eight a, Eight b)
{
	const Eight less = (Eight)(a < b);
	return (a & less) | (b & ~less);
}

static inline Eight eight_most(Eight a, Eight b)
{
	const Eight more = (Eight)(a > b);
	return (a & more) | (b & ~more);
}

static inline Eight eight_all(uint16_t one)
{
	return (Eight){ one, one, one, one, one, one, one, one };
}

static inline Eight eight_more(Eight a, Eight b)
{
	return (Eight)(a > b);
}

static inline Eight eight_pick(Eight which, Eight yes, Eight no)
{
	return (yes & which) | (no & ~which);
}

static inline FourBits eight_first(Eight a)
{
	return (FourBits){ a[0], a[1], a[2], a[3] };
}

static inline FourBits eight_last(Eight a)
{
	return (FourBits){ a[4], a[5], a[6], a[7] };
}

static inline void four_from_small(const int8_t *from, Four to[4])
{
	typedef int8_t Small __attribute__((vector_size(4)));
	for (int i = 0; i < 4; i++) {
		Small small;
		memcpy(&small, from + 4 * i, sizeof small);
		to[i] = __builtin_convertvector(small, Four);
	}
}

static inline FourBits four_whether(bool yes)
{
	const uint32_t all = yes ? UINT32_MAX : 0;
	return (FourBits){ all, all, all, all };
}

static inline FourBits four_same(FourBits a, FourBits b)
{
	return (FourBits)(a == b);
}

static inline bool four_any(FourBits a)
{
	typedef uint64_t Two __attribute__((vector_size(16)));
	const Two two = (Two)a;
	return (two[0] | two[1]) != 0;
}

#define four_slid(first, second, by) __builtin_shuffle(first, second, (FourBits){ (by), (by) + 1, (by) + 2, (by) + 3 })

static inline FourBits eight_first_which(Eight which)
{
	return (FourBits)__builtin_shuffle(which, (Eight){ 0, 0, 1, 1, 2, 2, 3, 3 });
}

static inline FourBits eight_last_which(Eight which)
{
	return (FourBits)__builtin_shuffle(which, (Eight){ 4, 4, 5, 5, 6, 6, 7, 7 });
}

static inline Eight eight_of(FourBits first, FourBits last)
{
	return (Eight){ (uint16_t)first[0], (uint16_t)first[1], (uint16_t)first[2], (uint16_t)first[3],
		(uint16_t)last[0], (uint16_t)last[1], (uint16_t)last[2], (uint16_t)last[3] };
}

static inline Eight eight_same(Eight a, Eight b)
{
	return (Eight)(a == b);
}

static inline bool eight_any(Eight a)
{
	typedef uint64_t Two __attribute__((vector_size(16)));
	const Two two = (Two)a;
	return (two[0] | two[1]) != 0;
}

static inline Eight eight_load_loose(const uint16_t *from)
{
	Eight eight;
	memcpy(&eight, from, sizeof eight);
	return eight;
}

#define eight_slid(first, second, by) \
	__builtin_shuffle(first, second, (Eight){ (by), (by) + 1, (by) + 2, (by) + 3, (by) + 4, (by) + 5, (by) + 6, (by) + 7 })

static inline Sixteen sixteen_load(const uint8_t *from)
{
	return *(const Sixteen *)from;
}

static inline void sixteen_store(Sixteen sixteen, uint8_t *to)
{
	*(Sixteen *)to = sixteen;
}

static inline Sixteen sixteen_all(uint8_t one)
{
	return (Sixteen){ one, one, one, one, one, one, one, one, one, one, one, one, one, one, one, one };
}

static inline bool sixteen_any(Sixteen a)
{
	return eight_any((Eight)a);
}

static inline Eight sixteen_first(Sixteen a)
{
	return (Eight){ a[0], a[1], a[2], a[3], a[4], a[5], a[6], a[7] };
}

static inline Eight sixteen_last(Sixteen a)
{
	return (Eight){ a[8], a[9], a[10], a[11], a[12], a[13], a[14], a[15] };
}

static inline Sixteen sixteen_of(Eight first, Eight last)
{
	Sixteen both = { 0 };
	for (int i = 0; i < 8; i++) {
		both[i] = (uint8_t)first[i];
		both[8 + i] = (uint8_t)last[i];
	}
	return both;
}

static inline Sixteen sixteen_most(Sixteen a, Sixteen b)
{
	const Sixteen more = (Sixteen)(a > b);
	return (a & more) | (b & ~more);
}

static inline Sixteen sixteen_more(Sixteen a, Sixteen b)
{
	return (Sixteen)(a > b);
}

static inline Sixteen sixteen_same(Sixteen a, Sixteen b)
{
	return (Sixteen)(a == b);
}

static inline Sixteen sixteen_pick(Sixteen which, Sixteen yes, Sixteen no)
{
	return (yes & which) | (no & ~which);
}

static inline Eight sixteen_first_which(Sixteen which)
{
	return (Eight)__builtin_shuffle(which, (Sixteen){ 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7 });
}

static inline Eight sixteen_last_which(Sixteen which)
{
	return (Eight)__builtin_shuffle(which, (Sixteen){ 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13, 14, 14, 15, 15 });
}

static inline Sixteen sixteen_look_up(Sixteen table, Sixteen at)
{
	return __builtin_shuffle(table, at);
}

#define sixteen_slid(first, second, by) \
	__builtin_shuffle(first, second, (Sixteen){ (by), (by) + 1, (by) + 2, (by) + 3, (by) + 4, (by) + 5, (by) + 6, (by) + 7, \
		(by) + 8, (by) + 9, (by) + 10, (by) + 11, (by) + 12, (by) + 13, (by) + 14, (by) + 15 })

#endif

// Asks for the 128 bytes around an address, so that they come from the memory far away while something else is done. Nothing happens if
// there is nothing.
static inline void four_fetch(const void *at)
{
	__builtin_prefetch(at);
}

// What four whole numbers make together, and eight. They go through memory: after a loop, not in it.
static inline uint32_t four_total(FourBits a)
{
	_Alignas(16) uint32_t each[4];
	four_store_bits(a, each);
	return each[0] + each[1] + each[2] + each[3];
}

static inline uint32_t eight_total(Eight a)
{
	return four_total(eight_first(a) + eight_last(a));
}

// The sum of each, in one.
static inline Four four_sums(Four a, Four b, Four c, Four d)
{
	const Four ac = four_first(a, c) + four_last(a, c);
	const Four bd = four_first(b, d) + four_last(b, d);
	return four_first(ac, bd) + four_last(ac, bd);
}

// The least of each, in one; and the most.
static inline Four four_leasts(Four a, Four b, Four c, Four d)
{
	const Four ac = four_least(four_first(a, c), four_last(a, c));
	const Four bd = four_least(four_first(b, d), four_last(b, d));
	return four_least(four_first(ac, bd), four_last(ac, bd));
}

static inline Four four_mosts(Four a, Four b, Four c, Four d)
{
	const Four ac = four_most(four_first(a, c), four_last(a, c));
	const Four bd = four_most(four_first(b, d), four_last(b, d));
	return four_most(four_first(ac, bd), four_last(ac, bd));
}

#endif
