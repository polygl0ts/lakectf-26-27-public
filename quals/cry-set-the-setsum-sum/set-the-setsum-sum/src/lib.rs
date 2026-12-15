use setsum::Setsum;

pub const REGISTERS: usize = 10;

pub const TARGET: [u8; setsum::SETSUM_BYTES] = *b"Deliver me the flag now, please!";

#[derive(rkyv::Archive, rkyv::Serialize, rkyv::Deserialize)]
pub enum Op {
    Singleton(Vec<u8>),
    Combine(usize, usize),
    Solve(usize),
}

#[derive(rkyv::Archive, rkyv::Serialize, rkyv::Deserialize)]
pub struct Program {
    pub instructions: Vec<(usize, Op)>,
}

impl Program {
    pub fn run(self, target: &[u8; setsum::SETSUM_BYTES]) -> Option<usize> {
        let mut registers = [Setsum::default(); REGISTERS];
        let instrs = self.instructions.len();
        for (dest, op) in self.instructions {
            if dest >= REGISTERS {
                return None;
            }
            registers[dest] = match op {
                Op::Singleton(val) => {
                    let mut ss = Setsum::default();
                    ss.insert(&val[..]);
                    ss
                }
                Op::Combine(a, b) => {
                    if a >= REGISTERS || b >= REGISTERS {
                        return None;
                    }
                    registers[a] + registers[b]
                }
                Op::Solve(r) => {
                    return (r < REGISTERS && registers[r].digest() == &target[..])
                        .then_some(instrs);
                }
            };
        }
        None
    }
}

#[cfg(test)]
mod test {
    use super::*;

    #[test]
    fn test_empty() {
        assert_eq!(
            Program {
                instructions: vec![(0, Op::Solve(0))]
            }
            .run(&[0; setsum::SETSUM_BYTES]),
            Some(1)
        );
    }

    #[test]
    fn test_wrong() {
        assert!(
            Program {
                instructions: vec![(0, Op::Solve(0))]
            }
            .run(&[42; setsum::SETSUM_BYTES])
            .is_none()
        );
    }

    #[test]
    fn test_singleton() {
        let mut ss = Setsum::default();
        ss.insert(b"test");
        let expected = ss.digest();
        assert_eq!(
            Program {
                instructions: vec![(0, Op::Singleton(b"test".to_vec())), (0, Op::Solve(0))]
            }
            .run(&expected),
            Some(2)
        );
    }

    #[test]
    fn test_commute() {
        let mut ss = Setsum::default();
        ss.insert(b"a");
        ss.insert(b"a");
        ss.insert(b"b");
        ss.insert(b"b");
        let expected = ss.digest();
        assert_eq!(
            Program {
                instructions: vec![
                    (1, Op::Singleton(b"b".to_vec())),
                    (2, Op::Singleton(b"a".to_vec())),
                    (0, Op::Combine(1, 2)),
                    (0, Op::Combine(0, 1)),
                    (0, Op::Combine(0, 2)),
                    (0, Op::Solve(0))
                ]
            }
            .run(&expected),
            Some(6)
        );
    }
}
