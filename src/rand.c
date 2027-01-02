#include "rand.h"
#include "lib.h"
#include <sys/time.h>
#include <time.h>

// private func - see below for real impl
static void init_genrand(madi_rand_t *self, unsigned long s);
static unsigned long genrand_int32(madi_rand_t *self);
static double genrand_real1(madi_rand_t *self);

// ext map
static void alloc_rand(madi_obj_t *self, madi_obj_t *parent) {
    (void)parent;
    static _Thread_local int n = 0;
    struct timeval tv;
    int seed;

    gettimeofday(&tv, 0);

    // Two threads can get here at the same moment, but not with the same address
    seed = (int)(tv.tv_sec ^ tv.tv_usec ^ n++ ^ (int)((uintptr_t)MADI_VM_OF(self) >> 4));
    MADI_RAND(self)->seed = madi_num_new_from_int(MADI_VM_OF(self), seed);
    init_genrand(MADI_RAND(self), seed);
}

static MADI_OBJ_DEF_MARK_FUNC(mark_rand) {
    mark(MADI_OBJ(MADI_RAND(self)->seed));
}

bool madi_rand_is(madi_obj_t *self) {
    return self->o.view->mark_func == mark_rand;
}

static void init_rand_num(madi_obj_t *self, madi_scope_t *local) {
    madi_num_t *seed = MADI_NUM(MADI_ARG(0));

    MADI_RAND(self)->seed = seed;
    init_genrand(MADI_RAND(self), (unsigned long)seed->data.i);
    MADI_RETURN(self);
}

static void next_float_rand(madi_obj_t *self, madi_scope_t *local) {
    MADI_RETURN(madi_num_new_from_double(MADI_VM, genrand_real1(MADI_RAND(self))));
}

static void next_integer_rand(madi_obj_t *self, madi_scope_t *local) {
    MADI_RETURN(madi_num_new_from_int(MADI_VM, (int)genrand_int32(MADI_RAND(self))));
}

void madi_rand_ext_init(madi_vm_t *vm) {
    madi_obj_t *integer = vm->t_int;
    madi_obj_t *rand = madi_obj_alloc_type(vm->t_obj, sizeof(madi_rand_t));

    madi_obj_set_alloc_func(rand, alloc_rand);
    madi_obj_set_mark_func(rand, mark_rand);
    alloc_rand(rand, NULL);
    madi_global_set("RandomNumberGenerator", rand);
    madi_obj_set_cfunc_madi(rand, "_init!", init_rand_num, integer, NULL);
    madi_obj_set_cfunc_madi(rand, "next_float", next_float_rand, NULL);
    madi_func_set_leaf(rand, "_init!");
    madi_func_set_leaf(rand, "next_float");
    madi_obj_set_cfunc_madi(rand, "next_integer", next_integer_rand, NULL);
    madi_obj_set_cfield(rand, "seed", integer, offsetof(madi_rand_t, seed));
}

// modified and cut so that mult rand gen are possible
/*
   A C-program for MT19937, with initialization improved 2002/1/26.
   Coded by Takuji Nishimura and Makoto Matsumoto.

   Before using, initialize the state by using init_genrand(seed)
   or init_by_array(init_key, key_length).

   Copyright (C) 1997 - 2002, Makoto Matsumoto and Takuji Nishimura,
   All rights reserved.

   Redistribution and use in source and binary forms, with or without
   modification, are permitted provided that the following conditions
   are met:

     1. Redistributions of source code must retain the above copyright
        notice, this list of conditions and the following disclaimer.

     2. Redistributions in binary form must reproduce the above copyright
        notice, this list of conditions and the following disclaimer in the
        documentation and/or other materials provided with the distribution.

     3. The names of its contributors may not be used to endorse or promote
        products derived from this software without specific prior written
        permission.

   THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
   "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
   LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR
   A PARTICULAR PURPOSE ARE DISCLAIMED.  IN NO EVENT SHALL THE COPYRIGHT OWNER
   OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL,
   EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO,
   PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR
   PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF
   LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING
   NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
   SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

   Any feedback is very welcome.
   http://www.math.sci.hiroshima-u.ac.jp/~m-mat/MT/emt.html
   email: m-mat @ math.sci.hiroshima-u.ac.jp (remove space)
*/

// Period parameters
#define N MADI_RAND_N
#define M 397
#define MATRIX_A 0x9908b0dfUL   // constant vec a
#define UPPER_MASK 0x80000000UL // most significant w-r bits
#define LOWER_MASK 0x7fffffffUL // least significant r bits

//
#define mt self->mt
#define mti self->mti

// initializes mt[N] with a seed
static void init_genrand(madi_rand_t *self, unsigned long s) {
    mt[0] = s & 0xffffffffUL;

    for (mti = 1; mti < N; mti++) {
        mt[mti] = (1812433253UL * (mt[mti - 1] ^ (mt[mti - 1] >> 30)) + mti);

        // See Knuth TAOCP Vol2. 3rd Ed. P.106 for multiplier.
        // In the previous versions, MSBs of the seed affect
        // only MSBs of the array mt[].
        // 2002/01/09 modified by Makoto Matsumoto
        mt[mti] &= 0xffffffffUL;

        // for >32 bit machines
    }
}

// generates a rand num on [0,0xffffffff]-interval
static unsigned long genrand_int32(madi_rand_t *self) {
    unsigned long y;
    static const unsigned long mag01[2] = {0x0UL, MATRIX_A};

    // mag01[x] = x * MATRIX_A  for x=0,1

    if (mti >= N) { // generate N words at one time
        int kk;

        if (mti == N + 1)               // if init_genrand() has not been called,
            init_genrand(self, 5489UL); // a default initial seed is used

        for (kk = 0; kk < N - M; kk++) {
            y = (mt[kk] & UPPER_MASK) | (mt[kk + 1] & LOWER_MASK);
            mt[kk] = mt[kk + M] ^ (y >> 1) ^ mag01[y & 0x1UL];
        }

        for (; kk < N - 1; kk++) {
            y = (mt[kk] & UPPER_MASK) | (mt[kk + 1] & LOWER_MASK);
            mt[kk] = mt[kk + (M - N)] ^ (y >> 1) ^ mag01[y & 0x1UL];
        }

        y = (mt[N - 1] & UPPER_MASK) | (mt[0] & LOWER_MASK);
        mt[N - 1] = mt[M - 1] ^ (y >> 1) ^ mag01[y & 0x1UL];

        mti = 0;
    }

    y = mt[mti++];

    // Tempering
    y ^= (y >> 11);
    y ^= (y << 7) & 0x9d2c5680UL;
    y ^= (y << 15) & 0xefc60000UL;
    y ^= (y >> 18);

    return y;
}

// generates a rand num on [0,1]-real-interval
static double genrand_real1(madi_rand_t *self) {
    return (double)genrand_int32(self) * (1.0 / 4294967295.0);

    // divided by 2^32-1
}
