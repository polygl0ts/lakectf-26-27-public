use std::io::Write;

use set_the_setsum_sum::{Op, Program, TARGET};

// Coefficients from an LLL/CVP search over eight one-byte items: lift each
// 32-byte state to a scalar modulo the product of the eight column primes and
// solve sum(coeff[i] * x[i]) == target in that ring.
const ITEMS: [&[u8]; 8] = [b"Z", b"\xc6", b"9", b"-", b"\xb8", b"\xec", b"7", b"\xd1"];

const COEFFS: [u64; 8] = [
    757225012, 4715496102, 1411530978, 3231326209, 4849452576, 1922344041, 5378998506, 2252481330,
];

// The pair with the most bit positions set in both coefficients.  One spare
// register holds its sum, saving an addition at each shared position.
const PAIR: (usize, usize) = (5, 6);

fn main() {
    let program = build_program();
    let bytes = rkyv::to_bytes::<rkyv::rancor::Error>(&program).expect("serialize program");
    let decoded: Program =
        rkyv::from_bytes::<_, rkyv::rancor::Error>(bytes.as_slice()).expect("deserialize program");
    assert!(decoded.run(&TARGET).is_some());

    std::io::stdout()
        .write_all(bytes.as_slice())
        .expect("write program");
}

fn build_program() -> Program {
    let max_bits = COEFFS
        .iter()
        .map(|c| 64 - c.leading_zeros() as usize)
        .max()
        .unwrap();

    let mut instructions: Vec<(usize, Op)> = (0..ITEMS.len())
        .map(|i| (i, Op::Singleton(ITEMS[i].to_vec())))
        .collect();

    instructions.push((9, Op::Combine(PAIR.0, PAIR.1)));

    for bit in (0..max_bits).rev() {
        if bit + 1 < max_bits {
            instructions.push((8, Op::Combine(8, 8)));
        }

        match (
            (COEFFS[PAIR.0] >> bit) & 1 == 1,
            (COEFFS[PAIR.1] >> bit) & 1 == 1,
        ) {
            (true, true) => instructions.push((8, Op::Combine(8, 9))),
            (true, false) => instructions.push((8, Op::Combine(8, PAIR.0))),
            (false, true) => instructions.push((8, Op::Combine(8, PAIR.1))),
            (false, false) => {}
        }

        for k in 0..ITEMS.len() {
            if k == PAIR.0 || k == PAIR.1 {
                continue;
            }
            if (COEFFS[k] >> bit) & 1 == 1 {
                instructions.push((8, Op::Combine(8, k)));
            }
        }
    }

    instructions.push((8, Op::Solve(8)));

    Program { instructions }
}
