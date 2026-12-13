use molt::{uclass, Actor};

uclass! {
    pub SpeedProbe : Actor;
    props {}
    fns {
        bench_call(seed: i32) -> i32;
        bench_math(seed: i32) -> i32;
        bench_read(seed: i32) -> i32;
    }
}

impl SpeedProbe {
    fn bench_call(self, seed: i32) -> i32 {
        seed + 1
    }

    fn bench_math(self, seed: i32) -> i32 {
        let mut x = seed;
        for _ in 0..512 {
            x = (x * 251 + 17) % 65521;
        }
        x
    }

    fn bench_read(self, seed: i32) -> i32 {
        let mut x = seed;
        for _ in 0..128 {
            x += self.get_actor_location().z as i32;
        }
        x
    }
}

molt::module!(SpeedProbe);
