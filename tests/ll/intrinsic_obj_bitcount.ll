declare i8 @llvm.ctlz.i8(i8, i1)
declare i16 @llvm.ctlz.i16(i16, i1)
declare i32 @llvm.ctlz.i32(i32, i1)
declare i64 @llvm.ctlz.i64(i64, i1)
declare i8 @llvm.cttz.i8(i8, i1)
declare i16 @llvm.cttz.i16(i16, i1)
declare i32 @llvm.cttz.i32(i32, i1)
declare i64 @llvm.cttz.i64(i64, i1)
declare i8 @llvm.ctpop.i8(i8)
declare i16 @llvm.ctpop.i16(i16)
declare i32 @llvm.ctpop.i32(i32)
declare i64 @llvm.ctpop.i64(i64)
declare i64 @llvm.objectsize.i64.p0(ptr, i1, i1, i1)
declare i32 @llvm.objectsize.i32.p0(ptr, i1, i1, i1)
declare void @llvm.lifetime.start.p0(i64, ptr)
declare void @llvm.lifetime.end.p0i8(i64, ptr)

define i32 @check(i1 %ok, i32 %code, i32 %acc) {
entry:
  %r = select i1 %ok, i32 %acc, i32 %code
  ret i32 %r
}

define i32 @main() {
entry:
  %buf = alloca [8 x i8]
  call void @llvm.lifetime.start.p0(i64 8, ptr %buf)
  %a0 = call i8 @llvm.ctlz.i8(i8 1, i1 false)
  %c0 = icmp eq i8 %a0, 7
  %r0 = call i32 @check(i1 %c0, i32 10, i32 0)
  %a1 = call i8 @llvm.ctlz.i8(i8 0, i1 false)
  %c1 = icmp eq i8 %a1, 8
  %r1 = call i32 @check(i1 %c1, i32 11, i32 %r0)
  %a2 = call i16 @llvm.ctlz.i16(i16 256, i1 false)
  %c2 = icmp eq i16 %a2, 7
  %r2 = call i32 @check(i1 %c2, i32 12, i32 %r1)
  %a3 = call i16 @llvm.ctlz.i16(i16 0, i1 false)
  %c3 = icmp eq i16 %a3, 16
  %r3 = call i32 @check(i1 %c3, i32 13, i32 %r2)
  %a4 = call i32 @llvm.ctlz.i32(i32 65536, i1 false)
  %c4 = icmp eq i32 %a4, 15
  %r4 = call i32 @check(i1 %c4, i32 14, i32 %r3)
  %a5 = call i32 @llvm.ctlz.i32(i32 0, i1 false)
  %c5 = icmp eq i32 %a5, 32
  %r5 = call i32 @check(i1 %c5, i32 15, i32 %r4)
  %a6 = call i64 @llvm.ctlz.i64(i64 4294967296, i1 true)
  %c6 = icmp eq i64 %a6, 31
  %r6 = call i32 @check(i1 %c6, i32 16, i32 %r5)
  %a7 = call i64 @llvm.ctlz.i64(i64 0, i1 false)
  %c7 = icmp eq i64 %a7, 64
  %r7 = call i32 @check(i1 %c7, i32 17, i32 %r6)
  %b0 = call i8 @llvm.cttz.i8(i8 8, i1 false)
  %d0 = icmp eq i8 %b0, 3
  %s0 = call i32 @check(i1 %d0, i32 20, i32 %r7)
  %b1 = call i16 @llvm.cttz.i16(i16 0, i1 false)
  %d1 = icmp eq i16 %b1, 16
  %s1 = call i32 @check(i1 %d1, i32 21, i32 %s0)
  %b2 = call i32 @llvm.cttz.i32(i32 1024, i1 false)
  %d2 = icmp eq i32 %b2, 10
  %s2 = call i32 @check(i1 %d2, i32 22, i32 %s1)
  %b3 = call i64 @llvm.cttz.i64(i64 1099511627776, i1 true)
  %d3 = icmp eq i64 %b3, 40
  %s3 = call i32 @check(i1 %d3, i32 23, i32 %s2)
  %p0 = call i8 @llvm.ctpop.i8(i8 -1)
  %e0 = icmp eq i8 %p0, 8
  %t0 = call i32 @check(i1 %e0, i32 30, i32 %s3)
  %p1 = call i16 @llvm.ctpop.i16(i16 4369)
  %e1 = icmp eq i16 %p1, 4
  %t1 = call i32 @check(i1 %e1, i32 31, i32 %t0)
  %p2 = call i32 @llvm.ctpop.i32(i32 -1)
  %e2 = icmp eq i32 %p2, 32
  %t2 = call i32 @check(i1 %e2, i32 32, i32 %t1)
  %p3 = call i64 @llvm.ctpop.i64(i64 -1)
  %e3 = icmp eq i64 %p3, 64
  %t3 = call i32 @check(i1 %e3, i32 33, i32 %t2)
  %o0 = call i64 @llvm.objectsize.i64.p0(ptr %buf, i1 false, i1 true, i1 false)
  %f0 = icmp eq i64 %o0, -1
  %u0 = call i32 @check(i1 %f0, i32 40, i32 %t3)
  %o1 = call i32 @llvm.objectsize.i32.p0(ptr %buf, i1 false, i1 true, i1 false)
  %f1 = icmp eq i32 %o1, -1
  %u1 = call i32 @check(i1 %f1, i32 41, i32 %u0)
  call void @llvm.lifetime.end.p0i8(i64 8, ptr %buf)
  ret i32 %u1
}
