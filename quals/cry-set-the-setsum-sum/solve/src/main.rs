use set_the_setsum_sum::{Op, Program, TARGET};
use setsum::Setsum;

const ITEM: &[u8] = b"pwn";

fn main() {
    let program = build_program();
    let bytes = rkyv::to_bytes::<rkyv::rancor::Error>(&program).expect("serialize program");
    let decoded: Program =
        rkyv::from_bytes::<_, rkyv::rancor::Error>(bytes.as_slice()).expect("deserialize program");
    assert!(decoded.run(&TARGET).is_some());
    println!("Robin_Jadoul"); // Obviously use your own user id :)
    println!(
        "{}",
        bytes
            .into_iter()
            .map(|b| format!("{b:02x}"))
            .collect::<String>()
    );
}

fn build_program() -> Program {
    let mut ss = Setsum::default();
    ss.insert(ITEM);
    let h = state(ss.digest());
    let t = state(TARGET);
    eprintln!("h = {h:?}; t = {t:?}");

    let bits = [
        1, 0, 0, 0, 1, 1, 0, 0, 1, 1, 1, 0, 0, 1, 0, 0, 0, 1, 1, 0, 0, 0, 0, 1, 1, 0, 0, 0, 0, 1,
        0, 1, 0, 0, 1, 1, 0, 0, 1, 0, 0, 1, 1, 1, 1, 0, 0, 0, 0, 1, 1, 1, 0, 1, 1, 0, 0, 1, 1, 0,
        1, 0, 1, 1, 1, 1, 1, 0, 0, 1, 1, 0, 0, 0, 0, 1, 1, 0, 1, 0, 1, 0, 0, 0, 0, 0, 1, 0, 1, 0,
        0, 1, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 1, 0, 1, 1, 1, 1, 0, 1, 0, 1, 1, 0, 0, 0, 0, 0, 0, 1,
        0, 0, 0, 0, 1, 0, 1, 0, 0, 1, 0, 1, 1, 1, 1, 0, 0, 1, 0, 0, 1, 0, 1, 0, 0, 1, 1, 1, 0, 1,
        0, 1, 0, 1, 0, 1, 1, 0, 1, 0, 1, 1, 0, 0, 0, 0, 0, 0, 1, 1, 0, 1, 1, 1, 1, 1, 1, 1, 0, 0,
        1, 0, 1, 0, 1, 1, 1, 1, 0, 0, 1, 0, 0, 1, 0, 1, 0, 1, 1, 0, 0, 1, 0, 1, 0, 1, 0, 0, 0, 1,
        0, 1, 0, 1, 0, 1, 1, 1, 1, 1, 1, 0, 0, 1, 1, 1, 0, 1, 0, 1, 1, 1, 0, 0, 1, 0, 0, 1, 0, 1,
        0, 1, 0, 1, 1, 1, 1, 0, 1, 1, 0, 0, 1, 1, 0,
    ]; // Implicit final 1
    let mut instructions = vec![(0, Op::Singleton(ITEM.to_vec()))];

    for b in bits {
        if b == 1 {
            instructions.push((1, Op::Combine(1, 0)));
        }
        instructions.push((0, Op::Combine(0, 0)));
    }
    instructions.push((1, Op::Combine(1, 0)));
    instructions.push((0, Op::Solve(1)));

    Program { instructions }
}

fn state(digest: [u8; setsum::SETSUM_BYTES]) -> [u32; 8] {
    std::array::from_fn(|i| u32::from_le_bytes(digest[i * 4..i * 4 + 4].try_into().unwrap()))
}
