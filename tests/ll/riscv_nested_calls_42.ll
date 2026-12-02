; Values that must survive calls: parameters, call results, the caller's
; callee-saved registers and its return address. fp_leaf keeps a value in
; the first floating-point pool registers while immediates need scratch.
define i32 @add3(i32 %a, i32 %b, i32 %c) {
entry:
  %s = add i32 %a, %b
  %t = add i32 %s, %c
  ret i32 %t
}

define double @twice(double %x) {
entry:
  %r = fadd double %x, %x
  ret double %r
}

define i32 @fp_leaf() {
entry:
  %p = fadd double 1.0, 2.0
  %q = fadd double %p, 4.0
  %z = fadd double %q, 1.0
  %zi = fptosi double %z to i32
  ret i32 %zi
}

define i32 @mid(i32 %a, i32 %b) {
entry:
  %u = call i32 @add3(i32 %a, i32 1, i32 2)
  %v = call i32 @add3(i32 %b, i32 %u, i32 0)
  %w = add i32 %u, %v
  %d = call double @twice(double 1.5)
  %e = fadd double %d, 0.5
  %f = call double @twice(double %e)
  %g = fadd double %d, %f
  %gi = fptosi double %g to i32
  %r = add i32 %w, %gi
  ret i32 %r
}

define i32 @main() {
entry:
  %keep = add i32 1, 0
  %x = call i32 @mid(i32 5, i32 7)
  %l = call i32 @fp_leaf()
  %y = add i32 %x, %keep
  %z = add i32 %y, %l
  ret i32 %z
}
