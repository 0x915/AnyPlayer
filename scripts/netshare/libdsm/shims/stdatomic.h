#pragma once
typedef volatile int atomic_bool;
typedef volatile int atomic_int;
#define atomic_init(p, v) (*(p) = (v))
#define atomic_load(p) (*(p))
#define atomic_store(p, v) (*(p) = (v))
