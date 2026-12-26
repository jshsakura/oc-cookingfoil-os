(module (import "env" "memory" (memory 1)) (import "env" "format_disk" (func $f)) (func (export "update") (call $f)))
