define i32 @main() {
entry:
  %slot = alloca i32
  %n = add i64 3, 2
  %buf = alloca i8, i64 %n, align 32
  %a = add i32 5, 0
  %lt = icmp slt i32 %a, 9
  %pick = select i1 %lt, i32 40, i32 7
  %x = fadd double 1.5, 0.5
  %ge = icmp sge i32 %a, 9
  %f = select i1 %ge, double 9.0, double %x
  %fi = fptosi double %f to i32
  %sum = add i32 %pick, %fi
  ret i32 %sum
}
