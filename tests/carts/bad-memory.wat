(module (import "env" "memory" (memory 1)) (import "env" "blit" (func $b (param i32 i32 i32 i32 i32 i32)))
 (func (export "update") (call $b (i32.const 65000) (i32.const 0) (i32.const 0) (i32.const 160) (i32.const 160) (i32.const 1))))
