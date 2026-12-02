; Funnel shifts and integer min/max through the riscv64 stubs. Case k
; adds 1 to the count when its result differs and calls case k + 1, so
; no function needs more registers than the backend's pool. main returns
; 42 plus the number of failing cases.

declare i8 @llvm.fshl.i8(i8, i8, i8)
declare i8 @llvm.fshr.i8(i8, i8, i8)
declare i16 @llvm.fshl.i16(i16, i16, i16)
declare i16 @llvm.fshr.i16(i16, i16, i16)
declare i32 @llvm.fshl.i32(i32, i32, i32)
declare i32 @llvm.fshr.i32(i32, i32, i32)
declare i64 @llvm.fshl.i64(i64, i64, i64)
declare i64 @llvm.fshr.i64(i64, i64, i64)
declare i32 @llvm.smax.i32(i32, i32)
declare i32 @llvm.smin.i32(i32, i32)
declare i32 @llvm.umax.i32(i32, i32)
declare i32 @llvm.umin.i32(i32, i32)
declare i64 @llvm.smax.i64(i64, i64)
declare i64 @llvm.smin.i64(i64, i64)
declare i64 @llvm.umax.i64(i64, i64)
declare i64 @llvm.umin.i64(i64, i64)

define i64 @case0(i64 %acc) {
entry:
  %v = call i8 @llvm.fshl.i8(i8 90, i8 -61, i8 0)
  %z = zext i8 %v to i64
  %m = and i64 %z, 255
  %d = xor i64 %m, 90
  %neg = sub i64 0, %d
  %o = or i64 %d, %neg
  %bad = lshr i64 %o, 63
  %acc2 = add i64 %acc, %bad
  %r = call i64 @case1(i64 %acc2)
  ret i64 %r
}

define i64 @case1(i64 %acc) {
entry:
  %v = call i8 @llvm.fshr.i8(i8 90, i8 -61, i8 0)
  %z = zext i8 %v to i64
  %m = and i64 %z, 255
  %d = xor i64 %m, 195
  %neg = sub i64 0, %d
  %o = or i64 %d, %neg
  %bad = lshr i64 %o, 63
  %acc2 = add i64 %acc, %bad
  %r = call i64 @case2(i64 %acc2)
  ret i64 %r
}

define i64 @case2(i64 %acc) {
entry:
  %v = call i8 @llvm.fshl.i8(i8 90, i8 -61, i8 3)
  %z = zext i8 %v to i64
  %m = and i64 %z, 255
  %d = xor i64 %m, 214
  %neg = sub i64 0, %d
  %o = or i64 %d, %neg
  %bad = lshr i64 %o, 63
  %acc2 = add i64 %acc, %bad
  %r = call i64 @case3(i64 %acc2)
  ret i64 %r
}

define i64 @case3(i64 %acc) {
entry:
  %v = call i8 @llvm.fshr.i8(i8 90, i8 -61, i8 3)
  %z = zext i8 %v to i64
  %m = and i64 %z, 255
  %d = xor i64 %m, 88
  %neg = sub i64 0, %d
  %o = or i64 %d, %neg
  %bad = lshr i64 %o, 63
  %acc2 = add i64 %acc, %bad
  %r = call i64 @case4(i64 %acc2)
  ret i64 %r
}

define i64 @case4(i64 %acc) {
entry:
  %v = call i8 @llvm.fshl.i8(i8 90, i8 -61, i8 11)
  %z = zext i8 %v to i64
  %m = and i64 %z, 255
  %d = xor i64 %m, 214
  %neg = sub i64 0, %d
  %o = or i64 %d, %neg
  %bad = lshr i64 %o, 63
  %acc2 = add i64 %acc, %bad
  %r = call i64 @case5(i64 %acc2)
  ret i64 %r
}

define i64 @case5(i64 %acc) {
entry:
  %v = call i8 @llvm.fshr.i8(i8 90, i8 -61, i8 11)
  %z = zext i8 %v to i64
  %m = and i64 %z, 255
  %d = xor i64 %m, 88
  %neg = sub i64 0, %d
  %o = or i64 %d, %neg
  %bad = lshr i64 %o, 63
  %acc2 = add i64 %acc, %bad
  %r = call i64 @case6(i64 %acc2)
  ret i64 %r
}

define i64 @case6(i64 %acc) {
entry:
  %v = call i16 @llvm.fshl.i16(i16 4660, i16 -21555, i16 0)
  %z = zext i16 %v to i64
  %m = and i64 %z, 65535
  %d = xor i64 %m, 4660
  %neg = sub i64 0, %d
  %o = or i64 %d, %neg
  %bad = lshr i64 %o, 63
  %acc2 = add i64 %acc, %bad
  %r = call i64 @case7(i64 %acc2)
  ret i64 %r
}

define i64 @case7(i64 %acc) {
entry:
  %v = call i16 @llvm.fshr.i16(i16 4660, i16 -21555, i16 0)
  %z = zext i16 %v to i64
  %m = and i64 %z, 65535
  %d = xor i64 %m, 43981
  %neg = sub i64 0, %d
  %o = or i64 %d, %neg
  %bad = lshr i64 %o, 63
  %acc2 = add i64 %acc, %bad
  %r = call i64 @case8(i64 %acc2)
  ret i64 %r
}

define i64 @case8(i64 %acc) {
entry:
  %v = call i16 @llvm.fshl.i16(i16 4660, i16 -21555, i16 3)
  %z = zext i16 %v to i64
  %m = and i64 %z, 65535
  %d = xor i64 %m, 37285
  %neg = sub i64 0, %d
  %o = or i64 %d, %neg
  %bad = lshr i64 %o, 63
  %acc2 = add i64 %acc, %bad
  %r = call i64 @case9(i64 %acc2)
  ret i64 %r
}

define i64 @case9(i64 %acc) {
entry:
  %v = call i16 @llvm.fshr.i16(i16 4660, i16 -21555, i16 3)
  %z = zext i16 %v to i64
  %m = and i64 %z, 65535
  %d = xor i64 %m, 38265
  %neg = sub i64 0, %d
  %o = or i64 %d, %neg
  %bad = lshr i64 %o, 63
  %acc2 = add i64 %acc, %bad
  %r = call i64 @case10(i64 %acc2)
  ret i64 %r
}

define i64 @case10(i64 %acc) {
entry:
  %v = call i16 @llvm.fshl.i16(i16 4660, i16 -21555, i16 19)
  %z = zext i16 %v to i64
  %m = and i64 %z, 65535
  %d = xor i64 %m, 37285
  %neg = sub i64 0, %d
  %o = or i64 %d, %neg
  %bad = lshr i64 %o, 63
  %acc2 = add i64 %acc, %bad
  %r = call i64 @case11(i64 %acc2)
  ret i64 %r
}

define i64 @case11(i64 %acc) {
entry:
  %v = call i16 @llvm.fshr.i16(i16 4660, i16 -21555, i16 19)
  %z = zext i16 %v to i64
  %m = and i64 %z, 65535
  %d = xor i64 %m, 38265
  %neg = sub i64 0, %d
  %o = or i64 %d, %neg
  %bad = lshr i64 %o, 63
  %acc2 = add i64 %acc, %bad
  %r = call i64 @case12(i64 %acc2)
  ret i64 %r
}

define i64 @case12(i64 %acc) {
entry:
  %v = call i32 @llvm.fshl.i32(i32 305419896, i32 -1698898192, i32 0)
  %z = zext i32 %v to i64
  %m = and i64 %z, 4294967295
  %d = xor i64 %m, 305419896
  %neg = sub i64 0, %d
  %o = or i64 %d, %neg
  %bad = lshr i64 %o, 63
  %acc2 = add i64 %acc, %bad
  %r = call i64 @case13(i64 %acc2)
  ret i64 %r
}

define i64 @case13(i64 %acc) {
entry:
  %v = call i32 @llvm.fshr.i32(i32 305419896, i32 -1698898192, i32 0)
  %z = zext i32 %v to i64
  %m = and i64 %z, 4294967295
  %d = xor i64 %m, 2596069104
  %neg = sub i64 0, %d
  %o = or i64 %d, %neg
  %bad = lshr i64 %o, 63
  %acc2 = add i64 %acc, %bad
  %r = call i64 @case14(i64 %acc2)
  ret i64 %r
}

define i64 @case14(i64 %acc) {
entry:
  %v = call i32 @llvm.fshl.i32(i32 305419896, i32 -1698898192, i32 3)
  %z = zext i32 %v to i64
  %m = and i64 %z, 4294967295
  %d = xor i64 %m, 2443359172
  %neg = sub i64 0, %d
  %o = or i64 %d, %neg
  %bad = lshr i64 %o, 63
  %acc2 = add i64 %acc, %bad
  %r = call i64 @case15(i64 %acc2)
  ret i64 %r
}

define i64 @case15(i64 %acc) {
entry:
  %v = call i32 @llvm.fshr.i32(i32 305419896, i32 -1698898192, i32 3)
  %z = zext i32 %v to i64
  %m = and i64 %z, 4294967295
  %d = xor i64 %m, 324508638
  %neg = sub i64 0, %d
  %o = or i64 %d, %neg
  %bad = lshr i64 %o, 63
  %acc2 = add i64 %acc, %bad
  %r = call i64 @case16(i64 %acc2)
  ret i64 %r
}

define i64 @case16(i64 %acc) {
entry:
  %v = call i32 @llvm.fshl.i32(i32 305419896, i32 -1698898192, i32 35)
  %z = zext i32 %v to i64
  %m = and i64 %z, 4294967295
  %d = xor i64 %m, 2443359172
  %neg = sub i64 0, %d
  %o = or i64 %d, %neg
  %bad = lshr i64 %o, 63
  %acc2 = add i64 %acc, %bad
  %r = call i64 @case17(i64 %acc2)
  ret i64 %r
}

define i64 @case17(i64 %acc) {
entry:
  %v = call i32 @llvm.fshr.i32(i32 305419896, i32 -1698898192, i32 35)
  %z = zext i32 %v to i64
  %m = and i64 %z, 4294967295
  %d = xor i64 %m, 324508638
  %neg = sub i64 0, %d
  %o = or i64 %d, %neg
  %bad = lshr i64 %o, 63
  %acc2 = add i64 %acc, %bad
  %r = call i64 @case18(i64 %acc2)
  ret i64 %r
}

define i64 @case18(i64 %acc) {
entry:
  %v = call i64 @llvm.fshl.i64(i64 81985529216486895, i64 -81985529216486896, i64 0)
  %d = xor i64 %v, 81985529216486895
  %neg = sub i64 0, %d
  %o = or i64 %d, %neg
  %bad = lshr i64 %o, 63
  %acc2 = add i64 %acc, %bad
  %r = call i64 @case19(i64 %acc2)
  ret i64 %r
}

define i64 @case19(i64 %acc) {
entry:
  %v = call i64 @llvm.fshr.i64(i64 81985529216486895, i64 -81985529216486896, i64 0)
  %d = xor i64 %v, -81985529216486896
  %neg = sub i64 0, %d
  %o = or i64 %d, %neg
  %bad = lshr i64 %o, 63
  %acc2 = add i64 %acc, %bad
  %r = call i64 @case20(i64 %acc2)
  ret i64 %r
}

define i64 @case20(i64 %acc) {
entry:
  %v = call i64 @llvm.fshl.i64(i64 81985529216486895, i64 -81985529216486896, i64 3)
  %d = xor i64 %v, 655884233731895167
  %neg = sub i64 0, %d
  %o = or i64 %d, %neg
  %bad = lshr i64 %o, 63
  %acc2 = add i64 %acc, %bad
  %r = call i64 @case21(i64 %acc2)
  ret i64 %r
}

define i64 @case21(i64 %acc) {
entry:
  %v = call i64 @llvm.fshr.i64(i64 81985529216486895, i64 -81985529216486896, i64 3)
  %d = xor i64 %v, -10248191152060862
  %neg = sub i64 0, %d
  %o = or i64 %d, %neg
  %bad = lshr i64 %o, 63
  %acc2 = add i64 %acc, %bad
  %r = call i64 @case22(i64 %acc2)
  ret i64 %r
}

define i64 @case22(i64 %acc) {
entry:
  %v = call i64 @llvm.fshl.i64(i64 81985529216486895, i64 -81985529216486896, i64 67)
  %d = xor i64 %v, 655884233731895167
  %neg = sub i64 0, %d
  %o = or i64 %d, %neg
  %bad = lshr i64 %o, 63
  %acc2 = add i64 %acc, %bad
  %r = call i64 @case23(i64 %acc2)
  ret i64 %r
}

define i64 @case23(i64 %acc) {
entry:
  %v = call i64 @llvm.fshr.i64(i64 81985529216486895, i64 -81985529216486896, i64 67)
  %d = xor i64 %v, -10248191152060862
  %neg = sub i64 0, %d
  %o = or i64 %d, %neg
  %bad = lshr i64 %o, 63
  %acc2 = add i64 %acc, %bad
  %r = call i64 @case24(i64 %acc2)
  ret i64 %r
}

define i64 @case24(i64 %acc) {
entry:
  %v = call i32 @llvm.smax.i32(i32 5, i32 -7)
  %z = zext i32 %v to i64
  %m = and i64 %z, 4294967295
  %d = xor i64 %m, 5
  %neg = sub i64 0, %d
  %o = or i64 %d, %neg
  %bad = lshr i64 %o, 63
  %acc2 = add i64 %acc, %bad
  %r = call i64 @case25(i64 %acc2)
  ret i64 %r
}

define i64 @case25(i64 %acc) {
entry:
  %v = call i32 @llvm.smin.i32(i32 5, i32 -7)
  %z = zext i32 %v to i64
  %m = and i64 %z, 4294967295
  %d = xor i64 %m, 4294967289
  %neg = sub i64 0, %d
  %o = or i64 %d, %neg
  %bad = lshr i64 %o, 63
  %acc2 = add i64 %acc, %bad
  %r = call i64 @case26(i64 %acc2)
  ret i64 %r
}

define i64 @case26(i64 %acc) {
entry:
  %v = call i32 @llvm.umax.i32(i32 5, i32 -7)
  %z = zext i32 %v to i64
  %m = and i64 %z, 4294967295
  %d = xor i64 %m, 4294967289
  %neg = sub i64 0, %d
  %o = or i64 %d, %neg
  %bad = lshr i64 %o, 63
  %acc2 = add i64 %acc, %bad
  %r = call i64 @case27(i64 %acc2)
  ret i64 %r
}

define i64 @case27(i64 %acc) {
entry:
  %v = call i32 @llvm.umin.i32(i32 5, i32 -7)
  %z = zext i32 %v to i64
  %m = and i64 %z, 4294967295
  %d = xor i64 %m, 5
  %neg = sub i64 0, %d
  %o = or i64 %d, %neg
  %bad = lshr i64 %o, 63
  %acc2 = add i64 %acc, %bad
  %r = call i64 @case28(i64 %acc2)
  ret i64 %r
}

define i64 @case28(i64 %acc) {
entry:
  %v = call i32 @llvm.smax.i32(i32 -3, i32 2)
  %z = zext i32 %v to i64
  %m = and i64 %z, 4294967295
  %d = xor i64 %m, 2
  %neg = sub i64 0, %d
  %o = or i64 %d, %neg
  %bad = lshr i64 %o, 63
  %acc2 = add i64 %acc, %bad
  %r = call i64 @case29(i64 %acc2)
  ret i64 %r
}

define i64 @case29(i64 %acc) {
entry:
  %v = call i32 @llvm.smin.i32(i32 -3, i32 2)
  %z = zext i32 %v to i64
  %m = and i64 %z, 4294967295
  %d = xor i64 %m, 4294967293
  %neg = sub i64 0, %d
  %o = or i64 %d, %neg
  %bad = lshr i64 %o, 63
  %acc2 = add i64 %acc, %bad
  %r = call i64 @case30(i64 %acc2)
  ret i64 %r
}

define i64 @case30(i64 %acc) {
entry:
  %v = call i32 @llvm.umax.i32(i32 -3, i32 2)
  %z = zext i32 %v to i64
  %m = and i64 %z, 4294967295
  %d = xor i64 %m, 4294967293
  %neg = sub i64 0, %d
  %o = or i64 %d, %neg
  %bad = lshr i64 %o, 63
  %acc2 = add i64 %acc, %bad
  %r = call i64 @case31(i64 %acc2)
  ret i64 %r
}

define i64 @case31(i64 %acc) {
entry:
  %v = call i32 @llvm.umin.i32(i32 -3, i32 2)
  %z = zext i32 %v to i64
  %m = and i64 %z, 4294967295
  %d = xor i64 %m, 2
  %neg = sub i64 0, %d
  %o = or i64 %d, %neg
  %bad = lshr i64 %o, 63
  %acc2 = add i64 %acc, %bad
  %r = call i64 @case32(i64 %acc2)
  ret i64 %r
}

define i64 @case32(i64 %acc) {
entry:
  %v = call i64 @llvm.smax.i64(i64 5, i64 -7)
  %d = xor i64 %v, 5
  %neg = sub i64 0, %d
  %o = or i64 %d, %neg
  %bad = lshr i64 %o, 63
  %acc2 = add i64 %acc, %bad
  %r = call i64 @case33(i64 %acc2)
  ret i64 %r
}

define i64 @case33(i64 %acc) {
entry:
  %v = call i64 @llvm.smin.i64(i64 5, i64 -7)
  %d = xor i64 %v, -7
  %neg = sub i64 0, %d
  %o = or i64 %d, %neg
  %bad = lshr i64 %o, 63
  %acc2 = add i64 %acc, %bad
  %r = call i64 @case34(i64 %acc2)
  ret i64 %r
}

define i64 @case34(i64 %acc) {
entry:
  %v = call i64 @llvm.umax.i64(i64 5, i64 -7)
  %d = xor i64 %v, -7
  %neg = sub i64 0, %d
  %o = or i64 %d, %neg
  %bad = lshr i64 %o, 63
  %acc2 = add i64 %acc, %bad
  %r = call i64 @case35(i64 %acc2)
  ret i64 %r
}

define i64 @case35(i64 %acc) {
entry:
  %v = call i64 @llvm.umin.i64(i64 5, i64 -7)
  %d = xor i64 %v, 5
  %neg = sub i64 0, %d
  %o = or i64 %d, %neg
  %bad = lshr i64 %o, 63
  %acc2 = add i64 %acc, %bad
  %r = call i64 @case36(i64 %acc2)
  ret i64 %r
}

define i64 @case36(i64 %acc) {
entry:
  %v = call i64 @llvm.smax.i64(i64 -3, i64 2)
  %d = xor i64 %v, 2
  %neg = sub i64 0, %d
  %o = or i64 %d, %neg
  %bad = lshr i64 %o, 63
  %acc2 = add i64 %acc, %bad
  %r = call i64 @case37(i64 %acc2)
  ret i64 %r
}

define i64 @case37(i64 %acc) {
entry:
  %v = call i64 @llvm.smin.i64(i64 -3, i64 2)
  %d = xor i64 %v, -3
  %neg = sub i64 0, %d
  %o = or i64 %d, %neg
  %bad = lshr i64 %o, 63
  %acc2 = add i64 %acc, %bad
  %r = call i64 @case38(i64 %acc2)
  ret i64 %r
}

define i64 @case38(i64 %acc) {
entry:
  %v = call i64 @llvm.umax.i64(i64 -3, i64 2)
  %d = xor i64 %v, -3
  %neg = sub i64 0, %d
  %o = or i64 %d, %neg
  %bad = lshr i64 %o, 63
  %acc2 = add i64 %acc, %bad
  %r = call i64 @case39(i64 %acc2)
  ret i64 %r
}

define i64 @case39(i64 %acc) {
entry:
  %v = call i64 @llvm.umin.i64(i64 -3, i64 2)
  %d = xor i64 %v, 2
  %neg = sub i64 0, %d
  %o = or i64 %d, %neg
  %bad = lshr i64 %o, 63
  %acc2 = add i64 %acc, %bad
  ret i64 %acc2
}

define i32 @main() {
entry:
  %n = call i64 @case0(i64 0)
  %t = trunc i64 %n to i32
  %r = add i32 %t, 42
  ret i32 %r
}
